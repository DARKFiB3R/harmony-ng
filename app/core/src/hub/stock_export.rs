//! Stock settings export (`/cache` and `/data`) for an identity-checked Hub over
//! a single, already-trusted owner SSH session (M2, `docs/APP_TOOLS_CONTRACTS.md` §7.3).
//!
//! Read-only ladder (zero uploads to the Hub):
//! 1. Native `tar` (`/bin/tar`, `/usr/bin/tar`)
//! 2. Hub BusyBox `tar` (`/bin/busybox tar`, `/usr/bin/busybox tar`)
//!
//! On a standard stock Hub (BusyBox 1.13.4 has no `tar`, `find`, `stat`, or `dd`),
//! [`export`] returns [`Error::Tools`] (`can_offer_temporary() == true`). The caller
//! may then obtain explicit owner consent and run [`temporary::export_with_consent`]
//! to stage the pinned BusyBox temporarily in executable RAM (`tmpfs`), capture the
//! archive, verify it, and remove the temporary file.
//!
//! Note on live changes: with `tar`, only whether `/cache` is empty is compared before
//! and after the copy (matching `tools/root_hub_usb.py`); full live-tree diffing is not
//! performed.
//!
//! Note on identifiers: [`UnitId`] is [`crate::steps::UnitId`]. Even its SHA-256
//! [`unit_id::fingerprint`] is treated as **Personal** (`docs/APP_TOOLS_CONTRACTS.md` §5.1)
//! and redacted in [`Receipt`]'s `Debug` output.

use super::unit_id::{self, UnitId};
use crate::ssh::{Exit, Limits, Session};
use sha2::{Digest, Sha256};
use std::{
    fmt,
    fs::{self, File, OpenOptions},
    io::{self, Read, Write},
    path::{Path, PathBuf},
    time::{Duration, SystemTime, UNIX_EPOCH},
};

#[cfg(test)]
pub mod fixture;
mod readback;
pub mod temporary;
#[cfg(test)]
mod tests;

const MAX_BYTES: u64 = 128 * 1024 * 1024;
const WAIT: Duration = Duration::from_secs(20);
const STREAM_IDLE: Duration = Duration::from_secs(40);
const COPY_TIMEOUT: Duration = Duration::from_secs(180);
const STOCK: &str = "test -d /cache && test -d /data && test ! -L /cache && test ! -L /data && test ! -e /data/harmony && uname -r";
// An empty mount point is not proof the partition was mounted. Include hidden
// names. Only the boolean result is retained, never the directory listing.
const CACHE: &str =
    "test -r /cache && test -x /cache && grep -q ' /cache ' /proc/mounts && LC_ALL=C ls -A /cache";
const TAR: [&str; 4] = [
    "/bin/tar",
    "/usr/bin/tar",
    "/bin/busybox tar",
    "/usr/bin/busybox tar",
];

fn step_limits<'a>(caller: &'a Limits<'a>, cap: Duration) -> Limits<'a> {
    Limits {
        timeout: caller.timeout.min(cap),
        cancelled: caller.cancelled,
    }
}

/// Default limits for stock export steps (180 s overall, non-cancelled).
pub fn default_limits() -> Limits<'static> {
    Limits {
        timeout: COPY_TIMEOUT,
        cancelled: &|| false,
    }
}

/// Transport error returned by [`Remote`].
#[derive(Debug, thiserror::Error)]
pub enum SshError {
    #[error("{0}")]
    Transport(String),
    #[error("{0}")]
    Local(#[from] io::Error),
}

/// Output of a single remote command.
///
/// `Debug` prints only the exit status and byte lengths so factory records or
/// backup data never leak into logs.
#[derive(Clone, Default)]
pub struct Output {
    pub status: Option<u32>,
    pub stdout: Vec<u8>,
    pub stderr: Vec<u8>,
}

impl fmt::Debug for Output {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Output")
            .field("status", &self.status)
            .field("stdout_bytes", &self.stdout.len())
            .field("stderr_bytes", &self.stderr.len())
            .finish()
    }
}

impl Output {
    pub fn success(&self) -> bool {
        self.status == Some(0)
    }

    pub fn stdout_text(&self) -> String {
        String::from_utf8_lossy(&self.stdout).into_owned()
    }
}

/// Minimal remote command interface used by `unit_id` and `stock_export`.
/// Implemented for [`crate::ssh::Session`] and by deterministic test fakes.
pub trait Remote {
    fn exec(&mut self, command: &str, input: &[u8], limits: &Limits) -> Result<Output, SshError>;

    fn exec_to(
        &mut self,
        command: &str,
        out: &mut dyn Write,
        idle: Duration,
        limits: &Limits,
        progress: &mut dyn FnMut(u64),
    ) -> Result<(Option<u32>, Vec<u8>), SshError>;
}

impl Remote for Session {
    fn exec(&mut self, command: &str, input: &[u8], limits: &Limits) -> Result<Output, SshError> {
        let reply = if input.is_empty() {
            Session::exec(self, command, limits)
        } else {
            Session::exec_with_input(self, command, input, limits)
        }
        .map_err(|e| SshError::Transport(e.to_string()))?;
        let status = match reply.exit {
            Exit::Status(code) => Some(code),
            Exit::NoStatus | Exit::ConnectionLost => None,
        };
        Ok(Output {
            status,
            stdout: reply.stdout,
            stderr: reply.stderr,
        })
    }

    fn exec_to(
        &mut self,
        command: &str,
        out: &mut dyn Write,
        idle: Duration,
        limits: &Limits,
        progress: &mut dyn FnMut(u64),
    ) -> Result<(Option<u32>, Vec<u8>), SshError> {
        let (exit, stderr) = Session::exec_stream(self, command, out, idle, limits, progress)
            .map_err(|e| SshError::Transport(e.to_string()))?;
        let status = match exit {
            Exit::Status(code) => Some(code),
            Exit::NoStatus | Exit::ConnectionLost => None,
        };
        Ok((status, stderr))
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Method {
    HubArchive,
    BusyBoxArchive,
    TemporaryBusyBox,
    ExistingArchive,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Progress {
    Checking,
    CheckingTools,
    Temporary(temporary::Step),
    Copying(Method, u64),
    Verifying,
    Checksum,
}

/// Deliberately free of paths, device identifiers, SSH output and archive data.
#[derive(Debug, Clone, Copy, PartialEq, Eq, thiserror::Error)]
pub enum Error {
    #[error("The SSH connection stopped or did not return a result.")]
    Connection,
    #[error("This is not the selected Logitech Hub, or its identity could not be confirmed.")]
    Identity,
    #[error("This Hub could not confirm both Logitech settings folders.")]
    Folders,
    #[error("This Hub cannot make a TAR archive with its built-in tools.")]
    Tools,
    #[error("One or more items cannot be copied safely with the Hub's file tools.")]
    Unsupported,
    #[error("The Hub could not finish creating the archive. Keep the Hub connected and retry.")]
    ArchiveRead,
    #[error("The settings changed during the copy. Wait for the Hub to be idle and retry.")]
    Changed,
    #[error("The export did not pass the /cache and /data checks.")]
    Archive,
    #[error("The archive does not match its SHA-256 checksum or is missing.")]
    Digest,
    #[error("The private backup folder could not save the archive. Check space and permissions.")]
    Local,
}

impl Error {
    /// Only a missing capability may lead to the one-time consent screen (`temporary`).
    pub fn can_offer_temporary(self) -> bool {
        matches!(self, Self::Tools)
    }
}

impl From<io::Error> for Error {
    fn from(_: io::Error) -> Self {
        Self::Local
    }
}

impl From<SshError> for Error {
    fn from(e: SshError) -> Self {
        if matches!(e, SshError::Local(_)) {
            Self::Local
        } else {
            Self::Connection
        }
    }
}

#[derive(Clone)]
pub struct Receipt {
    unit: UnitId,
    path: PathBuf,
    method: Method,
    digest: String,
    entries: usize,
    bytes: u64,
    empty_cache: bool,
}

impl fmt::Debug for Receipt {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("Receipt")
            .field("unit", &"<personal>")
            .field("path", &"<personal>")
            .field("method", &self.method)
            .field("entries", &self.entries)
            .field("bytes", &self.bytes)
            .field("empty_cache", &self.empty_cache)
            .finish()
    }
}

impl Receipt {
    pub fn path(&self) -> &Path {
        &self.path
    }
    pub fn sha256(&self) -> &str {
        &self.digest
    }
    pub fn method(&self) -> Method {
        self.method
    }
    pub fn entries(&self) -> usize {
        self.entries
    }
    pub fn bytes(&self) -> u64 {
        self.bytes
    }
    pub fn empty_cache(&self) -> bool {
        self.empty_cache
    }
    fn checksum_line(&self) -> String {
        format!(
            "{}  {}\n",
            self.digest,
            self.path
                .file_name()
                .expect("generated filename")
                .to_string_lossy()
        )
    }
    /// Never reconstruct an approval from a path, IP or previously saved file.
    pub fn verify(&self, selected: &UnitId) -> Result<(), Error> {
        if selected != &self.unit {
            return Err(Error::Identity);
        }
        let sha = self.path.with_extension("tar.sha256");
        let attrs = |path: &Path| fs::symlink_metadata(path).map_err(|_| Error::Digest);
        let expected = self.checksum_line();
        let a = attrs(&self.path)?;
        let b = attrs(&sha)?;
        if !a.is_file()
            || !b.is_file()
            || a.len() != self.bytes
            || b.len() != expected.len() as u64
            || fs::read(&sha).map_err(|_| Error::Digest)? != expected.as_bytes()
            || disk_digest(&self.path)? != self.digest
        {
            return Err(Error::Digest);
        }
        Ok(())
    }
}

// Bind the checksum filename to the original unit even if both files are
// accidentally copied into another Hub's directory. Never embed a serial.
fn recovery_tag(unit: &UnitId) -> String {
    let digest = Sha256::digest(format!("settings-v1:{}", unit_id::fingerprint(unit)));
    hex(&digest[..12])
}

/// Validate a completed checkpoint for recovery. This never creates an install approval.
pub fn verify_export(path: &Path, unit: &UnitId) -> Result<(), Error> {
    checked_archive(path, unit).map(|_| ())
}

/// Return a verified archive, never installation consent. The caller must still
/// authenticate the live Hub and obtain approval for the current selection.
pub fn existing_archive(dir: &Path, unit: &UnitId) -> Result<Option<Receipt>, Error> {
    let files = match fs::read_dir(dir) {
        Ok(files) => files,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(e.into()),
    };
    let mut paths = files
        .map(|e| e.map(|f| f.path()))
        .collect::<io::Result<Vec<_>>>()?;
    paths.sort_unstable();
    Ok(paths
        .iter()
        .rev()
        .find_map(|path| checked_archive(path, unit).ok()))
}

fn checked_archive(path: &Path, unit: &UnitId) -> Result<Receipt, Error> {
    let suffix = format!("-{}.tar", recovery_tag(unit));
    if !path
        .file_name()
        .and_then(|s| s.to_str())
        .is_some_and(|name| name.ends_with(&suffix))
    {
        return Err(Error::Identity);
    }
    let dir = path.parent().ok_or(Error::Local)?;
    if !fs::symlink_metadata(dir)?.is_dir() || !fs::symlink_metadata(path)?.is_file() {
        return Err(Error::Local);
    }
    let digest = disk_digest(path)?;
    verify_checksum(path, &digest)?;
    let (bytes, entries, empty_cache) = readback::check(path, false, false)?;
    Ok(Receipt {
        unit: unit.clone(),
        path: path.to_owned(),
        method: Method::ExistingArchive,
        digest,
        entries,
        bytes,
        empty_cache,
    })
}

fn verify_checksum(path: &Path, digest: &str) -> Result<(), Error> {
    let name = path
        .file_name()
        .and_then(|n| n.to_str())
        .ok_or(Error::Local)?;
    let expected = format!("{digest}  {name}\n");
    let sum = path.with_extension("tar.sha256");
    let meta = fs::symlink_metadata(&sum)?;
    if !meta.is_file()
        || meta.len() != expected.len() as u64
        || fs::read(sum)? != expected.as_bytes()
    {
        return Err(Error::Digest);
    }
    Ok(())
}

struct HashWriter<'a>(&'a mut Sha256);

impl Write for HashWriter<'_> {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        self.0.update(bytes);
        Ok(bytes.len())
    }
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn disk_digest(path: &Path) -> Result<String, Error> {
    let f = File::open(path).map_err(|_| Error::Digest)?;
    let mut hash = Sha256::new();
    let mut writer = HashWriter(&mut hash);
    if io::copy(&mut f.take(MAX_BYTES + 1), &mut writer).map_err(|_| Error::Digest)? > MAX_BYTES {
        return Err(Error::Archive);
    }
    Ok(hex(&hash.finalize()))
}

pub(crate) fn timestamp(at: SystemTime) -> String {
    let secs = at.duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs());
    let (days, rest) = (secs / 86_400, secs % 86_400);
    // Days since 1970-01-01 to civil date (Howard Hinnant's algorithm).
    let z = days as i64 + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097);
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = doy - (153 * mp + 2) / 5 + 1;
    let month = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = yoe + era * 400 + i64::from(month <= 2);
    format!(
        "{year:04}{month:02}{day:02}_{:02}{:02}{:02}",
        rest / 3600,
        rest % 3600 / 60,
        rest % 60
    )
}

fn copy_noclobber(src: &Path, dst: &Path) -> io::Result<()> {
    let mut reader = File::open(src)?;
    let mut writer = create(dst)?;
    if let Err(err) = io::copy(&mut reader, &mut writer).and_then(|_| writer.sync_all()) {
        drop(writer);
        let _ = fs::remove_file(dst);
        return Err(err);
    }
    Ok(())
}

pub(crate) fn publish_part_with<F>(part: &mut PathBuf, final_path: &Path, link: F) -> io::Result<()>
where
    F: FnOnce(&Path, &Path) -> io::Result<()>,
{
    // Hard link guarantees no-replace publication on POSIX/NTFS.
    // On filesystems without hard links (such as exFAT), fall back to
    // create_new + copy + sync_all.
    match link(&*part, final_path) {
        Ok(()) => {}
        Err(err)
            if matches!(
                err.kind(),
                io::ErrorKind::AlreadyExists | io::ErrorKind::NotFound
            ) =>
        {
            return Err(err);
        }
        Err(_) => copy_noclobber(&*part, final_path)?,
    }
    let _ = fs::remove_file(&*part);
    part.clear();
    Ok(())
}

pub(crate) fn publish_part(part: &mut PathBuf, final_path: &Path) -> io::Result<()> {
    publish_part_with(part, final_path, |src, dst| fs::hard_link(src, dst))
}

/// The first failed step wins. Never turn a disconnected channel into an
/// unsupported command, and never log stdout or stderr.
fn status(code: Option<u32>) -> Result<bool, Error> {
    match code {
        Some(0) => Ok(true),
        None | Some(255) => Err(Error::Connection),
        _ => Ok(false),
    }
}

pub fn verify_selected(
    remote: &mut dyn Remote,
    unit: &UnitId,
    limits: &Limits,
) -> Result<(), Error> {
    let lim = step_limits(limits, WAIT);
    if unit_id::from_session(remote, &lim)?.as_ref() != Some(unit) {
        return Err(Error::Identity);
    }
    let reply = remote.exec(STOCK, b"", &lim)?;
    let kernel = reply.stdout_text();
    let stock = kernel.trim().strip_prefix("2.6.").is_some_and(|rest| {
        rest.starts_with(|c: char| c.is_ascii_digit())
            && rest
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b"._+-".contains(&b))
    });
    if !status(reply.status)? || !reply.stderr.is_empty() || !stock {
        return Err(Error::Folders);
    }
    Ok(())
}

fn cache_empty(remote: &mut dyn Remote, limits: &Limits) -> Result<Option<bool>, Error> {
    let out = remote.exec(CACHE, b"", &step_limits(limits, WAIT))?;
    Ok((status(out.status)? && out.stderr.is_empty()).then_some(out.stdout.is_empty()))
}

struct Limited<W> {
    inner: W,
    left: u64,
    overflow: bool,
}

impl<W> Limited<W> {
    fn new(inner: W, left: u64) -> Self {
        Self {
            inner,
            left,
            overflow: false,
        }
    }
}

impl<W: Write> Write for Limited<W> {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        if bytes.len() as u64 > self.left {
            self.overflow = true;
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "unexpected length",
            ));
        }
        let n = self.inner.write(bytes)?;
        self.left -= n as u64;
        Ok(n)
    }
    fn flush(&mut self) -> io::Result<()> {
        self.inner.flush()
    }
}

struct Capture<'a> {
    writer: Limited<&'a mut dyn Write>,
    hash: Sha256,
}

impl Write for Capture<'_> {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        let n = self.writer.write(bytes)?;
        self.hash.update(&bytes[..n]);
        Ok(n)
    }
    fn flush(&mut self) -> io::Result<()> {
        self.writer.flush()
    }
}

// BusyBox can skip the /dev/null device with exit 0 and a warning. Use a
// readable regular member, even on stock images without an /etc/hosts file.
// Keep the test independent of stat, find, writable storage and owner data.
fn tar_probe(tool: &str) -> String {
    format!(
        "cd / && for sample in etc/hosts etc/issue proc/version; do \
         if test -f \"$sample\" && test ! -L \"$sample\" && test -r \"$sample\"; then \
         {tool} -cf - \"$sample\"; exit $?; fi; done; exit 1"
    )
}

fn native_tar(remote: &mut dyn Remote, limits: &Limits) -> Result<Option<&'static str>, Error> {
    let lim = step_limits(limits, WAIT);
    for tool in TAR {
        let command = tar_probe(tool);
        let mut sink = Limited::new(io::sink(), 64 * 1024);
        let result = remote.exec_to(&command, &mut sink, WAIT, &lim, &mut |_| {});
        if sink.overflow {
            return Err(Error::Archive);
        }
        let (code, err) = result?;
        let size = 64 * 1024 - sink.left;
        if status(code)? && err.is_empty() && size >= 1536 && size.is_multiple_of(512) {
            return Ok(Some(tool));
        }
    }
    Ok(None)
}

/// A fresh, non-overwriting partial. Only a complete, flushed and reread file
/// gets a .tar name. Uses hard links with create_new fallback for exFAT.
/// On failure remove only names made by this invocation, never older snapshots.
struct Partial {
    part: PathBuf,
    final_path: PathBuf,
    made_checksum: bool,
    made_archive: bool,
    committed: bool,
}

pub(crate) fn create(path: &Path) -> io::Result<File> {
    let mut opts = OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    opts.open(path)
}

impl Partial {
    fn begin(dir: &Path, unit: &UnitId) -> Result<(Self, File), Error> {
        let mut opts = fs::DirBuilder::new();
        #[cfg(unix)]
        {
            use std::os::unix::fs::DirBuilderExt;
            opts.mode(0o700);
        }
        opts.recursive(true).create(dir)?;
        if !fs::symlink_metadata(dir)?.is_dir() {
            return Err(Error::Local);
        }
        let stamp = timestamp(SystemTime::now());
        let tag = recovery_tag(unit);
        for number in 0..1000 {
            let suffix = if number == 0 {
                String::new()
            } else {
                format!("_{number:03}")
            };
            let final_path = dir.join(format!("stock_hub_backup_{stamp}{suffix}-{tag}.tar"));
            if final_path.try_exists()? || final_path.with_extension("tar.sha256").try_exists()? {
                continue;
            }
            let part = final_path.with_extension("tar.partial");
            match create(&part) {
                Ok(file) => {
                    return Ok((
                        Self {
                            part,
                            final_path,
                            made_checksum: false,
                            made_archive: false,
                            committed: false,
                        },
                        file,
                    ))
                }
                Err(e) if e.kind() == io::ErrorKind::AlreadyExists => continue,
                Err(e) => return Err(e.into()),
            }
        }
        Err(Error::Local)
    }

    fn publish(mut self, receipt: Receipt) -> Result<Receipt, Error> {
        let mut sum = create(&self.final_path.with_extension("tar.sha256"))?;
        self.made_checksum = true;
        sum.write_all(receipt.checksum_line().as_bytes())?;
        sum.sync_all()?;
        drop(sum);
        publish_part(&mut self.part, &self.final_path)?;
        self.made_archive = true;
        receipt.verify(&receipt.unit)?;
        if !self.part.as_os_str().is_empty() {
            fs::remove_file(&self.part)?;
        }
        self.committed = true;
        Ok(receipt)
    }
}

impl Drop for Partial {
    fn drop(&mut self) {
        if !self.committed {
            if self.made_archive {
                let _ = fs::remove_file(&self.final_path);
            }
            if self.made_checksum {
                let _ = fs::remove_file(self.final_path.with_extension("tar.sha256"));
            }
            if !self.part.as_os_str().is_empty() {
                let _ = fs::remove_file(&self.part);
            }
        }
    }
}

/// Adopt a settings pair staged privately without overwriting any existing backup
/// or converting it to consent for installation.
///
/// Recovers cleanly if a prior run stopped after writing only `.tar.sha256` with
/// matching checksum bytes.
pub fn import_export(path: &Path, unit: &UnitId, root: &Path) -> Result<PathBuf, Error> {
    verify_export(path, unit)?;
    let directory = unit_id::backup_dir(unit, root);
    let mut opts = fs::DirBuilder::new();
    #[cfg(unix)]
    {
        use std::os::unix::fs::DirBuilderExt;
        opts.mode(0o700);
    }
    opts.recursive(true).create(&directory)?;
    if !fs::symlink_metadata(&directory)?.is_dir() {
        return Err(Error::Local);
    }
    let name = path.file_name().ok_or(Error::Local)?;
    let dest = directory.join(name);
    let sum = dest.with_extension("tar.sha256");
    let source_digest = disk_digest(path)?;
    let expected_line = format!("{source_digest}  {}\n", name.to_string_lossy());

    let dest_exists = dest.try_exists()?;
    let sum_exists = sum.try_exists()?;
    if dest_exists {
        verify_export(&dest, unit)?;
        if source_digest == disk_digest(&dest)? {
            return Ok(dest);
        }
        return Err(Error::Digest);
    }
    if sum_exists {
        let meta = fs::symlink_metadata(&sum)?;
        if !meta.is_file()
            || meta.len() != expected_line.len() as u64
            || fs::read(&sum)? != expected_line.as_bytes()
        {
            return Err(Error::Digest);
        }
    }

    let stage = |source: &Path, limit: u64| -> Result<PathBuf, Error> {
        let mut tmp = tempfile::NamedTempFile::new_in(&directory)?;
        if io::copy(&mut File::open(source)?.take(limit + 1), &mut tmp)? > limit {
            return Err(Error::Archive);
        }
        tmp.as_file().sync_all()?;
        let (_, tmp_path) = tmp.keep().map_err(|_| Error::Local)?;
        Ok(tmp_path)
    };

    let mut archive_tmp = stage(path, MAX_BYTES)?;
    let mut sum_created = false;
    if !sum_exists {
        let mut sum_tmp = stage(&path.with_extension("tar.sha256"), 1024)?;
        let res = publish_part(&mut sum_tmp, &sum);
        if !sum_tmp.as_os_str().is_empty() {
            let _ = fs::remove_file(&sum_tmp);
        }
        res?;
        sum_created = true;
    }
    let publish_res = publish_part(&mut archive_tmp, &dest);
    if !archive_tmp.as_os_str().is_empty() {
        let _ = fs::remove_file(&archive_tmp);
    }
    if let Err(err) = publish_res {
        if sum_created {
            let _ = fs::remove_file(&sum);
        }
        return Err(err.into());
    }
    if let Err(err) = verify_export(&dest, unit) {
        let _ = fs::remove_file(&dest);
        if sum_created {
            let _ = fs::remove_file(&sum);
        }
        return Err(err);
    }
    Ok(dest)
}

/// Export `/cache` and `/data` from an identity-checked stock Hub without uploading any tool.
pub fn export(
    remote: &mut dyn Remote,
    unit: &UnitId,
    dir: &Path,
    limits: &Limits,
    notify: &mut dyn FnMut(Progress),
) -> Result<Receipt, Error> {
    notify(Progress::Checking);
    verify_selected(remote, unit, limits)?;
    let before = cache_empty(remote, limits)?;
    notify(Progress::CheckingTools);
    let Some(tar) = native_tar(remote, limits)? else {
        return Err(Error::Tools);
    };
    capture_settings(remote, unit, dir, limits, notify, before, tar)
}

fn capture_settings(
    remote: &mut dyn Remote,
    unit: &UnitId,
    dir: &Path,
    limits: &Limits,
    notify: &mut dyn FnMut(Progress),
    before: Option<bool>,
    tool: &str,
) -> Result<Receipt, Error> {
    let (partial, mut file) = Partial::begin(dir, unit)?;
    let mut writer = Capture {
        writer: Limited::new(&mut file, MAX_BYTES),
        hash: Sha256::new(),
    };
    let method = if TAR.contains(&tool) && tool.ends_with("busybox tar") {
        Method::BusyBoxArchive
    } else if TAR.contains(&tool) {
        Method::HubArchive
    } else {
        Method::TemporaryBusyBox
    };
    notify(Progress::Copying(method, 0));
    let result = remote.exec_to(
        &format!("cd / && {tool} -cf - cache data"),
        &mut writer,
        STREAM_IDLE,
        limits,
        &mut |n| notify(Progress::Copying(method, n)),
    );
    if writer.writer.overflow {
        return Err(Error::Archive);
    }
    let (code, err) = result?;
    if !status(code)? || !err.is_empty() {
        return Err(Error::ArchiveRead);
    }
    let digest = hex(&writer.hash.finalize());
    file.sync_all()?;
    drop(file);
    let after = cache_empty(remote, limits)?;
    verify_selected(remote, unit, limits)?;
    if before != after {
        return Err(Error::Changed);
    }
    notify(Progress::Verifying);
    let (bytes, entries, empty_cache) =
        readback::check(&partial.part, before == Some(true), before != Some(true))?;
    notify(Progress::Checksum);
    if disk_digest(&partial.part)? != digest {
        return Err(Error::Digest);
    }
    let path = partial.final_path.clone();
    partial.publish(Receipt {
        unit: unit.clone(),
        path,
        method,
        digest,
        entries,
        bytes,
        empty_cache,
    })
}
