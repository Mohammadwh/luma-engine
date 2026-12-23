//! Keep the original installation path across directory swaps. Never parse an
//! Exec line or accept an executable path from a client.
use std::{
    env, fs, io,
    os::unix::fs::MetadataExt,
    path::{Path, PathBuf},
    sync::OnceLock,
};

static ORIGINAL: OnceLock<PathBuf> = OnceLock::new();
const SESSIONS: &str = "/usr/share/wayland-sessions";
const VERSIONS: &str = "/usr/local/lib";

fn version(s: &str) -> bool {
    let Some(v) = s.strip_prefix("luma-") else {
        return false;
    };
    v.split('.').count() == 3
        && v.split('.')
            .all(|c| !c.is_empty() && c.len() <= 5 && c.bytes().all(|n| n.is_ascii_digit()))
}

fn stock(p: &Path) -> bool {
    fs::symlink_metadata(p).is_ok_and(|m| m.uid() == 0 && m.mode() & 0o022 == 0 && !m.is_symlink())
}

fn compatible(name: &str) -> Option<PathBuf> {
    if !version(name) {
        return None;
    }
    let prefix = Path::new(VERSIONS).join(name);
    let entry = Path::new(SESSIONS).join(format!("{name}.desktop"));
    let binary = prefix.join("bin/luma-desktop");
    let api = prefix.join("SHELL_API");
    if ![&prefix, &prefix.join("bin"), &binary, &api, &entry]
        .into_iter()
        .all(|p| stock(p))
        || fs::read(&api).ok()? != b"1\n"
        || !binary.is_file()
        || fs::metadata(&binary).ok()?.mode() & 0o111 == 0
        || fs::read(entry).ok()? != fs::read(prefix.join("share/luma/luma.desktop")).ok()?
    {
        return None;
    }
    Some(binary)
}

pub fn initial() -> io::Result<PathBuf> {
    let path = env::current_exe()?.with_file_name("luma-desktop");
    Ok(ORIGINAL.get_or_init(|| path).clone())
}

pub fn selected() -> Option<PathBuf> {
    let original = ORIGINAL.get()?;
    let root = original.parent()?.parent()?;
    let name = root.file_name()?.to_str()?;
    // Nested development sessions must never jump to a system installation.
    if root.parent() != Some(Path::new(VERSIONS)) || !version(name) {
        return Some(original.clone());
    }
    if Path::new(SESSIONS).join(format!("{name}.desktop")).exists() {
        return compatible(name);
    }
    // A version change or rollback retires the old login entry. Follow only
    // an unambiguous managed session speaking our shell protocol.
    let mut candidates = fs::read_dir(SESSIONS).ok()?.flatten().filter_map(|e| {
        let n = e.file_name();
        compatible(n.to_str()?.strip_suffix(".desktop")?)
    });
    let next = candidates.next()?;
    candidates.next().is_none().then_some(next)
}

pub fn program() -> io::Result<PathBuf> {
    if let Some(path) = selected() {
        return Ok(path);
    }
    // Incompatible release: retain the running compositor's matched client.
    Ok(env::current_exe()?.with_file_name("luma-desktop"))
}

pub fn replacement(pid: u32) -> Option<(u64, u64)> {
    let new = fs::metadata(selected()?).ok()?;
    let live = fs::metadata(format!("/proc/{pid}/exe")).ok()?;
    let identity = (new.dev(), new.ino());
    (identity != (live.dev(), live.ino())).then_some(identity)
}

#[cfg(test)]
mod tests {
    #[test]
    fn only_release_names() {
        for name in ["luma-1.0.0", "luma-0.14.2"] {
            assert!(super::version(name));
        }
        for name in [
            "luma-1..1",
            "luma-0.14.1/..",
            "luma-1.2",
            "luma-0.14.1-r2",
            "luma-x.y.z",
        ] {
            assert!(!super::version(name));
        }
    }
}
