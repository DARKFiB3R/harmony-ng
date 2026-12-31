//! Linux 6.18 Hub system detection, MTD layout parsing, image comparison, and
//! pre-write readiness checks: foundation for `hub_install` / `hub_update` /
//! `hub_recover` (`docs/APP_TOOLS_CONTRACTS.md` §7.1.3 & §7.3.3 M3.1,
//! `compare_system`; ported from `tools/install_kernel6.py`).
//!
//! Uses [`crate::hub::stock_export::Remote`] and [`crate::ssh::Limits`] so
//! every remote check honors caller deadlines and cancellation and runs cleanly
//! against deterministic fake-Hub fixtures in CI.
//!
//! No flash writes, service stops, or uploads happen here; those build on top
//! of these checks in subsequent M3 PRs (`partition_backup`, `stage_system`,
//! `write_kernel`, `deploy`, and `rollback`).

pub mod backup;

use std::fmt;
use std::path::Path;
use std::time::Duration;

use serde::Serialize;
use thiserror::Error;

use crate::hub::stock_export::{Remote, SshError};
use crate::output::Output;
use crate::ssh::{quote, Limits};

/// The six stock flash partitions saved before switching from stock 2.6.31 to
/// Linux 6.18 (`tools/install_kernel6.py: BACKUP_PARTS`).
pub const BACKUP_PARTS: [&str; 6] = ["kernel", "kernel2", "root", "mfg", "data", "cache"];

/// RAM marker written after a verified partition backup completes.
pub const BACKUP_MARK: &str = "/tmp/k6_backup_done";

/// Markers of a failed or incomplete kernel write (`payload/scripts/update.sh`).
pub const KERNEL_MARKS: [&str; 2] = [
    "/tmp/harmony_kernel_incomplete",
    "/data/harmony/kernel_retry",
];

/// Maximum kernel size when placed behind U-Boot-NG (`0x70000`..`0x1f0000`).
pub const UBOOTNG_KERNEL_MAX: u64 = 0x1f0000 - 0x70000;

/// Rescue boot scripts staged into `/cache/kernel6` (or `/data/kernel6`).
pub const RESCUE_SCRIPTS: [&str; 4] = ["rc.sh", "udhcpc.sh", "modprobe.sh", "usb_gadget.sh"];

/// Boot flags preserved across the switch to the unified data partition.
pub const KEEP_FLAGS: [&str; 2] = ["usb-storage", "serial-console"];

/// Stock-era Harmony-NG paths removed before staging Linux 6.18 (wrong C
/// library for 6.18; deploy puts the new ones back).
pub const STOCK_ERA: [&str; 4] = [
    "/data/harmony/lib",
    "/data/codex",
    "/data/test_hub_tx",
    "/data/rf_pair_test",
];

/// Paths removed only when `/data` is still short of room after [`STOCK_ERA`].
pub const REDEPLOYABLE: [&str; 3] = [
    "/data/harmony/www",
    "/data/harmony/icons.tar.gz",
    "/data/harmony/remote_ui.ota.gz",
];

/// Unused stock package removed last if `/data` is still short of room after a
/// verified backup (`tools/install_kernel6.py: STOCK_UNUSED_PKG`).
pub const STOCK_UNUSED_PKG: [&str; 1] = ["/pkg/moosehead"];

/// Stock programs older Harmony-NG releases (up to 3.x) made non-executable on
/// the union overlay, leaving copies in `/data`.
pub const STOCK_COPIES: [&str; 5] = [
    "/usr/bin/hal",
    "/usr/sbin/bluetoothd",
    "/usr/bin/dbus-daemon",
    "/usr/bin/watchdog",
    "/opt/luaworks/luaworks",
];

/// SHA-256 of the empty byte slice, treated as "could not read" when parsing
/// Hub flash hashes.
pub const EMPTY_SHA256: &str = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";

/// Front LED codes used while preparing/writing/failing (`docs/HUB_LED.md`).
pub const LED_WORKING: u8 = 15;
pub const LED_WRITING: u8 = 10;
pub const LED_FAILED: u8 = 3;

/// Deployed BusyBox path on Harmony-NG Hubs.
pub const HUB_BUSYBOX: &str = "/cache/bin/busybox";

/// Upper sanity bound for a Hub MTD partition size (128 MiB).
const MAX_MTD_BYTES: u64 = 128 * 1024 * 1024;
const MTD_ALIGN: u64 = 4096;
const DEFAULT_FLASH_RESERVE_KB: u64 = 256;
const QUICK_TIMEOUT: Duration = Duration::from_secs(30);
const HASH_TIMEOUT: Duration = Duration::from_secs(120);
const UIMAGE_MAGIC: [u8; 4] = [0x27, 0x05, 0x19, 0x56];
const UIMAGE_HEADER_LEN: usize = 64;
const UBOOTNG_NAME_PREFIX: &[u8] = b"U-Boot-NG ";

/// Busy check command: matches `update.sh apply` or `safe_reboot.sh` without
/// relying on `grep -E`.
pub const BUSY_CHECK_CMD: &str = "ps | grep -c -e '[u]pdate.sh apply' -e '[s]afe_reboot.sh'; true";

/// Default limits for system inspection commands (30 s, non-cancelled).
pub fn default_limits() -> Limits<'static> {
    Limits {
        timeout: QUICK_TIMEOUT,
        cancelled: &|| false,
    }
}

fn step_limits<'a>(caller: &'a Limits<'a>, cap: Duration) -> Limits<'a> {
    Limits {
        timeout: caller.timeout.min(cap),
        cancelled: caller.cancelled,
    }
}

/// Which system layout a Hub is currently running (`docs/APP_TOOLS_CONTRACTS.md` §7.1.3).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum HubSystem {
    /// Stock Logitech Linux 2.6.31 kernel (separate `data` and `cache` partitions).
    Stock2631,
    /// Harmony-NG Linux 6.18 kernel with the legacy separate `cache` partition.
    K6OldLayout,
    /// Harmony-NG Linux 6.18 kernel with the unified single `data` partition.
    K6,
}

impl HubSystem {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Stock2631 => "stock",
            Self::K6OldLayout => "old-layout",
            Self::K6 => "current",
        }
    }

    pub fn is_k6(self) -> bool {
        !matches!(self, Self::Stock2631)
    }
}

impl fmt::Display for HubSystem {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.as_str())
    }
}

/// One parsed line from `/proc/mtd`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct MtdPartition {
    pub index: u32,
    pub dev: String,
    pub size: u64,
    pub erasesize: u64,
    pub name: String,
}

/// Summary of the running Hub system read by [`detect`].
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct SystemState {
    pub system: HubSystem,
    pub kernel_release: String,
    pub stick_boot: bool,
    pub has_uboot_ng: bool,
    pub busy: bool,
    pub partitions: Vec<MtdPartition>,
}

impl Output for SystemState {
    fn render_text(&self) -> String {
        let mut lines = vec![
            format!("system: {}", self.system),
            format!("kernel: {}", self.kernel_release),
            format!("stick_boot: {}", self.stick_boot),
            format!("u_boot_ng: {}", self.has_uboot_ng),
            format!("busy: {}", self.busy),
            format!("partitions: {}", self.partitions.len()),
        ];
        for p in &self.partitions {
            lines.push(format!(
                "  {}  0x{:08x}  0x{:08x}  \"{}\"",
                p.dev, p.size, p.erasesize, p.name
            ));
        }
        lines.join("\n")
    }
}

/// Raw flash image state read from a Linux 6.18 Hub by [`read_hub_images`].
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct HubImages {
    pub kernel_marked: bool,
    pub kernel_sha256: Option<String>,
    pub root_sha256: Option<String>,
}

/// Expected release kernel and root images for [`compare_system`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ExpectedImages<'a> {
    pub kernel_len: u64,
    pub kernel_sha256: &'a str,
    pub root_len: u64,
    pub root_sha256: &'a str,
    pub force: bool,
}

/// Result of comparing the Hub's flash partitions against release images.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub struct ImageComparison {
    pub kernel_marked: bool,
    pub kernel_matches: bool,
    pub root_matches: bool,
}

impl ImageComparison {
    pub fn needs_kernel(&self) -> bool {
        self.kernel_marked || !self.kernel_matches
    }

    pub fn needs_root(&self) -> bool {
        !self.root_matches
    }

    pub fn up_to_date(&self) -> bool {
        !self.needs_kernel() && !self.needs_root()
    }
}

/// Errors produced by `hub::system`.
#[derive(Debug, Error)]
pub enum SystemError {
    #[error(transparent)]
    Ssh(#[from] SshError),

    #[error("the Hub runs kernel {0}: neither the stock 2.6.31 nor the 6.18 system")]
    UnknownKernel(String),

    #[error(
        "this Hub runs a system from a USB stick, and the flash is read-only there; nothing was changed"
    )]
    StickBoot,

    #[error("an update or a restart runs on the Hub; nothing was changed")]
    Busy,

    #[error("flash image comparison requires a Linux 6.18 Hub (found {0})")]
    UnsupportedSystem(HubSystem),

    #[error("the Hub has no \"{0}\" partition")]
    MissingPartition(String),

    #[error("cannot verify the size of partition \"{0}\"")]
    InvalidMtdSize(String),

    #[error("unexpected response from the Hub while running {0}")]
    InvalidOutput(&'static str),
}

/// Decide the Hub system mode from `uname -r` and `/proc/mtd`
/// (`tools/install_kernel6.py: detect_mode`).
pub fn detect_mode(uname_r: &str, proc_mtd: &str) -> Result<HubSystem, SystemError> {
    let rel = uname_r.trim();
    if rel.starts_with("2.6.31") {
        return Ok(HubSystem::Stock2631);
    }
    if !rel.contains("harmony") {
        return Err(SystemError::UnknownKernel(if rel.is_empty() {
            "(empty)".to_owned()
        } else {
            rel.to_owned()
        }));
    }
    if parse_proc_mtd(proc_mtd).iter().any(|p| p.name == "cache") {
        Ok(HubSystem::K6OldLayout)
    } else {
        Ok(HubSystem::K6)
    }
}

/// True when U-Boot-NG booted from a USB stick (`harmony.usb=<name>` in `/proc/cmdline`).
pub fn is_stick_boot(cmdline: &str) -> bool {
    cmdline
        .split_whitespace()
        .any(|arg| arg.starts_with("harmony.usb="))
}

/// True when `/proc/mtd` lists a `"u-boot-ng"` partition.
pub fn has_uboot_ng(proc_mtd: &str) -> bool {
    parse_proc_mtd(proc_mtd)
        .iter()
        .any(|p| p.name == "u-boot-ng")
}

/// Parse `/proc/mtd` lines (`mtdN: <size_hex> <erasesize_hex> "<name>"`).
pub fn parse_proc_mtd(text: &str) -> Vec<MtdPartition> {
    let mut parts = Vec::new();
    for line in text.lines() {
        let mut fields = line.split_whitespace();
        let (Some(dev_tok), Some(size_hex), Some(erase_hex), Some(rest)) =
            (fields.next(), fields.next(), fields.next(), fields.next())
        else {
            continue;
        };
        let Some(num) = dev_tok
            .strip_prefix("mtd")
            .and_then(|s| s.strip_suffix(':'))
        else {
            continue;
        };
        if num.is_empty() || !num.bytes().all(|b| b.is_ascii_digit()) {
            continue;
        }
        let Ok(index) = num.parse::<u32>() else {
            continue;
        };
        if size_hex.len() > 8 || !size_hex.bytes().all(|b| b.is_ascii_hexdigit()) {
            continue;
        }
        if erase_hex.len() > 8 || !erase_hex.bytes().all(|b| b.is_ascii_hexdigit()) {
            continue;
        }
        let (Ok(size), Ok(erasesize)) = (
            u64::from_str_radix(size_hex, 16),
            u64::from_str_radix(erase_hex, 16),
        ) else {
            continue;
        };
        let Some(name_start) = line.find('"') else {
            continue;
        };
        let tail = &line[name_start + 1..];
        let Some(name_len) = tail.find('"') else {
            continue;
        };
        // Avoid accepting unrelated garbage where the 4th whitespace token isn't the quoted name.
        if !rest.starts_with('"') {
            continue;
        }
        parts.push(MtdPartition {
            index,
            dev: format!("/dev/mtd{index}"),
            size,
            erasesize,
            name: tail[..name_len].to_owned(),
        });
    }
    parts
}

/// Find a unique partition by name in a parsed `/proc/mtd` list.
pub fn mtd_partition<'a>(
    partitions: &'a [MtdPartition],
    name: &str,
) -> Result<&'a MtdPartition, SystemError> {
    let mut matches = partitions.iter().filter(|p| p.name == name);
    let first = matches
        .next()
        .ok_or_else(|| SystemError::MissingPartition(name.to_owned()))?;
    if matches.next().is_some() {
        return Err(SystemError::InvalidMtdSize(name.to_owned()));
    }
    Ok(first)
}

/// Validate and return the byte size of partition `name` from `/proc/mtd`
/// (`tools/install_kernel6.py: Hub.mtd_size`).
pub fn mtd_size(proc_mtd: &str, name: &str) -> Result<u64, SystemError> {
    let parts = parse_proc_mtd(proc_mtd);
    let part = mtd_partition(&parts, name)?;
    if part.size == 0 || part.size > MAX_MTD_BYTES || part.size % MTD_ALIGN != 0 {
        return Err(SystemError::InvalidMtdSize(name.to_owned()));
    }
    Ok(part.size)
}

/// Reserve room in KiB required on `"data"` before a write: four erase blocks,
/// or 256 KiB when `/proc/mtd` does not report a `"data"` partition
/// (`build/deploy_hub.py: flash_reserve_kb`).
pub fn flash_reserve_kb(proc_mtd: &str) -> u64 {
    let parts = parse_proc_mtd(proc_mtd);
    match mtd_partition(&parts, "data") {
        Ok(part) if part.erasesize > 0 => part.erasesize.saturating_mul(4) / 1024,
        _ => DEFAULT_FLASH_RESERVE_KB,
    }
}

/// Parse [`BUSY_CHECK_CMD`] output (`grep -c` count).
pub fn parse_busy(out: &str) -> bool {
    let trimmed = out.trim();
    !trimmed.is_empty() && trimmed != "0"
}

/// Guard before any flash write: refuses USB-stick boots and concurrent updates/reboots.
pub fn check_ready_for_write(state: &SystemState) -> Result<(), SystemError> {
    if state.stick_boot {
        return Err(SystemError::StickBoot);
    }
    if state.busy {
        return Err(SystemError::Busy);
    }
    Ok(())
}

/// Shell command for a Linux 6.18 Hub (`head -c`, `sha256sum`) that checks
/// [`KERNEL_MARKS`] and hashes the first `kernel_len` bytes of `kernel`+`kernel2`
/// and the first `root_len` bytes of `root`.
///
/// Do not run this on stock 2.6.31 (its BusyBox lacks `head` and `sha256sum`).
pub fn hub_images_cmd(kernel_len: u64, root_len: u64) -> String {
    let marks = KERNEL_MARKS.join(" ");
    format!(
        "for f in {marks}; do [ -e \"$f\" ] && echo mark; done; \
         p() {{ n=$(grep \"\\\"$1\\\"\" /proc/mtd | cut -d: -f1); [ -n \"$n\" ] && echo /dev/$n; }}; \
         cat $(p kernel) $(p kernel2) </dev/null 2>/dev/null | head -c {kernel_len} | sha256sum; \
         k=$(p root); [ -n \"$k\" ] && head -c {root_len} $k 2>/dev/null | sha256sum; true"
    )
}

/// Parse [`hub_images_cmd`] output. A missing hash or [`EMPTY_SHA256`] becomes `None`.
pub fn parse_hub_images(out: &str) -> HubImages {
    let mut kernel_marked = false;
    let mut hashes = Vec::new();
    for line in out.lines() {
        let mut words = line.split_whitespace();
        let Some(first) = words.next() else {
            continue;
        };
        if first == "mark" && words.next().is_none() {
            kernel_marked = true;
        } else if first.len() == 64 && first.bytes().all(|b| b.is_ascii_hexdigit()) {
            let lower = first.to_ascii_lowercase();
            hashes.push((lower != EMPTY_SHA256).then_some(lower));
        }
    }
    let mut iter = hashes.into_iter();
    HubImages {
        kernel_marked,
        kernel_sha256: iter.next().flatten(),
        root_sha256: iter.next().flatten(),
    }
}

/// Compare [`HubImages`] against expected lowercase/uppercase hex SHA-256 digests.
/// When `force` is true, neither image counts as matching.
pub fn compare_images(
    hub: &HubImages,
    expected_kernel_sha256: &str,
    expected_root_sha256: &str,
    force: bool,
) -> ImageComparison {
    if force {
        return ImageComparison {
            kernel_marked: hub.kernel_marked,
            kernel_matches: false,
            root_matches: false,
        };
    }
    let matches = |actual: Option<&str>, expected: &str| {
        let exp = expected.trim();
        !exp.is_empty() && actual.is_some_and(|got| got.eq_ignore_ascii_case(exp))
    };
    ImageComparison {
        kernel_marked: hub.kernel_marked,
        kernel_matches: !hub.kernel_marked
            && matches(hub.kernel_sha256.as_deref(), expected_kernel_sha256),
        root_matches: matches(hub.root_sha256.as_deref(), expected_root_sha256),
    }
}

/// Extract the 8-hex-digit data CRC tag from a uImage header
/// (`tools/install_kernel6.py: kernel_tag`).
pub fn kernel_tag(uimage_header: &[u8]) -> Option<String> {
    let hdr = uimage_header.get(..UIMAGE_HEADER_LEN)?;
    if hdr[..4] != UIMAGE_MAGIC {
        return None;
    }
    Some(format!(
        "{:02x}{:02x}{:02x}{:02x}",
        hdr[24], hdr[25], hdr[26], hdr[27]
    ))
}

/// Extract the build timestamp from a `U-Boot-NG ` uImage header
/// (`tools/install_kernel6.py: ubootng_time`).
pub fn ubootng_time(uimage_header: &[u8]) -> Option<u32> {
    let hdr = uimage_header.get(..UIMAGE_HEADER_LEN)?;
    if hdr[..4] != UIMAGE_MAGIC || !hdr[32..].starts_with(UBOOTNG_NAME_PREFIX) {
        return None;
    }
    Some(u32::from_be_bytes([hdr[8], hdr[9], hdr[10], hdr[11]]))
}

/// True when `dir` holds every partition image in [`BACKUP_PARTS`] as a regular file.
pub fn is_complete_backup(dir: &Path) -> bool {
    BACKUP_PARTS
        .iter()
        .all(|part| dir.join(format!("{part}.bin")).is_file())
}

/// Shell command that prints `ls -ld` for every regular file under `paths`
/// (without following symlinks and skipping `dropbear*`, `scp`, `ssh`). Uses
/// only shell builtins and `ls`, compatible with stock BusyBox 1.13.4.
pub fn file_walk_cmd(paths: &[&str], stock_copies: &[&str]) -> String {
    let copies = if stock_copies.is_empty() {
        String::new()
    } else {
        let quoted = stock_copies
            .iter()
            .map(|p| quote(p))
            .collect::<Vec<_>>()
            .join(" ");
        format!("for p in {quoted}; do [ -f \"$p\" ] && [ ! -x \"$p\" ] && ls -ld \"$p\"; done; ")
    };
    let quoted_paths = paths.iter().map(|p| quote(p)).collect::<Vec<_>>().join(" ");
    format!(
        "walk() {{ for f in \"$1\"/* \"$1\"/.[!.]* \"$1\"/..?*; do \
         if [ -L \"$f\" ]; then :; \
         elif [ -f \"$f\" ]; then case \"${{f##*/}}\" in dropbear*|scp|ssh) ;; *) ls -ld \"$f\" ;; esac; \
         elif [ -d \"$f\" ]; then walk \"$f\"; fi; done; }}; \
         {{ for p in {quoted_paths}; do \
         if [ -L \"$p\" ]; then :; elif [ -f \"$p\" ]; then ls -ld \"$p\"; elif [ -d \"$p\" ]; then walk \"$p\"; fi; \
         done; {copies}}} 2>/dev/null"
    )
}

/// Shell command that sums the KiB of all files listed by [`file_walk_cmd`].
pub fn size_walk_cmd(paths: &[&str], stock_copies: &[&str]) -> String {
    format!(
        "{} | awk '{{ s += $5 }} END {{ print int(s / 1024) }}'",
        file_walk_cmd(paths, stock_copies)
    )
}

/// Shell command printing `<free_kb> <total_kb>` for `folder`'s filesystem,
/// trying Harmony-NG's BusyBox, a staged `/tmp/busybox`, then system `df`
/// (`build/deploy_hub.py: df_cmd`).
pub fn df_cmd(folder: &str) -> String {
    let q = quote(folder);
    format!(
        "({HUB_BUSYBOX} df -k {q} 2>/dev/null || /tmp/busybox df -k {q} 2>/dev/null || \
         df -k {q} 2>/dev/null) | awk 'END {{ if (NR > 0 && NF >= 3) print $(NF-2), $(NF-4) }}'"
    )
}

/// Parse [`df_cmd`] output into `(free_kb, total_kb)`. Returns `None` when
/// missing, non-numeric, or when `total_kb == 0` (stock `/tmp` reports 0 KB
/// total, which means unknown rather than full).
pub fn parse_df_kb(out: &str) -> Option<(u64, u64)> {
    let line = out.lines().rev().find(|l| !l.trim().is_empty())?;
    let mut fields = line.split_whitespace();
    let free = fields.next()?.parse::<u64>().ok()?;
    let total = fields.next()?.parse::<u64>().ok()?;
    if fields.next().is_some() || total == 0 {
        return None;
    }
    Some((free, total))
}

/// Inspect the Hub's kernel, MTD layout, USB-stick boot flag, U-Boot-NG
/// presence, and active update/reboot state over `remote`.
pub fn detect(remote: &mut dyn Remote, limits: &Limits) -> Result<SystemState, SystemError> {
    let quick = step_limits(limits, QUICK_TIMEOUT);

    let uname = remote.exec("uname -r", b"", &quick)?;
    if !uname.success() {
        return Err(SystemError::InvalidOutput("uname -r"));
    }
    let kernel_release = uname.stdout_text().trim().to_owned();

    let mtd = remote.exec("cat /proc/mtd", b"", &quick)?;
    if !mtd.success() {
        return Err(SystemError::InvalidOutput("cat /proc/mtd"));
    }
    let proc_mtd = mtd.stdout_text();
    let system = detect_mode(&kernel_release, &proc_mtd)?;
    let partitions = parse_proc_mtd(&proc_mtd);
    let has_uboot_ng = partitions.iter().any(|p| p.name == "u-boot-ng");

    let cmdline = remote.exec("cat /proc/cmdline", b"", &quick)?;
    let stick_boot = cmdline.success() && is_stick_boot(&cmdline.stdout_text());

    let busy_out = remote.exec(BUSY_CHECK_CMD, b"", &quick)?;
    let busy = busy_out.success() && parse_busy(&busy_out.stdout_text());

    Ok(SystemState {
        system,
        kernel_release,
        stick_boot,
        has_uboot_ng,
        busy,
        partitions,
    })
}

/// Read the failed-kernel marks and flash SHA-256 digests from a Linux 6.18 Hub.
pub fn read_hub_images(
    remote: &mut dyn Remote,
    kernel_len: u64,
    root_len: u64,
    limits: &Limits,
) -> Result<HubImages, SystemError> {
    let cmd = hub_images_cmd(kernel_len, root_len);
    let out = remote.exec(&cmd, b"", &step_limits(limits, HASH_TIMEOUT))?;
    if !out.success() {
        return Err(SystemError::InvalidOutput("hub_images"));
    }
    Ok(parse_hub_images(&out.stdout_text()))
}

/// Compare the running Linux 6.18 Hub's kernel and root partitions against
/// expected release images (`docs/APP_TOOLS_CONTRACTS.md` §7.3.3 `compare_system`).
pub fn compare_system(
    remote: &mut dyn Remote,
    state: &SystemState,
    expected: ExpectedImages<'_>,
    limits: &Limits,
) -> Result<ImageComparison, SystemError> {
    if !state.system.is_k6() {
        return Err(SystemError::UnsupportedSystem(state.system));
    }
    let images = read_hub_images(remote, expected.kernel_len, expected.root_len, limits)?;
    Ok(compare_images(
        &images,
        expected.kernel_sha256,
        expected.root_sha256,
        expected.force,
    ))
}

/// Query free space in KiB on `path`, returning `None` when unknown (including
/// stock `/tmp` reporting 0 KB total).
pub fn free_kb(
    remote: &mut dyn Remote,
    path: &str,
    limits: &Limits,
) -> Result<Option<u64>, SystemError> {
    let out = remote.exec(&df_cmd(path), b"", &step_limits(limits, QUICK_TIMEOUT))?;
    if !out.success() {
        return Ok(None);
    }
    Ok(parse_df_kb(&out.stdout_text()).map(|(free, _)| free))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::hub::stock_export::Output as Answer;
    use std::io::Write;
    use tempfile::TempDir;

    const STOCK_MTD: &str = "\
dev:    size   erasesize  name
mtd0: 00040000 00010000 \"u-boot\"
mtd1: 00180000 00010000 \"kernel\"
mtd2: 00030000 00010000 \"kernel2\"
mtd3: 00410000 00010000 \"root\"
mtd4: 00020000 00010000 \"mfg\"
mtd5: 00500000 00010000 \"data\"
mtd6: 00500000 00010000 \"cache\"
";

    const K6_OLD_MTD: &str = "\
dev:    size   erasesize  name
mtd0: 00040000 00010000 \"u-boot\"
mtd1: 00180000 00010000 \"kernel\"
mtd2: 00030000 00010000 \"kernel2\"
mtd3: 00410000 00010000 \"root\"
mtd4: 00020000 00010000 \"mfg\"
mtd5: 00500000 00010000 \"data\"
mtd6: 00500000 00010000 \"cache\"
";

    const K6_CURRENT_MTD: &str = "\
dev:    size   erasesize  name
mtd0: 00040000 00010000 \"u-boot\"
mtd1: 00030000 00010000 \"u-boot-ng\"
mtd2: 00180000 00010000 \"kernel\"
mtd3: 00410000 00010000 \"root\"
mtd4: 00020000 00010000 \"mfg\"
mtd5: 00a00000 00010000 \"data\"
";

    const HASH_A: &str = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const HASH_B: &str = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    fn ok(out: &str) -> Answer {
        Answer {
            status: Some(0),
            stdout: out.as_bytes().to_vec(),
            stderr: Vec::new(),
        }
    }

    struct FakeHub {
        uname_r: &'static str,
        proc_mtd: &'static str,
        cmdline: &'static str,
        busy_out: &'static str,
        images_out: &'static str,
        df_out: &'static str,
        commands: Vec<String>,
    }

    impl FakeHub {
        fn new(uname_r: &'static str, proc_mtd: &'static str) -> Self {
            Self {
                uname_r,
                proc_mtd,
                cmdline: "console=ttyS0,115200 root=/dev/mtdblock3",
                busy_out: "0\n",
                images_out: "",
                df_out: "4096 10240\n",
                commands: Vec::new(),
            }
        }
    }

    impl Remote for FakeHub {
        fn exec(
            &mut self,
            command: &str,
            _input: &[u8],
            _limits: &Limits,
        ) -> Result<Answer, SshError> {
            self.commands.push(command.to_owned());
            Ok(match command {
                "uname -r" => ok(&format!("{}\n", self.uname_r)),
                "cat /proc/mtd" => ok(self.proc_mtd),
                "cat /proc/cmdline" => ok(&format!("{}\n", self.cmdline)),
                BUSY_CHECK_CMD => ok(self.busy_out),
                c if c.contains("sha256sum") => ok(self.images_out),
                c if c.contains("df -k") => ok(self.df_out),
                _ => Answer {
                    status: Some(1),
                    ..Answer::default()
                },
            })
        }

        fn exec_to(
            &mut self,
            _command: &str,
            _out: &mut dyn Write,
            _idle: Duration,
            _limits: &Limits,
            _progress: &mut dyn FnMut(u64),
        ) -> Result<(Option<u32>, Vec<u8>), SshError> {
            unreachable!("hub::system does not stream files")
        }
    }

    fn make_uimage(time: u32, dcrc: [u8; 4], name: &[u8]) -> [u8; UIMAGE_HEADER_LEN] {
        let mut hdr = [0u8; UIMAGE_HEADER_LEN];
        hdr[..4].copy_from_slice(&UIMAGE_MAGIC);
        hdr[8..12].copy_from_slice(&time.to_be_bytes());
        hdr[24..28].copy_from_slice(&dcrc);
        let len = name.len().min(32);
        hdr[32..32 + len].copy_from_slice(&name[..len]);
        hdr
    }

    #[test]
    fn detects_all_three_system_modes() {
        assert_eq!(
            detect_mode("2.6.31.11\n", STOCK_MTD).unwrap(),
            HubSystem::Stock2631
        );
        assert_eq!(
            detect_mode("6.18.0-harmony\n", K6_OLD_MTD).unwrap(),
            HubSystem::K6OldLayout
        );
        assert_eq!(
            detect_mode("6.18.12-harmony\n", K6_CURRENT_MTD).unwrap(),
            HubSystem::K6
        );
        assert!(matches!(
            detect_mode("5.15.0-generic", K6_CURRENT_MTD),
            Err(SystemError::UnknownKernel(_))
        ));
        assert!(matches!(
            detect_mode("", K6_CURRENT_MTD),
            Err(SystemError::UnknownKernel(_))
        ));
    }

    #[test]
    fn parses_proc_mtd_and_validates_sizes() {
        let parts = parse_proc_mtd(K6_CURRENT_MTD);
        assert_eq!(parts.len(), 6);
        assert_eq!(parts[1].dev, "/dev/mtd1");
        assert_eq!(parts[1].name, "u-boot-ng");
        assert_eq!(parts[5].size, 0x00a0_0000);
        assert_eq!(mtd_size(K6_CURRENT_MTD, "data").unwrap(), 0x00a0_0000);
        assert_eq!(flash_reserve_kb(K6_CURRENT_MTD), 0x10000 * 4 / 1024);
        assert_eq!(flash_reserve_kb("dev: size erasesize name\n"), 256);
        assert!(has_uboot_ng(K6_CURRENT_MTD));
        assert!(!has_uboot_ng(STOCK_MTD));
        assert!(matches!(
            mtd_size(K6_CURRENT_MTD, "cache"),
            Err(SystemError::MissingPartition(_))
        ));
        assert!(matches!(
            mtd_size("mtd0: 00000000 00010000 \"bad\"\n", "bad"),
            Err(SystemError::InvalidMtdSize(_))
        ));
        assert!(matches!(
            mtd_size("mtd0: 00001001 00010000 \"unaligned\"\n", "unaligned"),
            Err(SystemError::InvalidMtdSize(_))
        ));
        assert!(matches!(
            mtd_size("mtd0: 09000000 00010000 \"huge\"\n", "huge"),
            Err(SystemError::InvalidMtdSize(_))
        ));
        let dup = "mtd0: 00040000 00010000 \"data\"\nmtd1: 00040000 00010000 \"data\"\n";
        assert!(matches!(
            mtd_size(dup, "data"),
            Err(SystemError::InvalidMtdSize(_))
        ));
    }

    #[test]
    fn parses_hub_images_and_compares() {
        let out = format!("mark\n{HASH_A}  -\n{EMPTY_SHA256}  -\n");
        let parsed = parse_hub_images(&out);
        assert!(parsed.kernel_marked);
        assert_eq!(parsed.kernel_sha256.as_deref(), Some(HASH_A));
        assert_eq!(parsed.root_sha256, None);

        let cmp = compare_images(&parsed, HASH_A, HASH_B, false);
        assert!(cmp.needs_kernel());
        assert!(cmp.needs_root());
        assert!(!cmp.up_to_date());

        let clean = HubImages {
            kernel_marked: false,
            kernel_sha256: Some(HASH_A.to_owned()),
            root_sha256: Some(HASH_B.to_owned()),
        };
        let same = compare_images(&clean, &HASH_A.to_ascii_uppercase(), HASH_B, false);
        assert!(same.up_to_date());

        let forced = compare_images(&clean, HASH_A, HASH_B, true);
        assert!(forced.needs_kernel());
        assert!(forced.needs_root());
    }

    #[test]
    fn parses_uimage_tags_and_ubootng_time() {
        let hdr = make_uimage(0x6700_0001, [0xde, 0xad, 0xbe, 0xef], b"U-Boot-NG 2025.01");
        assert_eq!(kernel_tag(&hdr).as_deref(), Some("deadbeef"));
        assert_eq!(ubootng_time(&hdr), Some(0x6700_0001));

        let linux = make_uimage(123, [0x01, 0x02, 0x03, 0x04], b"Linux-6.18");
        assert_eq!(kernel_tag(&linux).as_deref(), Some("01020304"));
        assert_eq!(ubootng_time(&linux), None);

        assert_eq!(kernel_tag(&[0; 64]), None);
        assert_eq!(kernel_tag(&hdr[..16]), None);
    }

    #[test]
    fn detect_and_readiness_guards_over_fake_hub() {
        let limits = default_limits();
        let mut hub = FakeHub::new("6.18.12-harmony", K6_CURRENT_MTD);
        hub.images_out = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  -\n\
                          bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb  -\n";

        let state = detect(&mut hub, &limits).unwrap();
        assert_eq!(state.system, HubSystem::K6);
        assert!(state.has_uboot_ng);
        assert!(!state.stick_boot);
        assert!(!state.busy);
        check_ready_for_write(&state).unwrap();
        assert!(state.render_text().contains("system: current"));

        let expected = ExpectedImages {
            kernel_len: 1024,
            kernel_sha256: HASH_A,
            root_len: 2048,
            root_sha256: HASH_B,
            force: false,
        };
        let cmp = compare_system(&mut hub, &state, expected, &limits).unwrap();
        assert!(cmp.up_to_date());
        assert_eq!(free_kb(&mut hub, "/data", &limits).unwrap(), Some(4096));

        // Refuse USB-stick boot and busy states
        hub.cmdline = "console=ttyS0 harmony.usb=rootfs quiet";
        let stick = detect(&mut hub, &limits).unwrap();
        assert!(matches!(
            check_ready_for_write(&stick),
            Err(SystemError::StickBoot)
        ));

        hub.cmdline = "console=ttyS0";
        hub.busy_out = "1\n";
        let busy = detect(&mut hub, &limits).unwrap();
        assert!(matches!(
            check_ready_for_write(&busy),
            Err(SystemError::Busy)
        ));

        // Stock 2.6.31 refuses image comparison (no head/sha256sum)
        let mut stock = FakeHub::new("2.6.31.11", STOCK_MTD);
        let stock_state = detect(&mut stock, &limits).unwrap();
        assert_eq!(stock_state.system, HubSystem::Stock2631);
        assert!(matches!(
            compare_system(&mut stock, &stock_state, expected, &limits),
            Err(SystemError::UnsupportedSystem(HubSystem::Stock2631))
        ));
    }

    #[test]
    fn df_backup_and_shell_helpers() {
        assert_eq!(parse_df_kb("4096 10240\n"), Some((4096, 10240)));
        assert_eq!(parse_df_kb("0 0\n"), None); // stock /tmp reports 0 total
        assert_eq!(parse_df_kb("bad\n"), None);
        assert_eq!(parse_df_kb("1 2 3\n"), None);

        let dir = TempDir::new().unwrap();
        assert!(!is_complete_backup(dir.path()));
        for part in BACKUP_PARTS {
            std::fs::write(dir.path().join(format!("{part}.bin")), b"x").unwrap();
        }
        assert!(is_complete_backup(dir.path()));

        let walk = file_walk_cmd(&["/data/harmony"], &STOCK_COPIES);
        assert!(walk.contains("'/data/harmony'"));
        assert!(walk.contains("'/usr/bin/hal'"));
        assert!(!walk.contains("find "));
        let size_walk = size_walk_cmd(&["/data/harmony"], &[]);
        assert!(size_walk.contains("awk"));
        let df = df_cmd("/data/it's");
        assert!(df.contains(r"'/data/it'\''s'"));
        assert!(!BUSY_CHECK_CMD.contains("grep -E"));
        for cmd in [BUSY_CHECK_CMD, &walk, &size_walk, &df] {
            for forbidden in ["head ", "tail ", "grep -E", "scp ", "sha256sum"] {
                assert!(!cmd.contains(forbidden), "{forbidden:?} in {cmd}");
            }
        }
        assert!(parse_busy("2\n"));
        assert!(!parse_busy("0\n"));
        assert!(!parse_busy(""));
    }
}
