//! An explicit restart keeps the display manager's session leader and login.
//! Wayland objects cannot survive exec. Never restart on update detection.
use std::{
    fs::{self, File, OpenOptions},
    io,
    os::{
        fd::AsRawFd,
        unix::{
            fs::{MetadataExt, OpenOptionsExt},
            process::CommandExt,
        },
    },
    path::{Path, PathBuf},
    process::{Command, Stdio},
    sync::OnceLock,
    time::{Duration, Instant},
};

use smithay::reexports::rustix::fs::OFlags;
use tracing::error;

struct Plan {
    image: File,
    backend: &'static str,
}

static RESTART: OnceLock<Plan> = OnceLock::new();

// The old binary returns success on an unknown option. Require a distinctive
// result from a matching backend compiled into the newly installed image.
pub const PROBE_OK: i32 = 76;

fn image_path(file: &File) -> PathBuf {
    format!("/proc/self/fd/{}", file.as_raw_fd()).into()
}

fn executable(path: &Path, native: bool) -> io::Result<File> {
    let image = OpenOptions::new()
        .read(true)
        .custom_flags((OFlags::NOFOLLOW | OFlags::NONBLOCK).bits() as i32)
        .open(path)?;
    let m = image.metadata()?;
    if !m.is_file()
        || m.mode() & 0o111 == 0
        || m.mode() & 0o6000 != 0
        || (native && (m.uid() != 0 || m.mode() & 0o022 != 0))
    {
        return Err(io::ErrorKind::PermissionDenied.into());
    }
    Ok(image)
}

fn prepare(native: bool) -> io::Result<Plan> {
    let root = super::desktop_root().ok_or(io::ErrorKind::NotFound)?;
    if native {
        if root.parent() != Some(Path::new("/usr/local/lib")) {
            return Err(io::ErrorKind::PermissionDenied.into());
        }
        for directory in root.join("bin").ancestors() {
            let m = fs::symlink_metadata(directory)?;
            if !m.is_dir() || m.uid() != 0 || m.mode() & 0o022 != 0 {
                return Err(io::ErrorKind::PermissionDenied.into());
            }
        }
    }
    let bin = root.join("bin");
    executable(&bin.join("luma-desktop"), native)?;
    for part in ["Background.qml", "PowerPanel.qml", "Launcher.qml"] {
        if !root.join("share/luma/desktop").join(part).is_file() {
            return Err(io::ErrorKind::NotFound.into());
        }
    }
    let image = executable(&bin.join("luma-compositor"), native)?;
    let (backend, probe) = if native {
        ("--tty-udev", "--probe-reload-udev")
    } else {
        ("--winit", "--probe-reload-winit")
    };
    // Test the loader and backend capability before shutting anything down.
    // Keep the exact same inode open until exec, even across a package swap.
    let mut child = Command::new(image_path(&image))
        .arg(probe)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()?;
    let start = Instant::now();
    loop {
        if let Some(status) = child.try_wait()? {
            if status.code() == Some(PROBE_OK) {
                return Ok(Plan { image, backend });
            }
            return Err(io::Error::other("incompatible compositor"));
        }
        if start.elapsed() >= Duration::from_millis(750) {
            let _ = child.kill();
            let _ = child.wait();
            return Err(io::ErrorKind::TimedOut.into());
        }
        std::thread::sleep(Duration::from_millis(3));
    }
}

// Do not honour a delayed confirmation after a timeout or across a lock.
// Both the shell and Smithay use Linux CLOCK_MONOTONIC milliseconds.
pub(super) fn fresh(packet: &[u8], now: u64, last_lock: Option<u64>) -> bool {
    let Ok(bytes) = packet.try_into() else {
        return false;
    };
    let sent = u64::from_be_bytes(bytes);
    last_lock.is_none_or(|lock| sent > lock) && now.checked_sub(sent).is_some_and(|age| age < 3000)
}

pub(super) fn schedule(native: bool) -> bool {
    match prepare(native) {
        Ok(plan) => RESTART.set(plan).is_ok(),
        Err(err) => {
            tracing::warn!(%err, "Compositor restart preflight failed");
            false
        }
    }
}

/// Called once, only after the backend has released its seat and event loop.
pub fn finish() {
    let Some(plan) = RESTART.get() else { return };
    let err = Command::new(image_path(&plan.image))
        .arg0("luma-compositor")
        .arg(plan.backend)
        .exec();
    error!(%err, "Could not execute installed compositor, retrying existing image");
    let err = Command::new("/proc/self/exe")
        .arg0("luma-compositor")
        .arg(plan.backend)
        .exec();
    error!(%err, "Could not re-execute previous compositor");
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn confirmation_expires_and_does_not_cross_a_lock() {
        let t = 5000_u64.to_be_bytes();
        assert!(fresh(&t, 5100, None));
        assert!(fresh(&t, 5100, Some(4300)));
        assert!(!fresh(&t, 8000, None));
        assert!(!fresh(&t, 4900, None));
        assert!(!fresh(&t, 5100, Some(5010)));
        assert!(!fresh(&[], 5100, None));
    }

    #[test]
    fn rejects_symlinks_and_directories() {
        assert!(executable(Path::new("/proc/self/exe"), false).is_err());
        assert!(executable(Path::new("/usr"), false).is_err());
    }
}
