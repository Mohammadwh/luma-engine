//! Per-session control channel between the compositor and its desktop.
//! Only the shell receives application IDs and window titles. Commands are fixed.
use crate::{state::Backend, AnvilState};

#[path = "history_paste.rs"]
mod history_paste;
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
    child: Child,
    broker: Option<crate::screenshot::cast::Broker>,
    policy_agent: Option<PolicyAgent>,
    check: Instant,
    preview: bool,
    activation_theme: bool,
    shell: PathBuf,
    last_tasks: Vec<u8>,
    last_bar: Vec<u8>,
    capture_status: [u8; 6],
    capture_notice: Option<Vec<u8>>,
    paste: history_paste::Paste,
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

// Keep the agent inside the login session. Each fallback is tried at most
// once so a broken backend cannot cause a spawn loop.
struct PolicyAgent {
    candidates: std::vec::IntoIter<PathBuf>,
    child: Option<Child>,
    socket: String,
    display: Option<u32>,
}

impl PolicyAgent {
    fn start(native: PathBuf, socket: &str, display: Option<u32>) -> Self {
        let mut agent = Self {
            candidates: vec![
                native,
                "/usr/lib/polkit-gnome/polkit-gnome-authentication-agent-1".into(),
                "/usr/libexec/polkit-gnome-authentication-agent-1".into(),
                "/usr/lib/polkit-kde-authentication-agent-1".into(),
                "/usr/lib/hyprpolkitagent/hyprpolkitagent".into(),
            ].into_iter(),
            child: None,
            socket: socket.into(),
            display,
        };
        agent.tick();
        agent
    }

    fn tick(&mut self) {
        if let Some(child) = self.child.as_mut() {
            let Ok(Some(status)) = child.try_wait() else { return };
            warn!(?status, "Authorization agent exited");
            self.child = None;
        } else if self.candidates.len() == 0 {
            return;
        }
        for program in self.candidates.by_ref().filter(|p| p.is_file()) {
            let mut cmd = Command::new(&program);
            displays(&mut cmd, &self.socket, self.display);
            match cmd.env_remove("QT_WAYLAND_SHELL_INTEGRATION")
                .env("QT_QPA_PLATFORM", "wayland").spawn() {
                Ok(child) => {
                    self.child = Some(child);
                    return;
                }
                Err(err) => warn!(?program, %err, "Failed to launch authorization agent"),
            }
        }
        warn!("No authorization agent available");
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
        let executable = env::current_exe()?.with_file_name("luma-desktop");
        let broker = if native || env::var("LUMA_PRIVATE_PREVIEW").as_deref()==Ok("1") && env::var("LUMA_TEST_CAST").as_deref()==Ok("1") {
            let mut cmd=Command::new(executable.with_file_name("luma-cast"));
            displays(&mut cmd,socket,display);
            cmd.env("GDK_BACKEND","wayland");
            crate::screenshot::cast::Broker::spawn(cmd).map_err(|e|warn!(%e,"Screen sharing unavailable")).ok()
        } else {None};
        let theme = executable.parent().and_then(|bin| bin.parent())
            .map(|root| root.join("share"))
            .filter(|share| native && use_gtk_theme(share));
        let mut command = client(socket, display, &executable, &path);
        if let Err(err) = thumbnails.attach(&mut command) {
            warn!(%err, "Taskbar previews unavailable");
        }
        let child = command
            .env("LUMA_NATIVE_SESSION", if native { "1" } else { "0" })
            .arg("--shell")
            .spawn()
            .inspect_err(|_| {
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
            last_tasks: Vec::new(),
            last_bar: Vec::new(),
            capture_status: [0; 6],
            capture_notice: None,
            paste: Default::default(),
            path,
            activation_theme: theme.is_some(),
            ctl,
            child,
            broker,
            policy_agent,
            check: Instant::now(),
            preview: !native && env::var("LUMA_PRIVATE_PREVIEW").as_deref() == Ok("1"),
        })
    }
    pub fn dispatch<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        state.lock_tick();
        if crate::lock::active(){return;}
        #[cfg(feature="xwayland")]
        self.game_cursor.tick(state);
        if let Some(b)=&mut self.broker {b.tick(state);}
        if self.check.elapsed() > Duration::from_millis(500) {
            self.check = Instant::now();
            if let Some(agent) = &mut self.policy_agent { agent.tick(); }
            if let Ok(Some(status)) = self.child.try_wait() {
                error!(?status, "Luma shell exited, closing session");
                state.running.store(false, Ordering::SeqCst);
                return;
            }
        }
        // Deliver interactive requests on the next compositor tick rather than
        // waiting for the taskbar's next periodic status update.
        let shell = &self.shell;
        if let Some(action) = state.panel_action {
            if self.ctl.send_to(&[action], shell).is_ok() {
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
            let is_shell = from.as_pathname() == Some(shell.as_path());
            match &packet[..len] {
                b"status" => {
                    if is_shell {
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
                        if state.effects.glass != prefs.glass ||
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
                b"test-lock" if preview => state.start_locker(),
                b"test-print" if preview => state.request_screenshot(),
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
                [b'd', n @ b'1'..=b'4'] => state.switch_desk(n - b'0'),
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
                        if valid && keyboard.set_xkb_config(state, config).is_ok() {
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
                let _ = self
                    .ctl
                    .send_to(&[b'0' + state.desk_number(), visible, layout], p);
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
        let _ = self.child.kill();
        let _ = self.child.wait();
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
        let Ok(exe) = env::current_exe() else { return };
        let Some(runtime) = env::var_os("XDG_RUNTIME_DIR") else {
            return;
        };
        let path =
            PathBuf::from(runtime).join(format!("luma-{}-{}.sock", socket, std::process::id()));
        match client(
            &socket,
            self.x11_display(),
            &exe.with_file_name("luma-desktop"),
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
