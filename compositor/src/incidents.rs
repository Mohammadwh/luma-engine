//! Minimal local incident history. No stderr, command lines, window names or
//! panic payloads cross this boundary. The settings UI reads this exact format.
use smithay::reexports::rustix::fs::OFlags;
use std::{
    env,
    fs::{self, File, OpenOptions},
    io::{self, Read, Write},
    os::unix::{
        fs::{DirBuilderExt, OpenOptionsExt},
        process::ExitStatusExt,
    },
    path::{Path, PathBuf},
    process::ExitStatus,
    time::{SystemTime, UNIX_EPOCH},
};

#[derive(Clone, Copy)]
pub(crate) enum Incident {
    Exit(ExitStatus),
    Spawn,
    Panic,
}

fn row(service: &str, event: Incident, restarts: u32) -> String {
    let (kind, code) = match event {
        Incident::Exit(status) => match status.signal() {
            Some(signal) => ("signal", signal),
            None => ("exit", status.code().unwrap_or_default()),
        },
        Incident::Spawn => ("spawn", 0),
        Incident::Panic => ("panic", 0),
    };
    let seconds = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs();
    format!("{seconds} {service} {kind} {code} {restarts}\n")
}

fn state_dir() -> Option<PathBuf> {
    let base = env::var_os("XDG_STATE_HOME")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .or_else(|| {
            env::var_os("HOME")
                .map(PathBuf::from)
                .filter(|p| p.is_absolute())
                .map(|p| p.join(".local/state"))
        })?;
    Some(base.join("luma"))
}

fn append(folder: &Path, record: &str) -> io::Result<()> {
    fs::DirBuilder::new()
        .recursive(true)
        .mode(0o700)
        .create(folder)?;
    if !folder.symlink_metadata()?.is_dir() {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    let guard = File::open(folder)?;
    guard.lock()?;
    let path = folder.join("crashes.log");
    let mut previous = String::new();
    if let Ok(f) = OpenOptions::new()
        .read(true)
        .custom_flags((OFlags::NOFOLLOW | OFlags::NONBLOCK).bits() as i32)
        .open(&path)
    {
        let meta = f.metadata()?;
        if meta.is_file() && meta.len() <= 8192 {
            if f.take(8192).read_to_string(&mut previous).is_err() {
                previous.clear();
            }
        }
    }
    let lines: Vec<_> = previous
        .lines()
        .rev()
        .filter(|s| s.len() <= 80 && s.is_ascii())
        .take(63)
        .collect();
    let temp = folder.join(format!(
        ".incident-{}-{}",
        std::process::id(),
        SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap_or_default()
            .as_nanos()
    ));
    let mut out = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(&temp)?;
    let result = (|| -> io::Result<()> {
        for line in lines.iter().rev() {
            writeln!(out, "{line}")?;
        }
        out.write_all(record.as_bytes())?;
        fs::rename(&temp, path)
    })();
    if result.is_err() {
        let _ = fs::remove_file(temp);
    }
    result
}

pub(crate) fn report(service: &'static str, event: Incident, restarts: u32) {
    // Never delay the display loop for filesystem I/O, even on a network home.
    if let Some(folder) = state_dir() {
        let record = row(service, event, restarts);
        let _ = std::thread::Builder::new()
            .name("incident".into())
            .spawn(move || {
                let _ = append(&folder, &record);
            });
    }
}

pub fn install_panic_hook() {
    let previous = std::panic::take_hook();
    std::panic::set_hook(Box::new(move |info| {
        if let Some(folder) = state_dir() {
            let _ = append(&folder, &row("compositor", Incident::Panic, 0));
        }
        previous(info);
    }));
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::fs::{symlink, PermissionsExt};
    #[test]
    fn bounded_private_atomic_history() {
        let folder = env::temp_dir().join(format!(
            "luma-incident-{}-{}",
            std::process::id(),
            SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir(&folder).unwrap();
        let path = folder.join("crashes.log");
        let other = folder.join("other");
        fs::write(&other, "private").unwrap();
        symlink(&other, &path).unwrap();
        for i in 0..70 {
            append(&folder, &row("shell", Incident::Spawn, i)).unwrap();
        }
        let history = fs::read_to_string(&path).unwrap();
        assert_eq!(fs::read_to_string(other).unwrap(), "private");
        assert_eq!(history.lines().count(), 64);
        assert!(history
            .lines()
            .next()
            .unwrap()
            .ends_with(" shell spawn 0 6"));
        assert!(history.ends_with(" shell spawn 0 69\n"));
        assert_eq!(path.metadata().unwrap().permissions().mode() & 0o777, 0o600);
        assert!(row("auth", Incident::Exit(ExitStatus::from_raw(11)), 3)
            .ends_with(" auth signal 11 3\n"));
        assert!(
            row("shell", Incident::Exit(ExitStatus::from_raw(7 << 8)), 2)
                .ends_with(" shell exit 7 2\n")
        );
        fs::remove_dir_all(folder).unwrap();
    }
}
