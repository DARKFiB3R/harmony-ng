//! Flash partition backup and verification before switching a Hub to Linux 6.18
//! (`docs/APP_TOOLS_CONTRACTS.md` §7.3.3 M3.3 `partition_backup`; ported from
//! `tools/install_kernel6.py`).
//!
//! Saves the six partitions in [`BACKUP_PARTS`] (`kernel`, `kernel2`, `root`,
//! `mfg`, `data`, `cache`) into a new directory under `backups_dir`:
//!
//! - Validates all partition sizes from `/proc/mtd` before stopping services.
//! - Reuses an already-marked complete backup from the same boot when
//!   requested and Harmony-NG's `hub_daemon` is still absent.
//! - Stops Harmony-NG and stock services (graceful `killall -15 hub_rf` before
//!   `killall -9`, setting [`LED_WORKING`]) so no live daemon mutates flash
//!   between `cat` and `md5sum`.
//! - Streams each `/dev/mtdN` into a private, exclusively created `.part` file
//!   (`0o600` on Unix) with a drop guard, rejects oversized or truncated reads,
//!   verifies its MD5 against the Hub's `md5sum`, computes its SHA-256, and
//!   publishes atomically via [`stock_export::publish_part`] (hard link with
//!   `create_new` copy fallback for exFAT / no-hardlink drives).
//! - Writes `SHA256SUMS` for offline verification and marks [`BACKUP_MARK`] on
//!   the Hub only after all six partitions pass.
//! - Automatically restarts services with a fresh uncancelled deadline if
//!   backup fails after stopping them.

use std::fs::{self, File};
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime};

use md5::Md5;
use serde::Serialize;
use sha2::{Digest, Sha256};
use thiserror::Error;

use crate::hub::stock_export::{self, Remote, SshError};
use crate::hub::system::{
    check_ready_for_write, is_complete_backup, mtd_partition, mtd_size, HubSystem, MtdPartition,
    SystemError, SystemState, BACKUP_MARK, BACKUP_PARTS, LED_WORKING,
};
use crate::output::Output;
use crate::ssh::{quote, Limits};

/// Name of the SHA-256 manifest written inside each partition backup folder.
pub const SHA256SUMS_FILE: &str = "SHA256SUMS";

/// Stop Harmony-NG and stock services before reading flash partitions
/// (`tools/install_kernel6.py: Installer.stop_services`).
pub const STOP_SERVICES_CMD: &str =
    "touch /tmp/harmony_stop; for p in $(cat /tmp/harmony_supervisors.pid 2>/dev/null); \
     do kill -9 $p; done; killall -15 hub_rf 2>/dev/null; sleep 1; \
     killall -9 hub_rf hub_btstack hub_daemon hal luaworks 2>/dev/null; sleep 2; true";

/// Restart Harmony-NG services after a refusal or failed backup
/// (`tools/install_kernel6.py: Installer.start_services`).
pub const START_SERVICES_CMD: &str =
    "rm -f /tmp/harmony_stop; (/data/harmony/init.sh start >/dev/null 2>&1 &); true";

/// Check [`BACKUP_MARK`] only when `hub_daemon` is absent (an earlier switch
/// run in this same boot left the backup behind).
const READ_MARK_CMD: &str =
    "[ -e /data/harmony/bin/hub_daemon ] || cat /tmp/k6_backup_done 2>/dev/null; true";

const QUICK_TIMEOUT: Duration = Duration::from_secs(30);
const CLEANUP_TIMEOUT: Duration = Duration::from_secs(15);
const STREAM_IDLE: Duration = Duration::from_secs(120);
const STREAM_TIMEOUT: Duration = Duration::from_secs(900);
const MAX_LOCAL_HASH_BYTES: u64 = 128 * 1024 * 1024;
const PART_EXT: &str = "part";

fn step_limits<'a>(caller: &'a Limits<'a>, cap: Duration) -> Limits<'a> {
    Limits {
        timeout: caller.timeout.min(cap),
        cancelled: caller.cancelled,
    }
}

/// Uncancelled short budget so cleanup restarts services even after caller
/// cancellation.
fn cleanup_limits() -> Limits<'static> {
    Limits {
        timeout: CLEANUP_TIMEOUT,
        cancelled: &|| false,
    }
}

/// Default limits for [`backup_partitions`] (15 min overall, non-cancelled).
pub fn default_limits() -> Limits<'static> {
    Limits {
        timeout: STREAM_TIMEOUT,
        cancelled: &|| false,
    }
}

/// Options controlling [`backup_partitions`].
#[derive(Debug, Clone)]
pub struct BackupOptions<'a> {
    /// Label used when generating the timestamped folder name (for example a
    /// Hub hostname or sanitized tag). Ignored when `dir_name` is set.
    pub label: &'a str,
    /// Optional explicit folder name under `backups_dir` (validated by
    /// [`is_valid_backup_name`]).
    pub dir_name: Option<&'a str>,
    /// Reuse a complete backup referenced by [`BACKUP_MARK`] from the same boot
    /// when `/data/harmony/bin/hub_daemon` is absent.
    pub reuse_marked: bool,
    /// Stop Harmony-NG and stock services before reading partitions, and start
    /// them again if backing up fails.
    pub stop_services: bool,
}

impl<'a> BackupOptions<'a> {
    pub fn new(label: &'a str) -> Self {
        Self {
            label,
            dir_name: None,
            reuse_marked: true,
            stop_services: true,
        }
    }
}

/// Verified metadata for a single backed-up flash partition.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct PartitionRecord {
    pub part: String,
    pub dev: String,
    pub bytes: u64,
    pub md5: String,
    pub sha256: String,
}

/// Verified result of [`backup_partitions`].
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct PartitionBackup {
    pub dir: PathBuf,
    pub folder_name: String,
    pub reused: bool,
    pub marked: bool,
    pub partitions: Vec<PartitionRecord>,
}

impl Output for PartitionBackup {
    fn render_text(&self) -> String {
        let state = if self.reused { "reused" } else { "created" };
        let mut lines = vec![format!(
            "backup: {} ({state}, {} partitions, marked={})",
            self.dir.display(),
            self.partitions.len(),
            self.marked
        )];
        for rec in &self.partitions {
            lines.push(format!(
                "  {:<8} {:>8} bytes  sha256:{}",
                rec.part, rec.bytes, rec.sha256
            ));
        }
        lines.join("\n")
    }
}

/// Errors returned by `hub::system::backup`.
#[derive(Debug, Error)]
pub enum BackupError {
    #[error(transparent)]
    System(#[from] SystemError),

    #[error(transparent)]
    Ssh(#[from] SshError),

    #[error("local backup I/O failed at {}: {error}", path.display())]
    Local { path: PathBuf, error: io::Error },

    #[error("partition backup requires stock 2.6.31 or old-layout 6.18 (found {0})")]
    UnsupportedSystem(HubSystem),

    #[error("invalid backup folder name: {0:?}")]
    InvalidBackupName(String),

    #[error("reading partition \"{part}\" failed (exit status {status:?})")]
    ReadFailed { part: String, status: Option<u32> },

    #[error("partition \"{part}\" size mismatch: expected {expected} bytes, got {got}")]
    SizeMismatch {
        part: String,
        expected: u64,
        got: u64,
    },

    #[error("partition \"{part}\" MD5 mismatch between the Hub and the local copy")]
    Md5Mismatch { part: String },

    #[error("could not read remote MD5 checksum for partition \"{0}\"")]
    RemoteMd5Missing(String),

    #[error("backup folder {} is missing or invalid against {SHA256SUMS_FILE}", .0.display())]
    InvalidManifest(PathBuf),

    #[error("checksum mismatch for {file} in {}", dir.display())]
    ManifestMismatch { dir: PathBuf, file: String },
}

/// True when `name` is a single safe ASCII directory name (no path separators,
/// not empty, not `.` or `..`).
pub fn is_valid_backup_name(name: &str) -> bool {
    !name.is_empty()
        && name != "."
        && name != ".."
        && name.len() <= 128
        && name
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.'))
}

/// Sanitize an arbitrary label into safe `[A-Za-z0-9._-]` characters for a
/// backup folder name, defaulting to `"hub"` when nothing usable remains.
pub fn sanitize_label(label: &str) -> String {
    let mut out = String::with_capacity(label.len().min(64));
    for ch in label.chars() {
        if out.len() >= 64 {
            break;
        }
        if ch.is_ascii_alphanumeric() || matches!(ch, '-' | '_' | '.') {
            out.push(ch);
        } else if !out.ends_with('_') && !out.is_empty() {
            out.push('_');
        }
    }
    let trimmed = out.trim_matches(['.', '_', '-']);
    if trimmed.is_empty() {
        "hub".to_owned()
    } else {
        trimmed.to_owned()
    }
}

/// Default folder name (`<label>-<YYYYmmdd-HHMMSS>` UTC), matching
/// `tools/install_kernel6.py`'s backup naming.
pub fn make_folder_name(label: &str, at: SystemTime) -> String {
    let ts = stock_export::timestamp(at).replace('_', "-");
    format!("{}-{ts}", sanitize_label(label))
}

/// Best-effort Hub front LED write (`docs/HUB_LED.md`).
pub fn set_led(remote: &mut dyn Remote, value: u8, limits: &Limits) {
    let cmd = format!("echo {value} > /sys/class/input/input0/led 2>/dev/null; true");
    let _ = remote.exec(&cmd, b"", &step_limits(limits, QUICK_TIMEOUT));
}

/// Stop Harmony-NG and stock services and set [`LED_WORKING`].
pub fn stop_services(remote: &mut dyn Remote, limits: &Limits) -> Result<(), BackupError> {
    let out = remote.exec(STOP_SERVICES_CMD, b"", &step_limits(limits, QUICK_TIMEOUT))?;
    if !out.success() {
        return Err(BackupError::System(SystemError::InvalidOutput(
            "stop_services",
        )));
    }
    set_led(remote, LED_WORKING, limits);
    Ok(())
}

/// Best-effort restart of Harmony-NG services.
pub fn start_services(remote: &mut dyn Remote, limits: &Limits) {
    let _ = remote.exec(START_SERVICES_CMD, b"", &step_limits(limits, QUICK_TIMEOUT));
}

/// Check if an earlier switch run in this same boot left a complete partition
/// backup referenced by [`BACKUP_MARK`]. Returns `None` when `hub_daemon`
/// exists, the mark is absent/invalid, or the local backup folder is incomplete.
pub fn existing_backup(
    remote: &mut dyn Remote,
    backups_dir: &Path,
    limits: &Limits,
) -> Result<Option<(String, PathBuf)>, BackupError> {
    let out = remote.exec(READ_MARK_CMD, b"", &step_limits(limits, QUICK_TIMEOUT))?;
    if !out.success() {
        return Ok(None);
    }
    let name = out.stdout_text().trim().to_owned();
    if !is_valid_backup_name(&name) {
        return Ok(None);
    }
    let dir = backups_dir.join(&name);
    if is_complete_backup(&dir) {
        Ok(Some((name, dir)))
    } else {
        Ok(None)
    }
}

/// Delete a `.part` file on drop if it was not published.
struct PartGuard {
    path: PathBuf,
}

impl PartGuard {
    fn new(path: PathBuf) -> Self {
        Self { path }
    }

    fn publish(&mut self, final_path: &Path) -> io::Result<()> {
        stock_export::publish_part(&mut self.path, final_path)
    }
}

impl Drop for PartGuard {
    fn drop(&mut self) {
        if !self.path.as_os_str().is_empty() {
            let _ = fs::remove_file(&self.path);
        }
    }
}

struct HashWriter<'a> {
    file: &'a mut File,
    part: String,
    expected: u64,
    written: u64,
    overflowed: &'a mut bool,
    md5: Md5,
    sha256: Sha256,
}

impl Write for HashWriter<'_> {
    fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
        let next = self.written.saturating_add(buf.len() as u64);
        if next > self.expected {
            *self.overflowed = true;
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                format!(
                    "partition {} exceeded expected size of {} bytes",
                    self.part, self.expected
                ),
            ));
        }
        self.file.write_all(buf)?;
        self.md5.update(buf);
        self.sha256.update(buf);
        self.written = next;
        Ok(buf.len())
    }

    fn flush(&mut self) -> io::Result<()> {
        self.file.flush()
    }
}

fn hex_lower(bytes: &[u8]) -> String {
    let mut out = String::with_capacity(bytes.len() * 2);
    for b in bytes {
        use std::fmt::Write as _;
        let _ = write!(out, "{b:02x}");
    }
    out
}

fn parse_md5_token(stdout: &str) -> Option<String> {
    let tok = stdout.split_whitespace().next()?;
    if tok.len() == 32 && tok.bytes().all(|b| b.is_ascii_hexdigit()) {
        Some(tok.to_ascii_lowercase())
    } else {
        None
    }
}

fn hash_local_file(path: &Path, max_bytes: u64) -> Result<(u64, String, String), BackupError> {
    let meta = fs::metadata(path).map_err(|error| BackupError::Local {
        path: path.to_path_buf(),
        error,
    })?;
    if !meta.is_file() || meta.len() > max_bytes {
        return Err(BackupError::InvalidManifest(
            path.parent().unwrap_or(path).to_path_buf(),
        ));
    }
    let mut file = File::open(path).map_err(|error| BackupError::Local {
        path: path.to_path_buf(),
        error,
    })?;
    let mut md5 = Md5::new();
    let mut sha256 = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    let mut total = 0u64;
    loop {
        let n = file.read(&mut buf).map_err(|error| BackupError::Local {
            path: path.to_path_buf(),
            error,
        })?;
        if n == 0 {
            break;
        }
        total = total.saturating_add(n as u64);
        md5.update(&buf[..n]);
        sha256.update(&buf[..n]);
    }
    Ok((
        total,
        hex_lower(&md5.finalize()),
        hex_lower(&sha256.finalize()),
    ))
}

fn resolve_backup_parts(state: &SystemState) -> Result<Vec<(MtdPartition, u64)>, BackupError> {
    let mut resolved = Vec::with_capacity(BACKUP_PARTS.len());
    let mtd_text = state
        .partitions
        .iter()
        .map(|p| {
            format!(
                "mtd{}: {:08x} {:08x} \"{}\"\n",
                p.index, p.size, p.erasesize, p.name
            )
        })
        .collect::<String>();
    for name in BACKUP_PARTS {
        let part = mtd_partition(&state.partitions, name)?;
        let size = mtd_size(&mtd_text, name)?;
        resolved.push((part.clone(), size));
    }
    Ok(resolved)
}

/// Stream a single MTD partition to `<dest_dir>/<part>.bin`, verify its byte
/// count and remote MD5, and publish atomically via [`stock_export::publish_part`].
pub fn pull_partition(
    remote: &mut dyn Remote,
    part: &MtdPartition,
    dest_dir: &Path,
    limits: &Limits,
    progress: &mut dyn FnMut(&str, u64, u64),
) -> Result<PartitionRecord, BackupError> {
    let final_path = dest_dir.join(format!("{}.bin", part.name));
    let part_path = dest_dir.join(format!("{}.bin.{PART_EXT}", part.name));
    let mut file = stock_export::create(&part_path).map_err(|error| BackupError::Local {
        path: part_path.clone(),
        error,
    })?;
    let mut guard = PartGuard::new(part_path.clone());

    let cmd = format!("cat {}", quote(&part.dev));
    let mut overflowed = false;
    let mut writer = HashWriter {
        file: &mut file,
        part: part.name.clone(),
        expected: part.size,
        written: 0,
        overflowed: &mut overflowed,
        md5: Md5::new(),
        sha256: Sha256::new(),
    };
    let expected = part.size;
    let name = part.name.clone();
    let mut on_chunk = |bytes: u64| progress(&name, bytes, expected);
    let stream_res = remote.exec_to(
        &cmd,
        &mut writer,
        STREAM_IDLE,
        &step_limits(limits, STREAM_TIMEOUT),
        &mut on_chunk,
    );
    let written = writer.written;
    let local_md5 = hex_lower(&writer.md5.finalize());
    let local_sha256 = hex_lower(&writer.sha256.finalize());

    if overflowed {
        return Err(BackupError::SizeMismatch {
            part: part.name.clone(),
            expected: part.size,
            got: written.saturating_add(1),
        });
    }

    let (status, _stderr) = match stream_res {
        Ok(res) => res,
        Err(err) => return Err(BackupError::Ssh(err)),
    };

    if status != Some(0) {
        return Err(BackupError::ReadFailed {
            part: part.name.clone(),
            status,
        });
    }
    if written != part.size {
        return Err(BackupError::SizeMismatch {
            part: part.name.clone(),
            expected: part.size,
            got: written,
        });
    }

    file.flush()
        .and_then(|()| file.sync_all())
        .map_err(|error| BackupError::Local {
            path: part_path.clone(),
            error,
        })?;
    drop(file);

    let md5_cmd = format!("md5sum {}", quote(&part.dev));
    let md5_out = remote.exec(&md5_cmd, b"", &step_limits(limits, QUICK_TIMEOUT))?;
    if !md5_out.success() {
        return Err(BackupError::RemoteMd5Missing(part.name.clone()));
    }
    let remote_md5 = parse_md5_token(&md5_out.stdout_text())
        .ok_or_else(|| BackupError::RemoteMd5Missing(part.name.clone()))?;
    if remote_md5 != local_md5 {
        return Err(BackupError::Md5Mismatch {
            part: part.name.clone(),
        });
    }

    guard
        .publish(&final_path)
        .map_err(|error| BackupError::Local {
            path: final_path,
            error,
        })?;

    Ok(PartitionRecord {
        part: part.name.clone(),
        dev: part.dev.clone(),
        bytes: written,
        md5: local_md5,
        sha256: local_sha256,
    })
}

fn write_manifest(dir: &Path, records: &[PartitionRecord]) -> Result<(), BackupError> {
    let manifest_path = dir.join(SHA256SUMS_FILE);
    let part_path = dir.join(format!("{SHA256SUMS_FILE}.{PART_EXT}"));
    let mut body = String::new();
    for rec in records {
        body.push_str(&format!("{}  {}.bin\n", rec.sha256, rec.part));
    }
    let mut file = stock_export::create(&part_path).map_err(|error| BackupError::Local {
        path: part_path.clone(),
        error,
    })?;
    let mut guard = PartGuard::new(part_path.clone());
    file.write_all(body.as_bytes())
        .and_then(|()| file.flush())
        .and_then(|()| file.sync_all())
        .map_err(|error| BackupError::Local {
            path: part_path,
            error,
        })?;
    drop(file);
    guard
        .publish(&manifest_path)
        .map_err(|error| BackupError::Local {
            path: manifest_path,
            error,
        })
}

/// Verify that every partition file listed in `SHA256SUMS` exists in `dir` and
/// matches its recorded SHA-256 checksum.
pub fn verify_manifest(dir: &Path) -> Result<Vec<PartitionRecord>, BackupError> {
    let manifest_path = dir.join(SHA256SUMS_FILE);
    let text = fs::read_to_string(&manifest_path)
        .map_err(|_| BackupError::InvalidManifest(dir.to_path_buf()))?;
    let mut records: Vec<PartitionRecord> = Vec::new();
    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let Some((sha, filename)) = trimmed.split_once("  ") else {
            return Err(BackupError::InvalidManifest(dir.to_path_buf()));
        };
        let Some(part_name) = filename.strip_suffix(".bin") else {
            return Err(BackupError::InvalidManifest(dir.to_path_buf()));
        };
        if sha.len() != 64
            || !sha.bytes().all(|b| b.is_ascii_hexdigit())
            || !is_valid_backup_name(filename)
        {
            return Err(BackupError::InvalidManifest(dir.to_path_buf()));
        }
        if records.iter().any(|r| r.part == part_name) {
            return Err(BackupError::InvalidManifest(dir.to_path_buf()));
        }
        let file_path = dir.join(filename);
        let (bytes, md5, actual_sha) = hash_local_file(&file_path, MAX_LOCAL_HASH_BYTES)?;
        if !actual_sha.eq_ignore_ascii_case(sha) {
            return Err(BackupError::ManifestMismatch {
                dir: dir.to_path_buf(),
                file: filename.to_owned(),
            });
        }
        records.push(PartitionRecord {
            part: part_name.to_owned(),
            dev: String::new(),
            bytes,
            md5,
            sha256: actual_sha,
        });
    }
    if BACKUP_PARTS
        .iter()
        .any(|p| !records.iter().any(|r| r.part == *p))
    {
        return Err(BackupError::InvalidManifest(dir.to_path_buf()));
    }
    Ok(records)
}

fn load_reused_backup(
    name: String,
    dir: PathBuf,
    parts: &[(MtdPartition, u64)],
) -> Result<Option<PartitionBackup>, BackupError> {
    let manifest_path = dir.join(SHA256SUMS_FILE);
    if fs::symlink_metadata(&manifest_path).is_ok() {
        let records = match verify_manifest(&dir) {
            Ok(recs) => recs,
            Err(
                BackupError::InvalidManifest(_)
                | BackupError::ManifestMismatch { .. }
                | BackupError::Local { .. },
            ) => return Ok(None),
            Err(err) => return Err(err),
        };
        let mut ordered = Vec::with_capacity(parts.len());
        for (part, expected_size) in parts {
            let Some(rec) = records.iter().find(|r| r.part == part.name) else {
                return Ok(None);
            };
            if rec.bytes != *expected_size {
                return Ok(None);
            }
            ordered.push(PartitionRecord {
                part: part.name.clone(),
                dev: part.dev.clone(),
                bytes: rec.bytes,
                md5: rec.md5.clone(),
                sha256: rec.sha256.clone(),
            });
        }
        return Ok(Some(PartitionBackup {
            dir,
            folder_name: name,
            reused: true,
            marked: true,
            partitions: ordered,
        }));
    }

    // Backups created by tools/install_kernel6.py have no SHA256SUMS file:
    // require every partition file to match the expected /proc/mtd size.
    let mut records = Vec::with_capacity(parts.len());
    for (part, expected_size) in parts {
        let path = dir.join(format!("{}.bin", part.name));
        let (bytes, md5, sha256) = hash_local_file(&path, MAX_LOCAL_HASH_BYTES)?;
        if bytes != *expected_size {
            return Ok(None);
        }
        records.push(PartitionRecord {
            part: part.name.clone(),
            dev: part.dev.clone(),
            bytes,
            md5,
            sha256,
        });
    }
    Ok(Some(PartitionBackup {
        dir,
        folder_name: name,
        reused: true,
        marked: true,
        partitions: records,
    }))
}

/// Take a verified backup of all six [`BACKUP_PARTS`] before switching a Hub
/// from stock 2.6.31 or old-layout 6.18 (`docs/APP_TOOLS_CONTRACTS.md` §7.3.3 M3.3).
pub fn backup_partitions(
    remote: &mut dyn Remote,
    backups_dir: &Path,
    state: &SystemState,
    options: &BackupOptions<'_>,
    limits: &Limits,
    progress: &mut dyn FnMut(&str, u64, u64),
) -> Result<PartitionBackup, BackupError> {
    check_ready_for_write(state)?;
    if state.system == HubSystem::K6 {
        return Err(BackupError::UnsupportedSystem(state.system));
    }

    let parts = resolve_backup_parts(state)?;

    if let Some(explicit) = options.dir_name {
        if !is_valid_backup_name(explicit) {
            return Err(BackupError::InvalidBackupName(explicit.to_owned()));
        }
    }

    let mut stopped = false;
    let result = (|| {
        if options.stop_services {
            // Set before sending STOP_SERVICES_CMD: a timeout, cancel, or drop
            // mid-stop may already have written /tmp/harmony_stop or killed daemons.
            stopped = true;
            stop_services(remote, limits)?;
        }

        if options.reuse_marked {
            if let Some((name, dir)) = existing_backup(remote, backups_dir, limits)? {
                if let Some(reused) = load_reused_backup(name, dir, &parts)? {
                    return Ok(reused);
                }
            }
        }

        let folder_name = match options.dir_name {
            Some(explicit) => explicit.to_owned(),
            None => make_folder_name(options.label, SystemTime::now()),
        };

        fs::create_dir_all(backups_dir).map_err(|error| BackupError::Local {
            path: backups_dir.to_path_buf(),
            error,
        })?;
        let dest_dir = backups_dir.join(&folder_name);
        fs::create_dir(&dest_dir).map_err(|error| BackupError::Local {
            path: dest_dir.clone(),
            error,
        })?;

        let mut records = Vec::with_capacity(parts.len());
        for (part, _size) in &parts {
            records.push(pull_partition(remote, part, &dest_dir, limits, progress)?);
        }
        write_manifest(&dest_dir, &records)?;
        let mark_cmd = format!("echo {} > {BACKUP_MARK}", quote(&folder_name));
        let mark_out = remote.exec(&mark_cmd, b"", &step_limits(limits, QUICK_TIMEOUT))?;
        let marked = mark_out.success();
        Ok(PartitionBackup {
            dir: dest_dir.clone(),
            folder_name: folder_name.clone(),
            reused: false,
            marked,
            partitions: records,
        })
    })();

    if result.is_err() && stopped {
        start_services(remote, &cleanup_limits());
    }
    result
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::hub::stock_export::Output as Answer;
    use crate::hub::system::parse_proc_mtd;
    use std::collections::BTreeMap;
    use tempfile::TempDir;

    const STOCK_MTD: &str = "\
dev:    size   erasesize  name
mtd0: 00040000 00010000 \"u-boot\"
mtd1: 00001000 00010000 \"kernel\"
mtd2: 00001000 00010000 \"kernel2\"
mtd3: 00001000 00010000 \"root\"
mtd4: 00001000 00010000 \"mfg\"
mtd5: 00001000 00010000 \"data\"
mtd6: 00001000 00010000 \"cache\"
";

    const K6_MTD: &str = "\
dev:    size   erasesize  name
mtd0: 00040000 00010000 \"u-boot\"
mtd1: 00001000 00010000 \"kernel\"
mtd2: 00001000 00010000 \"root\"
mtd3: 00001000 00010000 \"mfg\"
mtd4: 00002000 00010000 \"data\"
";

    fn ok(out: &str) -> Answer {
        Answer {
            status: Some(0),
            stdout: out.as_bytes().to_vec(),
            stderr: Vec::new(),
        }
    }

    fn stock_state(stick_boot: bool, busy: bool) -> SystemState {
        SystemState {
            system: HubSystem::Stock2631,
            kernel_release: "2.6.31.11".to_owned(),
            stick_boot,
            has_uboot_ng: false,
            busy,
            partitions: parse_proc_mtd(STOCK_MTD),
        }
    }

    fn part_data(seed: u8, len: usize) -> Vec<u8> {
        (0..len).map(|i| seed.wrapping_add(i as u8)).collect()
    }

    struct FakeHub {
        parts: BTreeMap<String, Vec<u8>>,
        mark: Option<String>,
        hub_daemon_present: bool,
        fail_stop_services: bool,
        wrap_writer_err_as_transport: bool,
        corrupt_md5_for: Option<String>,
        fail_read_for: Option<String>,
        truncate_for: Option<String>,
        oversize_for: Option<String>,
        commands: Vec<String>,
    }

    impl FakeHub {
        fn new() -> Self {
            let mut parts = BTreeMap::new();
            for (idx, _name) in BACKUP_PARTS.iter().enumerate() {
                parts.insert(
                    format!("/dev/mtd{}", idx + 1),
                    part_data(idx as u8 + 1, 4096),
                );
            }
            Self {
                parts,
                mark: None,
                hub_daemon_present: false,
                fail_stop_services: false,
                wrap_writer_err_as_transport: false,
                corrupt_md5_for: None,
                fail_read_for: None,
                truncate_for: None,
                oversize_for: None,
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
            if command == READ_MARK_CMD {
                if self.hub_daemon_present {
                    return Ok(ok(""));
                }
                return Ok(ok(self.mark.as_deref().unwrap_or("")));
            }
            if command == STOP_SERVICES_CMD {
                if self.fail_stop_services {
                    return Err(SshError::Transport("connection dropped".to_owned()));
                }
                return Ok(ok(""));
            }
            if command == START_SERVICES_CMD {
                return Ok(ok(""));
            }
            if command.contains("/sys/class/input/input0/led") {
                return Ok(ok(""));
            }
            if let Some(rest) = command.strip_prefix("md5sum '") {
                let dev = rest.trim_end_matches('\'');
                if self.corrupt_md5_for.as_deref() == Some(dev) {
                    return Ok(ok(&format!("{}  {dev}\n", "0".repeat(32))));
                }
                if let Some(bytes) = self.parts.get(dev) {
                    let md5 = hex_lower(&Md5::digest(bytes));
                    return Ok(ok(&format!("{md5}  {dev}\n")));
                }
            }
            if let Some(rest) = command.strip_prefix("echo '") {
                if let Some((name, _)) = rest.split_once(&format!("' > {BACKUP_MARK}")) {
                    self.mark = Some(name.to_owned());
                    return Ok(ok(""));
                }
            }
            Ok(Answer {
                status: Some(1),
                ..Answer::default()
            })
        }

        fn exec_to(
            &mut self,
            command: &str,
            out: &mut dyn Write,
            _idle: Duration,
            _limits: &Limits,
            progress: &mut dyn FnMut(u64),
        ) -> Result<(Option<u32>, Vec<u8>), SshError> {
            self.commands.push(command.to_owned());
            let Some(dev) = command
                .strip_prefix("cat '")
                .and_then(|s| s.strip_suffix('\''))
            else {
                return Ok((Some(1), Vec::new()));
            };
            if self.fail_read_for.as_deref() == Some(dev) {
                return Ok((Some(1), b"read error".to_vec()));
            }
            let Some(bytes) = self.parts.get(dev) else {
                return Ok((Some(1), Vec::new()));
            };
            let payload: Vec<u8> = if self.truncate_for.as_deref() == Some(dev) {
                bytes[..bytes.len() - 16].to_vec()
            } else if self.oversize_for.as_deref() == Some(dev) {
                let mut extra = bytes.clone();
                extra.extend_from_slice(&[0xaa; 64]);
                extra
            } else {
                bytes.clone()
            };
            let write_res = out.write_all(&payload);
            if let Err(err) = write_res {
                return Err(if self.wrap_writer_err_as_transport {
                    SshError::Transport(err.to_string())
                } else {
                    SshError::Local(err)
                });
            }
            progress(payload.len() as u64);
            Ok((Some(0), Vec::new()))
        }
    }

    #[test]
    fn backs_up_all_six_partitions_writes_manifest_and_marks_hub() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-20261231-120000"),
            ..BackupOptions::new("hub")
        };
        let mut seen = Vec::new();

        let backup = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |part, done, total| seen.push((part.to_owned(), done, total)),
        )
        .unwrap();

        assert!(!backup.reused);
        assert!(backup.marked);
        assert_eq!(backup.folder_name, "hub-20261231-120000");
        assert_eq!(backup.partitions.len(), BACKUP_PARTS.len());
        assert_eq!(seen.len(), BACKUP_PARTS.len());
        assert_eq!(hub.mark.as_deref(), Some("hub-20261231-120000"));
        assert!(hub.commands.iter().any(|c| c == STOP_SERVICES_CMD));
        assert!(!hub.commands.iter().any(|c| c == START_SERVICES_CMD));
        assert!(backup.render_text().contains("created"));

        let verified = verify_manifest(&backup.dir).unwrap();
        assert_eq!(verified.len(), BACKUP_PARTS.len());
        for rec in &backup.partitions {
            assert_eq!(rec.bytes, 4096);
            assert_eq!(rec.md5.len(), 32);
            assert_eq!(rec.sha256.len(), 64);
            assert!(backup.dir.join(format!("{}.bin", rec.part)).is_file());
            assert!(!backup.dir.join(format!("{}.bin.part", rec.part)).exists());
        }
    }

    #[test]
    fn reuses_complete_marked_backup_and_still_stops_services() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-first"),
            ..BackupOptions::new("hub")
        };
        let first = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();
        hub.commands.clear();

        let second_opts = BackupOptions {
            dir_name: Some("hub-second"),
            ..BackupOptions::new("hub")
        };
        let second = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &second_opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();
        assert!(second.reused);
        assert_eq!(second.dir, first.dir);
        assert!(hub.commands.iter().any(|c| c == STOP_SERVICES_CMD));
        assert!(!hub.commands.iter().any(|c| c.starts_with("cat '/dev/mtd")));
        assert!(!dir.path().join("hub-second").exists());
    }

    #[test]
    fn reuses_legacy_backup_without_manifest_by_size() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-legacy"),
            ..BackupOptions::new("hub")
        };
        let first = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();
        fs::remove_file(first.dir.join(SHA256SUMS_FILE)).unwrap();
        hub.commands.clear();

        let second_opts = BackupOptions {
            dir_name: Some("hub-second"),
            ..BackupOptions::new("hub")
        };
        let second = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &second_opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();
        assert!(second.reused);
        assert_eq!(second.dir, first.dir);
        assert!(hub.commands.iter().any(|c| c == STOP_SERVICES_CMD));
        assert!(!hub.commands.iter().any(|c| c.starts_with("cat '/dev/mtd")));
    }

    #[test]
    fn rejects_reused_backup_when_byte_flipped_and_takes_fresh_backup() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-first"),
            ..BackupOptions::new("hub")
        };
        let first = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();

        // Flip one byte while keeping the exact partition size.
        let root_path = first.dir.join("root.bin");
        let mut bytes = fs::read(&root_path).unwrap();
        bytes[0] ^= 0x01;
        fs::write(&root_path, &bytes).unwrap();
        hub.commands.clear();

        let second_opts = BackupOptions {
            dir_name: Some("hub-second"),
            ..BackupOptions::new("hub")
        };
        let second = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &second_opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();
        assert!(!second.reused);
        assert_eq!(second.folder_name, "hub-second");
        assert_eq!(hub.mark.as_deref(), Some("hub-second"));
        assert!(hub.commands.iter().any(|c| c == STOP_SERVICES_CMD));
        assert_eq!(
            verify_manifest(&second.dir).unwrap().len(),
            BACKUP_PARTS.len()
        );
    }

    #[test]
    fn restarts_services_when_stop_services_itself_fails() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        hub.fail_stop_services = true;
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-stop-fail"),
            ..BackupOptions::new("hub")
        };
        let err = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap_err();
        assert!(matches!(err, BackupError::Ssh(SshError::Transport(_))));
        assert!(hub.commands.iter().any(|c| c == STOP_SERVICES_CMD));
        assert!(hub.commands.iter().any(|c| c == START_SERVICES_CMD));
        assert!(!dir.path().join("hub-stop-fail").exists());
    }

    #[test]
    fn classifies_oversized_partition_as_size_mismatch_when_exec_to_wraps_error() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        hub.oversize_for = Some("/dev/mtd3".to_owned());
        hub.wrap_writer_err_as_transport = true;
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-oversize-wrap"),
            ..BackupOptions::new("hub")
        };
        let err = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap_err();
        assert!(matches!(
            err,
            BackupError::SizeMismatch { ref part, .. } if part == "root"
        ));
        assert!(hub.commands.iter().any(|c| c == START_SERVICES_CMD));
    }

    #[test]
    fn does_not_reuse_backup_when_hub_daemon_is_present() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-first"),
            ..BackupOptions::new("hub")
        };
        let _ = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();

        hub.hub_daemon_present = true;
        assert!(existing_backup(&mut hub, dir.path(), &default_limits())
            .unwrap()
            .is_none());
    }

    #[test]
    fn restarts_services_and_cleans_part_on_md5_or_size_failure() {
        let state = stock_state(false, false);
        for mode in ["md5", "truncate", "oversize", "read_fail"] {
            let dir = TempDir::new().unwrap();
            let mut hub = FakeHub::new();
            match mode {
                "md5" => hub.corrupt_md5_for = Some("/dev/mtd3".to_owned()),
                "truncate" => hub.truncate_for = Some("/dev/mtd3".to_owned()),
                "oversize" => hub.oversize_for = Some("/dev/mtd3".to_owned()),
                _ => hub.fail_read_for = Some("/dev/mtd3".to_owned()),
            }
            let opts = BackupOptions {
                dir_name: Some("hub-fail"),
                ..BackupOptions::new("hub")
            };
            let err = backup_partitions(
                &mut hub,
                dir.path(),
                &state,
                &opts,
                &default_limits(),
                &mut |_, _, _| {},
            )
            .unwrap_err();
            match mode {
                "md5" => {
                    assert!(matches!(err, BackupError::Md5Mismatch { ref part } if part == "root"))
                }
                "truncate" | "oversize" => {
                    assert!(
                        matches!(err, BackupError::SizeMismatch { ref part, .. } if part == "root")
                    )
                }
                _ => assert!(
                    matches!(err, BackupError::ReadFailed { ref part, .. } if part == "root")
                ),
            }
            assert!(hub.mark.is_none(), "mark must not be written on {mode}");
            assert!(
                hub.commands.iter().any(|c| c == START_SERVICES_CMD),
                "services must restart on {mode}"
            );
            assert!(
                !dir.path().join("hub-fail/root.bin").exists(),
                "failed partition must not be published on {mode}"
            );
            assert!(
                !dir.path().join("hub-fail/root.bin.part").exists(),
                "part file must be removed on {mode}"
            );
        }
    }

    #[test]
    fn restarts_services_even_when_cancelled_after_stopping() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        hub.fail_read_for = Some("/dev/mtd1".to_owned());
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-cancel"),
            ..BackupOptions::new("hub")
        };
        let cancelled_limits = Limits {
            timeout: Duration::from_secs(30),
            cancelled: &|| true,
        };
        let mut saw_uncancelled_restart = false;
        // Wrap FakeHub to assert cleanup runs with an uncancelled budget.
        struct CancelAwareHub<'a> {
            inner: &'a mut FakeHub,
            saw_uncancelled_restart: &'a mut bool,
        }
        impl Remote for CancelAwareHub<'_> {
            fn exec(
                &mut self,
                command: &str,
                input: &[u8],
                limits: &Limits,
            ) -> Result<Answer, SshError> {
                if command == START_SERVICES_CMD {
                    if (limits.cancelled)() {
                        return Err(SshError::Transport("cancelled".to_owned()));
                    }
                    *self.saw_uncancelled_restart = true;
                }
                self.inner.exec(command, input, limits)
            }
            fn exec_to(
                &mut self,
                command: &str,
                out: &mut dyn Write,
                idle: Duration,
                limits: &Limits,
                progress: &mut dyn FnMut(u64),
            ) -> Result<(Option<u32>, Vec<u8>), SshError> {
                self.inner.exec_to(command, out, idle, limits, progress)
            }
        }
        let mut wrapped = CancelAwareHub {
            inner: &mut hub,
            saw_uncancelled_restart: &mut saw_uncancelled_restart,
        };
        let _ = backup_partitions(
            &mut wrapped,
            dir.path(),
            &state,
            &opts,
            &cancelled_limits,
            &mut |_, _, _| {},
        )
        .unwrap_err();
        assert!(saw_uncancelled_restart);
        assert!(hub.commands.iter().any(|c| c == START_SERVICES_CMD));
    }

    #[test]
    fn refuses_stick_boot_busy_and_unified_k6_and_invalid_names() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let opts = BackupOptions::new("hub");

        assert!(matches!(
            backup_partitions(
                &mut hub,
                dir.path(),
                &stock_state(true, false),
                &opts,
                &default_limits(),
                &mut |_, _, _| {},
            ),
            Err(BackupError::System(SystemError::StickBoot))
        ));
        assert!(matches!(
            backup_partitions(
                &mut hub,
                dir.path(),
                &stock_state(false, true),
                &opts,
                &default_limits(),
                &mut |_, _, _| {},
            ),
            Err(BackupError::System(SystemError::Busy))
        ));

        let k6 = SystemState {
            system: HubSystem::K6,
            kernel_release: "6.18.12-harmony".to_owned(),
            stick_boot: false,
            has_uboot_ng: true,
            busy: false,
            partitions: parse_proc_mtd(K6_MTD),
        };
        assert!(matches!(
            backup_partitions(
                &mut hub,
                dir.path(),
                &k6,
                &opts,
                &default_limits(),
                &mut |_, _, _| {},
            ),
            Err(BackupError::UnsupportedSystem(HubSystem::K6))
        ));

        for bad in ["", ".", "..", "../escape", "a/b", "a\\b", "bad name"] {
            assert!(!is_valid_backup_name(bad), "expected {bad:?} invalid");
            let bad_opts = BackupOptions {
                dir_name: Some(bad),
                ..BackupOptions::new("hub")
            };
            assert!(matches!(
                backup_partitions(
                    &mut hub,
                    dir.path(),
                    &stock_state(false, false),
                    &bad_opts,
                    &default_limits(),
                    &mut |_, _, _| {},
                ),
                Err(BackupError::InvalidBackupName(_))
            ));
        }
        assert_eq!(sanitize_label("My Hub/01!"), "My_Hub_01");
        assert_eq!(sanitize_label("///"), "hub");
        assert!(hub.commands.is_empty());
    }

    #[test]
    fn verify_manifest_detects_tampering_and_shell_commands_stay_busybox_safe() {
        let dir = TempDir::new().unwrap();
        let mut hub = FakeHub::new();
        let state = stock_state(false, false);
        let opts = BackupOptions {
            dir_name: Some("hub-verify"),
            ..BackupOptions::new("hub")
        };
        let backup = backup_partitions(
            &mut hub,
            dir.path(),
            &state,
            &opts,
            &default_limits(),
            &mut |_, _, _| {},
        )
        .unwrap();

        fs::write(backup.dir.join("mfg.bin"), vec![0xff; 4096]).unwrap();
        assert!(matches!(
            verify_manifest(&backup.dir),
            Err(BackupError::ManifestMismatch { ref file, .. }) if file == "mfg.bin"
        ));

        for cmd in [STOP_SERVICES_CMD, START_SERVICES_CMD, READ_MARK_CMD] {
            for forbidden in ["head ", "tail ", "grep -E", "scp ", "sha256sum"] {
                assert!(!cmd.contains(forbidden), "{forbidden:?} in {cmd}");
            }
        }
    }
}
