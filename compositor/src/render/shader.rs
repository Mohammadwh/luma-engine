//! Only a packaged glass shader can be replaced. The session's slow tick
//! handles disk I/O. GL compilation belongs to the output's render context.
use smithay::reexports::rustix::fs::OFlags;
use std::{
    borrow::Cow,
    fs::{self, OpenOptions},
    io::Read,
    os::unix::fs::{MetadataExt, OpenOptionsExt},
    path::Path,
    sync::RwLock,
};

pub(super) const BUILTIN: &str = include_str!("glass.frag");
const LIMIT: u64 = 64 * 1024;

#[derive(Clone)]
pub(super) struct Revision {
    pub number: u64,
    pub source: Cow<'static, str>,
}

impl Revision {
    const fn initial() -> Self {
        Self { number: 0, source: Cow::Borrowed(BUILTIN) }
    }

    fn queue(&mut self, source: String) -> bool {
        if self.source == source || source.is_empty() || source.len() > LIMIT as usize
            || source.contains('\0') || !source.contains("//_DEFINES_")
            || !source.contains("void main(")
        {
            return false;
        }
        self.source = Cow::Owned(source);
        self.number = self.number.wrapping_add(1);
        true
    }
}

static QUEUED: RwLock<Revision> = RwLock::new(Revision::initial());

pub(super) fn changed(previous: Option<u64>) -> Option<Revision> {
    let candidate = QUEUED.read().ok()?;
    (previous != Some(candidate.number)).then(|| candidate.clone())
}

fn packaged(path: &Path) -> Option<String> {
    if !path.is_absolute() { return None; }
    for parent in path.ancestors().skip(1) {
        let m = fs::symlink_metadata(parent).ok()?;
        if !m.is_dir() || m.uid() != 0 || m.mode() & 0o022 != 0 { return None; }
    }
    let file = OpenOptions::new()
        .read(true)
        .custom_flags((OFlags::NOFOLLOW | OFlags::NONBLOCK).bits() as i32)
        .open(path).ok()?;
    let m = file.metadata().ok()?;
    if !m.is_file() || m.uid() != 0 || m.mode() & 0o022 != 0 || m.len() > LIMIT {
        return None;
    }
    let mut source = String::new();
    file.take(LIMIT + 1).read_to_string(&mut source).ok()?;
    (source.len() as u64 == m.len()).then_some(source)
}

pub(crate) fn refresh_shader() -> bool {
    let Some(path) = crate::session::desktop_root()
        .map(|dir| dir.join("share/luma/desktop/glass.frag")) else { return false; };
    let Some(source) = packaged(&path) else { return false; };
    QUEUED.write().is_ok_and(|mut revision| revision.queue(source))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_a_changed_shader_is_queued() {
        let mut current = Revision::initial();
        assert!(!current.queue(BUILTIN.to_owned()));
        assert!(!current.queue(format!("{BUILTIN}\0")));
        assert!(!current.queue("void main() {}".to_owned()));
        assert!(!current.queue(format!("{BUILTIN}{}", " ".repeat(LIMIT as usize))));
        assert_eq!(current.number, 0);
        let candidate = format!("{BUILTIN}\n// new revision");
        assert!(current.queue(candidate.clone()));
        assert!(!current.queue(candidate));
        assert_eq!(current.number, 1);
        assert!(current.queue(BUILTIN.to_owned()));
        assert_eq!(current.number, 2);
    }

    #[test]
    fn untrusted_sources_are_ignored() {
        assert!(packaged(Path::new("glass.frag")).is_none());
        assert!(packaged(Path::new("/tmp/glass.frag")).is_none());
        assert!(packaged(Path::new("/dev/null")).is_none());
        assert!(packaged(Path::new("/proc/self/exe")).is_none());
    }
}
