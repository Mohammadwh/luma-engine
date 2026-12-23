//! Per-session control channel between the compositor and its desktop.
//! Only the shell receives application IDs and window titles. Commands are fixed.
use crate::incidents::{report, Incident};
use crate::{screenshot::cast::{Broker, Connection}, state::Backend, AnvilState};

#[path = "shell_program.rs"]
mod shell_program;
#[path = "reload.rs"]
pub mod reload;

pub(crate) fn desktop_root() -> Option<PathBuf> {
    let exe = shell_program::selected()?;
    Some(exe.parent()?.parent()?.to_path_buf())
}
#[path = "history_paste.rs"]
mod history_paste;
#[path = "smart_language.rs"]
mod smart_language;
#[path = "tasks.rs"]
pub(crate) mod tasks;
#[path = "thumbnails.rs"]
pub(crate) mod thumbnails;
use std::{
    env, fs, io,
    os::unix::net::UnixDatagram,
    path::PathBuf,
    process::{Child, Command},
    sync::atomic::Ordering,
    time::{Duration, Instant},
};
use tracing::{error, info, warn};

#[cfg(feature="xwayland")]
#[path="game_cursor.rs"]
mod game_cursor;
pub struct Session {
    #[cfg(feature="xwayland")]
    game_cursor: game_cursor::Recovery,
    path: PathBuf,
    ctl: UnixDatagram,
    child: Option<Child>,
    native: bool,
    recovery: Recovery,
    broker: Option<Broker>,
    cast_recovery: Option<Recovery>,
    connecting: Option<std::sync::mpsc::Receiver<io::Result<Connection>>>,
    policy_agent: Option<PolicyAgent>,
    check: Instant,
    preview: bool,
    activation_theme: bool,
    lock_notified: bool,
    last_lock_ms: Option<u64>,
    shell: PathBuf,
    check_update: Instant,
    pending_update: Option<(u64,u64)>,
    last_tasks: Vec<u8>,
    last_bar: Vec<u8>,
    last_fullscreen: Vec<u8>,
    capture_status: [u8; 6],
    capture_notice: Option<Vec<u8>>,
    paste: history_paste::Paste,
    language: smart_language::SmartLanguage,
}

fn prepend(cmd: &mut Command, key: &str, directory: &std::path::Path, fallback: &str) {
    let tail = env::var_os(key)
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| fallback.into());
    let values = std::iter::once(directory.to_path_buf()).chain(env::split_paths(&tail));
    if let Ok(value) = env::join_paths(values) {
        cmd.env(key, value);
    }
}

fn displays(cmd: &mut Command, socket: &str, display: Option<u32>) {
    cmd.env("WAYLAND_DISPLAY", socket)
        .env("XDG_SESSION_TYPE", "wayland")
        .env("XDG_CURRENT_DESKTOP", "Luma")
        .env("XDG_SESSION_DESKTOP", "luma")
        .env_remove("LUMA_SOFTWARE_SESSION")
        .env_remove("WAYLAND_SOCKET");
    if let Some(number) = display {
        cmd.env("DISPLAY", format!(":{number}"));
    } else {
        cmd.env_remove("DISPLAY");
    }
}

fn use_gtk_theme(share: &std::path::Path) -> bool {
    env::var("LUMA_GTK_THEME").as_deref() != Ok("0")
        && share.join("themes/LumaEclipse/gtk-3.0/gtk.css").is_file()
}

// D-Bus-activated GTK clients (e.g. gedit) do not inherit panel variables.
// Publish only display identity and GTK discovery, never the control channel.
fn publish_displays(socket: &str, display: Option<u32>, share: Option<&std::path::Path>) {
    let mut cmd = Command::new("dbus-update-activation-environment");
    displays(&mut cmd, socket, display);
    cmd.args([
        "--systemd",
        "WAYLAND_DISPLAY",
        "XDG_SESSION_TYPE",
        "XDG_CURRENT_DESKTOP",
        "XDG_SESSION_DESKTOP",
    ]);
    if display.is_some() {
        cmd.arg("DISPLAY");
    } else {
        cmd.arg("DISPLAY=");
    }
    if let Some(share) = share {
        prepend(&mut cmd, "XDG_DATA_DIRS", share, "/usr/local/share:/usr/share");
        cmd.env("GTK_THEME", "LumaEclipse").args(["GTK_THEME", "XDG_DATA_DIRS"]);
    }
    update_activation(cmd);
}

fn update_activation(mut cmd: Command) {
    // Bound the delay in case the user's bus is unavailable at login.
    let Ok(mut child) = cmd.spawn() else {
        warn!("dbus-update-activation-environment unavailable");
        return;
    };
    let start = Instant::now();
    loop {
        match child.try_wait() {
            Ok(Some(status)) if status.success() => break,
            Ok(Some(status)) => {
                warn!(%status, "Could not update D-Bus activation environment");
                break;
            }
            Ok(None) if start.elapsed() < Duration::from_millis(1200) => {
                std::thread::sleep(Duration::from_millis(8))
            }
            _ => {
                let _ = child.kill();
                let _ = child.wait();
                warn!("D-Bus environment update timed out");
                break;
            }
        }
    }
}

fn client(
    socket: &str,
    display: Option<u32>,
    program: &std::path::Path,
    path: &std::path::Path,
) -> Command {
    let mut cmd = Command::new(program);
    displays(&mut cmd, socket, display);
    if let Some(bin) = program.parent() {
        let share = bin.parent().unwrap_or(bin).join("share");
        let config = share.join("luma/desktop/fonts.conf");
        if config.is_file() {
            cmd.env("FONTCONFIG_FILE", config);
        }
        prepend(&mut cmd, "PATH", bin, "/usr/local/bin:/usr/bin:/bin");
        prepend(
            &mut cmd,
            "XDG_DATA_DIRS",
            &share,
            "/usr/local/share:/usr/share",
        );
        if use_gtk_theme(&share) {
            cmd.env("GTK_THEME", "LumaEclipse");
        }
    }
    cmd.env_remove("LUMA_SOFTWARE_SESSION")
        .env_remove("LUMA_PREVIEW_FD")
        .env_remove("NIRI_SOCKET")
        .env_remove("HYPRLAND_INSTANCE_SIGNATURE")
        .env_remove("QT_WAYLAND_SHELL_INTEGRATION")
        .env("QT_QPA_PLATFORM", "wayland")
        .env("LUMA_CONTROL", path);
    cmd
}

// An unhealthy component may retry indefinitely, but never in a tight loop.
// Only sustained uptime resets a crash streak. The compositor keeps running.
#[derive(Default)]
struct Recovery {
    started: Option<Instant>,
    retry: Option<Instant>,
    failures: u32,
    restarts: u32,
}

impl Recovery {
    fn ready(&self, now: Instant) -> bool {
        self.retry.is_none_or(|when| now >= when)
    }

    fn started(&mut self, now: Instant) {
        if self.retry.take().is_some() {
            self.restarts = self.restarts.saturating_add(1);
        }
        self.started = Some(now);
    }

    fn failed(&mut self, now: Instant) -> Duration {
        if self.started.take().is_some_and(|t| now.duration_since(t) >= Duration::from_secs(60)) {
            self.failures = 0;
        }
        let wait = Duration::from_secs((1u64 << self.failures.min(6)).min(60));
        self.failures = self.failures.saturating_add(1);
        self.retry = Some(now + wait);
        wait
    }
}

#[cfg(test)]
mod recovery_tests {
    use super::*;

    #[test]
    fn bounded_retries_reset_only_after_stable_uptime() {
        let mut recovery = Recovery::default();
        let mut now = Instant::now();
        for seconds in [1, 2, 4, 8, 16, 32, 60, 60] {
            assert!(recovery.ready(now));
            recovery.started(now);
            let delay = recovery.failed(now);
            assert_eq!(delay, Duration::from_secs(seconds));
            assert!(!recovery.ready(now));
            now += delay;
        }
        recovery.started(now);
        assert_eq!(recovery.restarts, 8);
        assert_eq!(recovery.failed(now + Duration::from_secs(60)), Duration::from_secs(1));
        assert_eq!(recovery.failures, 1);
    }
}

struct PolicyAgent {
    candidates: Vec<PathBuf>,
    child: Option<Child>,
    socket: String,
    display: Option<u32>,
    current: usize,
    recovery: Recovery,
}

impl PolicyAgent {
    fn start(native: PathBuf, socket: &str, display: Option<u32>) -> Self {
        let mut agent = Self {
            candidates: vec![
                native,
                "/usr/lib/polkit-gnome/polkit-gnome-authentication-agent-1".into(),
                "/usr/libexec/polkit-gnome-authentication-agent-1".into(),
                "/usr/lib/polkit-kde-authentication-agent-1".into(),
            ],
            child: None,
            socket: socket.into(),
            display,
            current: 0,
            recovery: Recovery::default(),
        };
        agent.tick();
        agent
    }

    fn tick(&mut self) {
        let now = Instant::now();
        if let Some(child) = self.child.as_mut() {
            let Ok(Some(status)) = child.try_wait() else { return };
            self.child = None;
            let delay = self.recovery.failed(now);
            report("auth", Incident::Exit(status), self.recovery.restarts);
            warn!(?status, ?delay, program = ?self.candidates[self.current],
                "Authorization agent exited, scheduling recovery");
            // Retry the native UI twice before advancing through alternatives.
            // Never interrupt a functioning fallback during authentication.
            if self.recovery.failures < 3 {
                self.current = 0;
            } else {
                self.current = (self.current + 1) % self.candidates.len();
            }
            return;
        }
        if !self.recovery.ready(now) {
            return;
        }
        for offset in 0..self.candidates.len() {
            let index = (self.current + offset) % self.candidates.len();
            let program = &self.candidates[index];
            if !program.is_file() {
                continue;
            }
            let mut cmd = Command::new(program);
            displays(&mut cmd, &self.socket, self.display);
            match cmd.env_remove("QT_WAYLAND_SHELL_INTEGRATION")
                .env("QT_QPA_PLATFORM", "wayland").spawn() {
                Ok(child) => {
                    self.current = index;
                    self.recovery.started(now);
                    info!(?program, pid = child.id(), "Started authorization agent");
                    self.child = Some(child);
                    return;
                }
                Err(err) => warn!(?program, %err, "Failed to launch authorization agent"),
            }
        }
        let delay = self.recovery.failed(now);
        report("auth", Incident::Spawn, self.recovery.restarts);
        warn!(?delay, "No authorization agent available, scheduling recovery");
    }

    fn status(&self) -> &'static str {
        match (&self.child, self.current) {
            (None, _) => "retrying",
            (Some(_), 0) => "luma",
            (Some(_), _) => "fallback",
        }
    }
}

impl Drop for PolicyAgent {
    fn drop(&mut self) {
        if let Some(mut child) = self.child.take() {
            let _ = child.kill();
            let _ = child.wait();
        }
    }
}

fn cast_command(socket: &str, display: Option<u32>) -> io::Result<Command> {
    let mut cmd = Command::new(env::current_exe()?.with_file_name("luma-cast"));
    displays(&mut cmd, socket, display);
    cmd.env("GDK_BACKEND", "wayland");
    Ok(cmd)
}

impl Session {
    pub(crate) fn start(
        socket: &str,
        native: bool,
        display: Option<u32>,
        thumbnails: &mut thumbnails::Thumbnails,
    ) -> io::Result<Self> {
        let runtime = env::var_os("XDG_RUNTIME_DIR").ok_or(io::ErrorKind::NotFound)?;
        let path =
            PathBuf::from(runtime).join(format!("luma-{}-{}.sock", socket, std::process::id()));
        let ctl = UnixDatagram::bind(&path)?;
        ctl.set_nonblocking(true)?;
        let executable = shell_program::initial()?;
        let cast_enabled = native || (env::var("LUMA_PRIVATE_PREVIEW").as_deref() == Ok("1")
            && env::var("LUMA_TEST_CAST").as_deref() == Ok("1"));
        let mut cast_recovery = cast_enabled.then(Recovery::default);
        let broker = cast_recovery.as_mut().and_then(|recovery| {
            match cast_command(socket, display).and_then(Connection::spawn) {
                Ok(link) => {
                    recovery.started(Instant::now());
                    Some(Broker::new(link))
                }
                Err(err) => {
                    let delay = recovery.failed(Instant::now());
                    report("cast", Incident::Spawn, recovery.restarts);
                    warn!(%err, ?delay, "Screen sharing unavailable, scheduling recovery");
                    None
                }
            }
        });
        let theme = executable.parent().and_then(|bin| bin.parent())
            .map(|root| root.join("share"))
            .filter(|share| native && use_gtk_theme(share));
        let mut command = client(socket, display, &executable, &path);
        if let Err(err) = thumbnails.attach(&mut command) {
            warn!(%err, "Taskbar previews unavailable");
        }
        let child = command
            .env("LUMA_SHELL_API", "1")
            .env("LUMA_NATIVE_SESSION", if native { "1" } else { "0" })
            .env("LUMA_RELOAD_SUPPORTED", if native { "1" } else { "0" })
            .arg("--shell")
            .spawn()
            .inspect_err(|_| {
                report("shell", Incident::Spawn, 0);
                let _ = fs::remove_file(&path);
            })?;
        if native {
            publish_displays(socket, display, theme.as_deref());
        }
        // The Weston recovery session also owns a logind login, even
        // though it uses winit. Ordinary nested previews must not register.
        let software_login = env::var("LUMA_SOFTWARE_SESSION").as_deref() == Ok("1")
            && env::var_os("LUMA_PRIVATE_PREVIEW").is_none()
            && env::var_os("XDG_SESSION_ID").is_some();
        let policy_agent = (native || software_login).then(|| {
            PolicyAgent::start(executable.with_file_name("luma-auth"), socket, display)
        });
        info!(?path, "Eclipse desktop started");
        let shell = PathBuf::from(format!("{}.{}", path.display(), child.id()));
        Ok(Self {
            #[cfg(feature="xwayland")]
            game_cursor: Default::default(),
            shell,
            check_update: Instant::now(),
            pending_update: None,
            last_tasks: Vec::new(),
            last_bar: Vec::new(),
            last_fullscreen: Vec::new(),
            capture_status: [0; 6],
            capture_notice: None,
            paste: Default::default(),
            language: Default::default(),
            path,
            activation_theme: theme.is_some(),
            lock_notified: false,
            last_lock_ms: None,
            ctl,
            child: Some(child),
            native,
            recovery: Recovery { started: Some(Instant::now()), ..Default::default() },
            broker,
            cast_recovery,
            connecting: None,
            policy_agent,
            check: Instant::now(),
            preview: !native && env::var("LUMA_PRIVATE_PREVIEW").as_deref() == Ok("1"),
        })
    }
    fn supervise_cast<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        let Some(recovery) = &mut self.cast_recovery else { return };
        let now = Instant::now();
        if let Some(broker) = &mut self.broker {
            let Some(status) = broker.exit_status() else {
                broker.tick(state);
                return;
            };
            report("cast", Incident::Exit(status), recovery.restarts);
            // Never resume a previously authorized capture after a crash.
            state.capture.cancel_cast();
            self.broker = None;
            let delay = recovery.failed(now);
            warn!(?delay, "Screen sharing broker exited, scheduling recovery");
        }
        if let Some(rx) = &self.connecting {
            use std::sync::mpsc::TryRecvError;
            let result = match rx.try_recv() {
                Ok(result) => result,
                Err(TryRecvError::Empty) => return,
                Err(TryRecvError::Disconnected) => Err(io::Error::other("broker worker exited")),
            };
            self.connecting = None;
            match result {
                Ok(link) => {
                    self.broker = Some(Broker::new(link));
                    recovery.started(now);
                    info!("Screen sharing broker recovered");
                }
                Err(err) => {
                    let delay = recovery.failed(now);
                    report("cast", Incident::Spawn, recovery.restarts);
                    warn!(%err, ?delay, "Could not restart screen sharing broker");
                }
            }
        } else if recovery.ready(now) {
            let Some(socket) = state.socket_name.as_deref() else { return };
            let command = cast_command(socket, state.x11_display());
            // The readiness handshake can take up to two seconds. Keep it off
            // the compositor thread once clients have connected.
            let (tx, rx) = std::sync::mpsc::sync_channel(1);
            self.connecting = Some(rx);
            std::thread::spawn(move || {
                let _ = tx.send(command.and_then(Connection::spawn));
            });
        }
    }

    fn supervise_shell<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        let now = Instant::now();
        if let Some(child) = &mut self.child {
            let Ok(Some(status)) = child.try_wait() else {
                if self.check_update.elapsed() >= Duration::from_secs(5) {
                    self.check_update = now;
                    if crate::render::refresh_shader() {
                        for output in state.space.outputs() {
                            state.backend_data.reset_buffers(output);
                        }
                    }
                    // Require a stable replacement across two probes. The shell
                    // can defer this request during capture, a popup or sleep.
                    let update = shell_program::replacement(child.id());
                    if update.is_some() && self.pending_update == update && state.capture.status()[1] == 0 {
                        let _ = self.ctl.send_to(b"shell-update", &self.shell);
                    }
                    self.pending_update = update;
                }
                return;
            };
            // 75 is reserved for an orderly, shell-only restart. Never treat
            // this as logout, a crash or a failed private session test.
            let planned = status.code() == Some(75);
            if !planned && (status.success() || self.preview) {
                info!(?status, "Desktop shell exited");
                state.running.store(false, Ordering::SeqCst);
                return;
            }
            self.child = None;
            let _ = fs::remove_file(&self.shell);
            self.pending_update = None;
            if !planned {
                let delay = self.recovery.failed(now);
                report("shell", Incident::Exit(status), self.recovery.restarts);
                error!(?status, ?delay, "Desktop shell crashed, preserving session and restarting");
                return;
            }
            info!("Restarting desktop shell, preserving session");
        }
        if !self.recovery.ready(now) {
            return;
        }
        let result = (|| -> io::Result<Child> {
            let socket = state.socket_name.as_deref().ok_or(io::ErrorKind::NotFound)?;
            let program = shell_program::program()?;
            let mut cmd = client(socket, state.x11_display(), &program, &self.path);
            state.thumbnails = Default::default();
            if let Err(err) = state.thumbnails.attach(&mut cmd) {
                warn!(%err, "Taskbar previews unavailable");
            }
            cmd.env("LUMA_SHELL_API", "1")
                .env("LUMA_NATIVE_SESSION", if self.native { "1" } else { "0" })
                .env("LUMA_RELOAD_SUPPORTED", if self.native { "1" } else { "0" })
                .arg("--shell")
                .spawn()
        })();
        match result {
            Ok(child) => {
                self.shell = PathBuf::from(format!("{}.{}", self.path.display(), child.id()));
                self.last_bar.clear();
                self.last_fullscreen.clear();
                self.last_tasks.clear();
                self.capture_status = [0; 6];
                self.paste = Default::default();
                self.recovery.started(now);
                info!(pid = child.id(), "Desktop shell recovered");
                self.child = Some(child);
            }
            Err(err) => {
                let delay = self.recovery.failed(now);
                report("shell", Incident::Spawn, self.recovery.restarts);
                error!(%err, ?delay, "Could not restart desktop shell");
            }
        }
    }

    pub fn dispatch<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        state.lock_tick();
        if crate::lock::active() {
            self.last_lock_ms = Some(state.clock.now().as_millis() as u64);
            self.paste = Default::default();
            state.current_selection = 0;
            if crate::lock::secure() && !self.lock_notified {
                self.lock_notified = self.ctl.send_to(b"!", &self.shell).is_ok();
            }
            return;
        }
        self.lock_notified = false;
        #[cfg(feature="xwayland")]
        self.game_cursor.tick(state);
        self.supervise_cast(state);
        if self.check.elapsed() > Duration::from_millis(500) {
            self.check = Instant::now();
            if let Some(agent) = &mut self.policy_agent { agent.tick(); }
            self.supervise_shell(state);
            if !state.running.load(Ordering::SeqCst) { return; }
        }
        // Deliver interactive requests on the next compositor tick rather than
        // waiting for the taskbar's next periodic status update.
        let shell = &self.shell;
        self.language.tick(state);
        if let Some(action) = state.panel_action {
            let sent = if action == 0xb1 {
                let mut request = [0xb1; 5];
                request[1..].copy_from_slice(&self.paste.request_fix(state).to_be_bytes());
                self.ctl.send_to(&request, shell)
            } else {
                self.ctl.send_to(&[action], shell)
            };
            if sent.is_ok() {
                state.panel_action = None;
            }
        }
        if let Some(result) = state.publish_capture() {
            self.capture_notice = Some(result);
        }
        if let Some(data) = self.capture_notice.as_mut() {
            match self.ctl.send_to(data, shell) {
                Ok(_) => self.capture_notice = None,
                Err(err) if err.kind() == io::ErrorKind::WouldBlock => (),
                // Small socket limits should only cost the thumbnail.
                Err(_) if data.len() > 13 => data.truncate(9),
                Err(_) => self.capture_notice = None,
            }
        }
        let status = state.capture.status();
        if self.capture_status != status && self.ctl.send_to(&status, shell).is_ok() {
            self.capture_status = status;
        }
        if let Some(packet) = tasks::take_menu(state) {
            let _ = self.ctl.send_to(&packet, shell);
        }
        self.paste.dispatch(state);
        let preview = self.preview;
        let mut packet = [0u8; 1024];
        for _ in 0..16 {
            let Ok((len, from)) = self.ctl.recv_from(&mut packet) else {
                break;
            };
            let is_shell = self.child.is_some() && from.as_pathname() == Some(shell.as_path());
            match &packet[..len] {
                [b'~', data @ ..] if is_shell => {
                    if let Some(reply) = state.workspace_profile(data) {
                        let _ = self.ctl.send_to(&reply, shell);
                    }
                    continue;
                }
                b"status" => {
                    if is_shell {
                        // A maximized window may leave wallpaper visible. Only
                        // suspend a desktop the renderer actually skips.
                        let mut fullscreen = b"f\n".to_vec();
                        let single = state.space.outputs().count() == 1;
                        for output in state.space.outputs() {
                            if output.user_data().get::<crate::shell::FullscreenSurface>()
                                .and_then(|slot| slot.get()).is_some() {
                                if single {
                                    fullscreen.push(b'*');
                                } else {
                                    fullscreen.extend_from_slice(output.name().as_bytes());
                                }
                                fullscreen.push(b'\n');
                            }
                        }
                        if fullscreen != self.last_fullscreen && self.ctl.send_to(&fullscreen, shell).is_ok() {
                            self.last_fullscreen = fullscreen;
                        }
                        let edges = tasks::covered_edges(state);
                        if edges != self.last_bar && self.ctl.send_to(&edges, shell).is_ok() {
                            self.last_bar = edges;
                        }
                        let update = tasks::packet(state);
                        if update != self.last_tasks && self.ctl.send_to(&update, shell).is_ok() {
                            self.last_tasks = update;
                        }
                    }
                }
                [b'U', size, name @ ..] if is_shell => {
                    if (16..=72).contains(size) && name.len() <= 100
                        && !name.starts_with(b".")
                        && name.iter().all(|c| c.is_ascii_alphanumeric() || b"-_. +".contains(c))
                    {
                        if let Ok(theme) = std::str::from_utf8(name) {
                            state.backend_data.set_cursor_theme(theme, u32::from(*size));
                        }
                    }
                    continue;
                }
                [b'J', data @ ..] if is_shell => {
                    if let Some(prefs) = crate::effects::Effects::parse(data) {
                        // Switching between native and composited surfaces changes
                        // damage history even if clients keep the same buffer.
                        if state.effects.radius != prefs.radius ||
                            state.effects.glass != prefs.glass ||
                            (state.effects.bar_finish == 3) != (prefs.bar_finish == 3) {
                            for output in state.space.outputs() {
                                state.backend_data.reset_buffers(output);
                            }
                        }
                        state.effects = prefs;
                    }
                    continue;
                }
                [b'K', data @ ..] if is_shell => {
                    if let Some(prefs) = crate::input_handler::InputPreferences::parse(data) {
                        state.input_preferences = prefs;
                    }
                    continue;
                }
                [b'M', data @ ..] if is_shell => tasks::menu_action(state, data),
                b"history-open" if is_shell => self.paste.open(state),
                b"paste-history" if is_shell => self.paste.accept(),
                bytes if is_shell && bytes.starts_with(b"fix-layout") && bytes.len() == 14 => {
                    self.paste.accept_fix(u32::from_be_bytes(bytes[10..].try_into().unwrap()));
                    continue;
                }
                b"health" => {
                    if let Some(p) = from.as_pathname() {
                        // No commands, account names or authentication data.
                        let report = format!("shell={} shell_restarts={} auth={} auth_restarts={} cast={} cast_restarts={}",
                            if self.child.is_some() { "running" } else { "retrying" },
                            self.recovery.restarts,
                            self.policy_agent.as_ref().map_or("disabled", PolicyAgent::status),
                            self.policy_agent.as_ref().map_or(0, |agent| agent.recovery.restarts),
                            if self.broker.is_some() { "running" } else if self.cast_recovery.is_some() { "retrying" } else { "disabled" },
                            self.cast_recovery.as_ref().map_or(0, |r| r.restarts));
                        let _ = self.ctl.send_to(report.as_bytes(), p);
                    }
                    continue;
                }
                b"report" => {
                    if let Some(p) = from.as_pathname() {
                        let msg =
                            format!("{} {}", state.desk_number(), state.space.elements().count());
                        let _ = self.ctl.send_to(msg.as_bytes(), p);
                    }
                    continue;
                }
                [b'Q', stamp @ ..] if is_shell && stamp.len() == 8 => {
                    state.capture.save_copy(u64::from_be_bytes(stamp.try_into().unwrap()));
                }
                b"open-capture" if is_shell => state.request_region(),
                b"stop-recording" if is_shell => state.capture.stop_recording(),
                b"lock" if is_shell => {
                    state.peek(false);
                    state.start_locker();
                }
                request if (is_shell && self.native && request.starts_with(b"reload-compositor"))
                    || (preview && request.starts_with(b"test-reload-compositor")) => {
                    let prefix = if preview { b"test-reload-compositor".len() } else { b"reload-compositor".len() };
                    let reason: &[u8] = if !reload::fresh(&request[prefix..], state.clock.now().as_millis() as u64, self.last_lock_ms)
                        || state.locker.is_some() || crate::lock::active()
                        || state.capture.busy_for_reload() || !state.backend_data.can_reload() {
                        b"busy"
                    } else if state.policy.has_clients(&state.space) {
                        b"windows"
                    } else if !reload::schedule(self.native) {
                        b"unavailable"
                    } else {
                        if preview {
                            if let Some(peer) = from.as_pathname() {
                                let _ = self.ctl.send_to(b"ready", peer);
                            }
                        }
                        info!("Restarting compositor in the current login");
                        state.running.store(false, Ordering::SeqCst);
                        return;
                    };
                    if preview {
                        if let Some(peer) = from.as_pathname() {
                            let _ = self.ctl.send_to(reason, peer);
                        }
                    } else {
                        let _ = self.ctl.send_to(&[b"reload-".as_slice(), reason].concat(), shell);
                    }
                    continue;
                }
                b"logout" if is_shell => {
                    state.running.store(false, Ordering::SeqCst);
                    return;
                }
                [b'N', data @ ..] if is_shell && data.len() > 4 && len < packet.len() => {
                    let (ticket, targets) = data.split_at(4);
                    let matched = std::str::from_utf8(targets)
                        .is_ok_and(|names| state.focus_notification(names));
                    if !matched && ticket != [0; 4] {
                        let mut reply = [b'n'; 5];
                        reply[1..].copy_from_slice(ticket);
                        let _ = self.ctl.send_to(&reply, shell);
                    }
                }
                [b'W', data @ ..] if is_shell || preview => tasks::action(state, data, false),
                [b'X', data @ ..] if is_shell => tasks::action(state, data, true),
                b"overview" if is_shell || preview => state.toggle_overview(),
                b"desktop" if is_shell || preview => state.toggle_desktop(),
                b"power" => state.panel_action = Some(b'P'),
                // The automated capture probe is absent from real sessions.
                b"test-shell-ready" if preview => {
                    // The client socket is bound before the panel reserves its
                    // work area. Snap Assist uses the final, reserved geometry.
                    let ready = !self.last_tasks.is_empty() && state.space.outputs().any(|o| {
                        crate::policy::work_area(&state.space, o)
                            .zip(state.space.output_geometry(o))
                            .is_some_and(|(work, full)| work.size.h < full.size.h)
                    });
                    if let Some(p) = from.as_pathname() {
                        let _ = self.ctl.send_to(&[if ready { b'1' } else { b'0' }], p);
                    }
                    continue;
                }
                b"test-shell-restart" if preview => {
                    let _ = self.ctl.send_to(b"shell-update", shell);
                }
                b"test-lock" if preview => state.start_locker(),
                b"test-print" if preview => state.request_screenshot(),
                b"test-layout-fix" if preview => state.panel_action = Some(0xb1),
                // The nested probe never receives a real profile packet or
                // supplies a profile name, placement or launcher.
                b"test-profile-save" if preview => state.panel_action = Some(b'['),
                b"test-profile-restore" if preview => state.panel_action = Some(b']'),
                b"test-effects" if preview => {
                    if let Some(p) = from.as_pathname() {
                        let fx = state.effects;
                        let values = format!("{} {} {} {} {} {}", fx.animations as u8,
                            fx.glass as u8, fx.cursor_mode, fx.bar_finish, fx.window_open, fx.window_close);
                        let _ = self.ctl.send_to(values.as_bytes(), p);
                    }
                    continue;
                }
                b"test-snap-assist" if preview => {
                    state.snap_window("layouts");
                    state.snap_digit(6);
                    state.finish_snap_picker(crate::shell::snap::SnapChoice::Space);
                }
                b"test-snap-fill" if preview => {
                    state.finish_snap_picker(crate::shell::snap::SnapChoice::Place);
                }
                b"test-snap-frame" if preview => {
                    use smithay::desktop::space::SpaceElement;
                    if let Some(p) = from.as_pathname() {
                        let mut frames = String::new();
                        for w in state.space.elements() {
                            if let Some(loc) = state.space.element_location(w) {
                                frames.push_str(&format!("{}:{} ",loc.x,w.geometry().size.w));
                            }
                        }
                        let _ = self.ctl.send_to(frames.as_bytes(), p);
                    }
                    continue;
                }
                b"test-tab" if preview => state.step_switcher(false),
                b"test-reverse" if preview => state.step_switcher(true),
                b"test-cancel" if preview => state.finish_switcher(false),
                b"test-commit" if preview => state.finish_switcher(true),
                b"test-tasks" if preview => {
                    if let Some(p) = from.as_pathname() {
                        let _ = self.ctl.send_to(&tasks::packet(state), p);
                    }
                    continue;
                }
                b"quick" => state.panel_action = Some(b'A'),
                b"launcher" => state.panel_action = Some(b'L'),
                [b'd', n @ b'1'..=b'9'] => state.switch_desk(n - b'0'),
                b"minimize" => state.minimize_window(),
                b"cycle" => state.cycle_window(),
                b"files" => state.open_luma("files"),
                b"settings" => state.open_luma("settings"),
                b"photos" => state.open_luma("photos"),
                [b'Y', data @ ..] if is_shell => {
                    let Ok(layout) = std::str::from_utf8(data) else { continue };
                    let mut codes = Vec::new();
                    let valid = layout.split(',').all(|code| {
                        if codes.len() >= 4 || codes.contains(&code) || code.is_empty()
                            || code.len() > 20 || !code.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_' || c == b'-') {
                            return false;
                        }
                        codes.push(code);
                        true
                    });
                    if let Some(keyboard) = state.seat.get_keyboard() {
                        let config = smithay::input::keyboard::XkbConfig {
                            layout,
                            ..crate::state::keyboard_config()
                        };
                        // A new shell always resends the layout list. Acknowledge
                        // it without resetting XKB or forgetting app-specific groups.
                        if valid && state.layout_codes == layout {
                            let _ = self.ctl.send_to(&packet[..len], shell);
                        } else if valid && keyboard.set_xkb_config(state, config).is_ok() {
                            state.layout_codes = layout.to_owned();
                            self.language = Default::default();
                            let _ = self.ctl.send_to(&packet[..len], shell);
                        } else {
                            let _ = self.ctl.send_to(b"y", shell);
                        }
                    }
                }
                b"layout" => {
                    if let Some(keyboard) = state.seat.get_keyboard() {
                        keyboard.with_xkb_state(state, |mut xkb| xkb.cycle_next_layout());
                    }
                }
                _ => continue,
            }
            if let Some(p) = from.as_pathname() {
                let mut visible = 0u8;
                for window in state.space.elements() {
                    visible |= match crate::policy::app_id(window).as_deref() {
                        Some("luma-files") => 1,
                        Some("luma-settings") => 2,
                        Some("luma-photos") => 4,
                        _ => 0,
                    };
                }
                let layout = state.seat.get_keyboard().map_or(0, |keyboard| {
                    keyboard.modifier_state().serialized.layout_effective as u8
                });
                let status = [b'0' + state.desk_number(), visible, layout, state.desk_count()];
                // Non-shell clients use the original three-byte status protocol.
                let _ = self.ctl.send_to(&status[..if is_shell { 4 } else { 3 }], p);
            }
        }
    }
}
impl Drop for Session {
    fn drop(&mut self) {
        drop(self.policy_agent.take());
        if self.activation_theme {
            // The user bus can outlive a graphical session.
            let mut cmd = Command::new("dbus-update-activation-environment");
            cmd.env("GTK_THEME", env::var_os("GTK_THEME").unwrap_or_default())
                .env("XDG_DATA_DIRS", env::var_os("XDG_DATA_DIRS")
                    .unwrap_or_else(|| "/usr/local/share:/usr/share".into()))
                .args(["--systemd", "GTK_THEME", "XDG_DATA_DIRS"]);
            update_activation(cmd);
        }
        if let Some(mut child) = self.child.take() {
            let _ = child.kill();
            let _ = child.wait();
        }
        let _ = fs::remove_file(&self.shell);
        let _ = fs::remove_file(&self.path);
    }
}
impl<B: Backend> AnvilState<B> {
    pub fn open_luma(&mut self, id: &str) {
        let Some(socket) = self.socket_name.as_deref().map(str::to_owned) else {
            return;
        };
        if !matches!(id, "files" | "settings" | "photos" | "terminal")
            || (id != "terminal" && self.summon_app(&format!("luma-{id}")))
        {
            return;
        }
        let Ok(exe) = shell_program::program() else { return };
        let Some(runtime) = env::var_os("XDG_RUNTIME_DIR") else {
            return;
        };
        let path =
            PathBuf::from(runtime).join(format!("luma-{}-{}.sock", socket, std::process::id()));
        match client(
            &socket,
            self.x11_display(),
            &exe,
            &path,
        )
        .arg(format!("--{id}"))
        .spawn()
        {
            Ok(mut c) => {
                std::thread::spawn(move || {
                    let _ = c.wait();
                });
            }
            Err(e) => warn!("Launching Luma {id} failed: {e}"),
        }
    }
}
