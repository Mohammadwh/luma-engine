// The lock protocol is only advertised on the private connection passed to
// the session locker. Never return to the desktop when the locker disconnects.
use crate::{focus::KeyboardFocusTarget, state::Backend, AnvilState, ClientState};
use smithay::{
    delegate_session_lock,
    output::Output,
    reexports::wayland_server::{protocol::wl_output::WlOutput, DisplayHandle},
    utils::SERIAL_COUNTER,
    wayland::session_lock::{
        LockSurface, SessionLockHandler, SessionLockManagerState, SessionLocker,
    },
};
use std::{
    cell::RefCell,
    os::{fd::OwnedFd, unix::net::UnixStream},
    process::{Child, Command},
    sync::Arc,
};

#[derive(Default)]
struct Screen {
    surfaces: Vec<(Output, LockSurface)>,
    waiting: Vec<Output>,
    queued: Vec<Output>,
    confirmation: Option<SessionLocker>,
}
thread_local! { static SCREEN: RefCell<Option<Screen>> = const {RefCell::new(None)}; }
pub fn active() -> bool {
    SCREEN.with_borrow(Option::is_some)
}
// A lock request does not become secure until all required surfaces were
// presented and the protocol's locked acknowledgement was delivered.
pub fn secure() -> bool {
    SCREEN.with_borrow(|s| s.as_ref().is_some_and(|screen| screen.confirmation.is_none()))
}
pub fn surface(output: &Output) -> Option<LockSurface> {
    SCREEN.with_borrow(|s| {
        s.as_ref()?
            .surfaces
            .iter()
            .find(|(o, l)| o == output && l.alive())
            .map(|(_, l)| l.clone())
    })
}
pub fn queued(output: &Output) {
    SCREEN.with_borrow_mut(|s| {
        if let Some(s) = s {
            if s.waiting.contains(output) && !s.queued.contains(output) {
                s.queued.push(output.clone());
            }
        }
    });
}
pub fn presented(output: &Output) {
    SCREEN.with_borrow_mut(|s| {
        if let Some(s) = s {
            if s.queued.contains(output) {
                s.waiting.retain(|o| o != output);
                if s.waiting.is_empty() {
                    if let Some(lock) = s.confirmation.take() {
                        lock.lock();
                        tracing::info!("Session locked");
                    }
                }
            }
        }
    });
}
pub fn manager<B: Backend + 'static>(dh: &DisplayHandle) -> SessionLockManagerState {
    SessionLockManagerState::new::<AnvilState<B>, _>(dh, |c| {
        c.get_data::<ClientState>().is_some_and(|d| d.locker)
    })
}
#[derive(Debug)]
pub(crate) struct Locker {
    child: Child,
    starting: Option<std::time::Instant>,
    themed: bool,
}

fn login_appearance() -> Option<(String, String)> {
    use std::{fs, os::unix::fs::MetadataExt};
    let uid = fs::metadata("/proc/self").ok()?.uid();
    let owner = fs::read_to_string("/usr/share/sddm/themes/luma-eclipse/theme.conf.user").ok()?;
    if owner != format!("# Managed by Luma login\n[General]\nSyncUid={uid}\n")
        || !std::path::Path::new("/etc/sddm.conf.d/zz-luma.conf").is_file()
    {
        return None;
    }
    let dir = format!("/var/lib/luma-login/{uid}");
    let path = format!("{dir}/appearance.ini");
    let meta = fs::symlink_metadata(&path).ok()?;
    if !meta.is_file() || meta.uid() != uid || meta.len() > 8192 {
        return None;
    }
    let ini = fs::read_to_string(path).ok()?;
    let profile = ini.strip_prefix("[General]\nAppearance=")?.trim_end();
    if !profile
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || b"-._~%".contains(&b))
    {
        return None;
    }
    let poster = format!("{dir}/background.jpg");
    let poster = match fs::symlink_metadata(&poster) {
        Ok(meta)
            if meta.is_file()
                && meta.uid() == uid
                && (1..=12 * 1024 * 1024).contains(&meta.len()) =>
        {
            format!("file://{poster}")
        }
        _ => String::new(),
    };
    Some((profile.into(), poster))
}

impl<B: Backend> AnvilState<B> {
    pub(crate) fn lock_starting(&self) -> bool {
        self.locker.as_ref().is_some_and(|p| p.starting.is_some())
    }
    pub fn start_locker(&mut self) {
        if self.locker.is_some() {
            return;
        }
        if let Err(e) = self.spawn_lock(true) {
            tracing::warn!("Theme unavailable: {e}");
            if let Err(e) = self.spawn_lock(false) {
                tracing::error!("Locker unavailable: {e}");
            }
        }
    }

    fn spawn_lock(&mut self, themed: bool) -> std::io::Result<()> {
        let (server, client) = UnixStream::pair()?;
        let mut cmd = if themed {
            let ui = std::env::current_exe()?
                .with_file_name("..")
                .join("share/luma/lock/shell.qml")
                .canonicalize()?;
            let mut cmd = Command::new("/usr/bin/quickshell");
            cmd.arg("-p")
                .arg(ui)
                .env("QT_QPA_PLATFORM", "wayland")
                .env_remove("WAYLAND_DEBUG")
                .env_remove("QT_LOGGING_RULES")
                .env_remove("QML_IMPORT_PATH")
                .env_remove("QML2_IMPORT_PATH")
                .env_remove("QT_WAYLAND_SHELL_INTEGRATION")
                .env_remove("QT_IM_MODULE")
                .env_remove("LUMA_LOCK_PROFILE")
                .env_remove("LUMA_LOCK_POSTER");
            // Use only the current account's synchronized Luma appearance.
            // The child receives data, never a theme path or executable QML.
            if let Some((profile, poster)) = login_appearance() {
                cmd.env("LUMA_LOCK_PROFILE", profile)
                    .env("LUMA_LOCK_POSTER", poster);
            }
            cmd
        } else {
            let mut cmd = Command::new("/usr/bin/swaylock");
            cmd.args([
                "-C",
                "/dev/null",
                "-c",
                "101425",
                "-k",
                "-e",
                "--indicator-idle-visible",
            ]);
            cmd
        };
        self.display_handle.clone().insert_client(
            server,
            Arc::new(ClientState {
                locker: true,
                ..Default::default()
            }),
        )?;
        let child = cmd
            .stdin(OwnedFd::from(client))
            .env("WAYLAND_SOCKET", "0")
            .spawn()?;
        self.locker = Some(Locker {
            child,
            themed,
            starting: Some(std::time::Instant::now()),
        });
        Ok(())
    }

    pub fn lock_tick(&mut self) {
        if let Some(proc) = self.locker.as_mut() {
            if proc.themed && proc.starting.is_some_and(|t| t.elapsed().as_secs() >= 6) {
                let _ = proc.child.kill();
            }
            if let Ok(Some(_)) = proc.child.try_wait() {
                let retry = active() || proc.starting.is_some();
                let themed = proc.themed;
                self.locker = None;
                if retry && (themed || active()) {
                    tracing::warn!("Lock client disconnected, starting fallback");
                    if let Err(e) = self.spawn_lock(false) {
                        tracing::error!("Locker unavailable: {e}");
                    }
                }
            }
        }
        if !active() {
            return;
        }
        SCREEN.with_borrow_mut(|s| {
            if let Some(s) = s {
                s.waiting.retain(|o| self.space.outputs().any(|a| a == o));
                for (o, l) in &s.surfaces {
                    if !l.alive() {
                        continue;
                    }
                    if let Some(rect) = self.space.output_geometry(o) {
                        let size = Some((rect.size.w as u32, rect.size.h as u32).into());
                        if l.with_pending_state(|st| {
                            let change = st.size != size;
                            st.size = size;
                            change
                        }) {
                            l.send_configure();
                        }
                    }
                }
            }
        });
    }
    pub fn lock_focus(&mut self) {
        let target = self
            .space
            .outputs()
            .find_map(surface)
            .map(|l| KeyboardFocusTarget::Lock(l.wl_surface().clone()));
        let kb = self.seat.get_keyboard().unwrap();
        if kb.is_grabbed() {
            kb.unset_grab(self);
        }
        if kb.current_focus() != target {
            kb.set_focus(self, target, SERIAL_COUNTER.next_serial());
        }
    }
}
impl<B: Backend> SessionLockHandler for AnvilState<B> {
    fn lock_state(&mut self) -> &mut SessionLockManagerState {
        &mut self.lock_manager
    }
    fn lock(&mut self, confirmation: SessionLocker) {
        self.finish_switcher(false);
        self.clear_snap_preview();
        self.capture.stop_recording();
        self.taps = Default::default();
        self.suppressed_keys.clear();
        SCREEN.set(Some(Screen {
            confirmation: Some(confirmation),
            waiting: self.space.outputs().cloned().collect(),
            ..Default::default()
        }));
        self.lock_focus();
    }
    fn new_surface(&mut self, l: LockSurface, id: WlOutput) {
        let Some(o) = Output::from_resource(&id) else {
            return;
        };
        let Some(rect) = self.space.output_geometry(&o) else {
            return;
        };
        l.with_pending_state(|st| st.size = Some((rect.size.w as u32, rect.size.h as u32).into()));
        SCREEN.with_borrow_mut(|s| {
            if let Some(s) = s {
                s.surfaces.push((o, l))
            }
        });
        if let Some(proc) = self.locker.as_mut() {
            proc.starting = None;
        }
        self.lock_focus();
    }
    fn unlock(&mut self) {
        if let Some(kb) = self.seat.get_keyboard() {
            // Avoid forwarding any key still held at authentication to the previous app.
            let time = self.clock.now().as_millis() as u32;
            for code in kb.pressed_keys() {
                kb.input(
                    self,
                    code,
                    smithay::backend::input::KeyState::Released,
                    SERIAL_COUNTER.next_serial(),
                    time,
                    |_, _, _| smithay::input::keyboard::FilterResult::<()>::Forward,
                );
            }
        }
        SCREEN.set(None);
        self.focus_top();
        tracing::info!("Session unlocked");
    }
}
delegate_session_lock!(@<B:Backend+'static> AnvilState<B>);
