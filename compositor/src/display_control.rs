//! Native display settings. The compositor owns the rollback deadline, even
//! if the Settings process crashes, is closed or loses its Wayland surface.
use super::{AnvilState, Backend, Output, Session, UdevData, UdevOutputId, WlMode};
use smithay::{
    input::pointer::MotionEvent, output::Scale, reexports::drm::control::Mode,
    utils::SERIAL_COUNTER,
};
use std::{
    fmt::Write,
    io,
    os::unix::net::UnixDatagram,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};
use tracing::warn;

type State = AnvilState<UdevData>;
const TIMEOUT: Duration = Duration::from_secs(15);
const MISSING: &str = "Display disconnected. Refresh the display list.";

pub(super) struct Modes(pub Vec<Mode>);

impl Modes {
    pub fn new(modes: &[Mode]) -> Self {
        Self(
            modes
                .iter()
                .copied()
                .filter(|m| {
                    // Invalid timings would divide by zero in the DRM to wl_output conversion.
                    m.hsync().2 > 0
                        && m.vsync().2 > 0
                        && m.clock() > 0
                        && WlMode::from(*m).refresh > 0
                })
                .collect(),
        )
    }
}

fn mode_id(mode: WlMode) -> String {
    format!("{},{},{}", mode.size.w, mode.size.h, mode.refresh)
}

fn usable(mode: WlMode, percent: i32) -> bool {
    (100..=300).contains(&percent)
        && percent % 25 == 0
        && mode.size.w * 100 >= 640 * percent
        && mode.size.h * 100 >= 480 * percent
}

fn name(output: &Output) -> Option<String> {
    let id = output.user_data().get::<UdevOutputId>()?;
    Some(format!("card{}-{}", id.device_id.minor(), output.name()))
}

fn list(state: &State, mut reply: String) -> String {
    for output in state.space.outputs() {
        let (Some(name), Some(active), Some(modes)) = (
            name(output),
            output.current_mode(),
            output.user_data().get::<Modes>(),
        ) else {
            continue;
        };
        let preferred = output.preferred_mode().unwrap_or(active);
        let _ = write!(
            reply,
            "\n{} {} {:.0} {}",
            name,
            mode_id(active),
            output.current_scale().fractional_scale() * 100.,
            mode_id(preferred)
        );
        for &mode in &modes.0 {
            if usable(mode.into(), 100) {
                let _ = write!(reply, " {}", mode_id(mode.into()));
            }
        }
    }
    reply
}

struct Configuration {
    output: Output,
    mode: Mode,
    scale: Scale,
}

impl Configuration {
    fn apply(&self, state: &mut State) -> Result<Configuration, &'static str> {
        let output = &self.output;
        let id = output.user_data().get::<UdevOutputId>().ok_or(MISSING)?;
        state.space.output_geometry(output).ok_or(MISSING)?;
        let mut pointer = state.pointer.current_location();
        // Changing one display can move the adjacent displays. Preserve the
        // pointer's position on its original screen, wherever Settings is.
        let pointed = state.space.outputs().find_map(|o| {
            let rect = state.space.output_geometry(o)?;
            rect.contains(pointer.to_i32_round())
                .then(|| (o.clone(), rect))
        });
        let surface = state
            .backend_data
            .backends
            .get_mut(&id.device_id)
            .and_then(|device| device.surfaces.get_mut(&id.crtc))
            .ok_or(MISSING)?;
        let previous = surface.drm_output.with_compositor(|compositor| {
            let old = compositor.surface().pending_mode();
            if self.mode != old {
                // Only test this connector. Don't force other screens black
                // to free bandwidth when a timing cannot be supported.
                compositor.use_mode(self.mode).map_err(|err| {
                    warn!(?err, "Display modeset rejected");
                    "The graphics driver rejected this display mode."
                })?;
            }
            Ok::<_, &'static str>(old)
        })?;
        surface.last_presentation_time = None;
        let previous = Configuration {
            output: output.clone(),
            mode: previous,
            scale: output.current_scale(),
        };
        output.change_current_state(Some(self.mode.into()), None, Some(self.scale), None);
        state.update_layers(output, |map| {
            map.arrange();
        });
        crate::shell::fixup_positions(&mut state.space, pointer);
        for screen in state.space.outputs() {
            if let Some(rect) = state.space.output_geometry(screen) {
                if screen.current_location() != rect.loc {
                    screen.change_current_state(None, None, None, Some(rect.loc));
                }
            }
        }
        if let Some((screen, old_geometry)) = pointed {
            let next = state.space.output_geometry(&screen).unwrap_or(old_geometry);
            let offset = pointer - old_geometry.loc.to_f64();
            pointer.x = next.loc.x as f64
                + offset.x * next.size.w as f64 / old_geometry.size.w.max(1) as f64;
            pointer.y = next.loc.y as f64
                + offset.y * next.size.h as f64 / old_geometry.size.h.max(1) as f64;
        }
        let device = state.pointer.clone();
        let under = state.surface_under(pointer);
        device.motion(
            state,
            under,
            &MotionEvent {
                location: pointer,
                serial: SERIAL_COUNTER.next_serial(),
                time: state.clock.now().as_millis(),
            },
        );
        device.frame(state);
        state.backend_data.reset_buffers(output);
        Ok(previous)
    }
}

struct Trial {
    owner: PathBuf,
    previous: Configuration,
    deadline: Instant,
    reverting: bool,
}

pub(super) struct Controller {
    socket: UnixDatagram,
    path: PathBuf,
    pending: Option<Trial>,
}

impl Drop for Controller {
    fn drop(&mut self) {
        let _ = std::fs::remove_file(&self.path);
    }
}

fn valid_peer(channel: &Path, peer: &Path) -> bool {
    let Some(suffix) = peer
        .as_os_str()
        .as_encoded_bytes()
        .strip_prefix(channel.as_os_str().as_encoded_bytes())
        .and_then(|s| s.strip_prefix(b"."))
    else {
        return false;
    };
    suffix.len() == 16 && suffix.iter().all(u8::is_ascii_hexdigit)
}

impl Controller {
    pub fn new(socket_name: &str) -> io::Result<Self> {
        let runtime = std::env::var_os("XDG_RUNTIME_DIR").ok_or(io::ErrorKind::NotFound)?;
        let path = PathBuf::from(runtime).join(format!(
            "luma-{socket_name}-{}.sock.display",
            std::process::id()
        ));
        let socket = UnixDatagram::bind(&path)?;
        socket.set_nonblocking(true)?;
        Ok(Self {
            socket,
            path,
            pending: None,
        })
    }

    fn send(&self, state: &State, peer: &Path, result: Result<&str, &str>) {
        let status = match result {
            Ok(status) => status.to_owned(),
            Err(error) => format!("ERROR {error}"),
        };
        let _ = self.socket.send_to(list(state, status).as_bytes(), peer);
    }

    fn restore(&mut self, state: &mut State) -> Result<&'static str, &'static str> {
        let Some(trial) = self.pending.as_mut() else {
            return Err("Preview already ended.");
        };
        if let Err(error) = trial.previous.apply(state) {
            if error != MISSING {
                trial.reverting = true;
                trial.deadline = Instant::now() + Duration::from_secs(1);
            } else {
                self.pending = None;
            }
            return Err(error);
        }
        self.pending = None;
        Ok("RESTORED")
    }

    fn request(
        &mut self,
        state: &mut State,
        peer: &Path,
        data: &str,
    ) -> Result<&'static str, &'static str> {
        if data == "LIST" {
            return Ok("LIST");
        }
        if !state.backend_data.session.is_active() {
            return Err("Login session is inactive.");
        }
        if let Some(trial) = &self.pending {
            if trial.owner != peer || trial.reverting {
                return Err("Another display change is in progress.");
            }
            if data == "REVERT" || Instant::now() >= trial.deadline {
                return self.restore(state);
            }
            if data == "KEEP"
                && state
                    .space
                    .output_geometry(&trial.previous.output)
                    .is_some()
            {
                // The KMS commit occurs on the next rendered frame. Never
                // save an uncommitted timing as a known working preset.
                let output = &trial.previous.output;
                let id = output.user_data().get::<UdevOutputId>().ok_or(MISSING)?;
                let surface = state
                    .backend_data
                    .backends
                    .get(&id.device_id)
                    .and_then(|gpu| gpu.surfaces.get(&id.crtc))
                    .ok_or(MISSING)?;
                if !surface
                    .drm_output
                    .with_compositor(|c| c.surface().current_mode() == c.surface().pending_mode())
                {
                    self.restore(state)?;
                    return Err("Display did not switch modes. Previous settings restored.");
                }
                self.pending = None;
                return Ok("KEPT");
            }
            return Err("Keep or revert the current preview first.");
        }
        // A manual revert may cross the deadline notification in flight.
        if data == "REVERT" {
            return Ok("RESTORED");
        }
        let parts: Vec<_> = data.split_ascii_whitespace().collect();
        let ["PREVIEW", key, timing, scale] = parts.as_slice() else {
            return Err("No display preview is active.");
        };
        let output = state
            .space
            .outputs()
            .find(|o| name(o).as_deref() == Some(*key))
            .cloned()
            .ok_or(MISSING)?;
        if state.capture.status()[1] != 0 || state.capture.pending_for(&output) {
            return Err("Finish screen capture before changing a display.");
        }
        let modes = output.user_data().get::<Modes>().ok_or(MISSING)?;
        let percent = scale.parse().map_err(|_| "Unsupported scale.")?;
        let mode = modes
            .0
            .iter()
            .copied()
            .find(|m| mode_id((*m).into()) == *timing && usable((*m).into(), percent))
            .ok_or("Unsupported display mode or scale.")?;
        let requested = Configuration {
            output,
            mode,
            scale: Scale::Fractional(percent as f64 / 100.),
        };
        let previous = requested.apply(state)?;
        self.pending = Some(Trial {
            owner: peer.to_owned(),
            previous,
            deadline: Instant::now() + TIMEOUT,
            reverting: false,
        });
        Ok("PREVIEW")
    }

    pub fn dispatch(&mut self, state: &mut State) {
        if let Some(trial) = &self.pending {
            if (Instant::now() >= trial.deadline && state.backend_data.session.is_active())
                || state
                    .space
                    .output_geometry(&trial.previous.output)
                    .is_none()
            {
                let peer = trial.owner.clone();
                let result = self.restore(state);
                self.send(state, &peer, result);
            }
        }
        let mut bytes = [0u8; 256];
        for _ in 0..4 {
            let Ok((n, from)) = self.socket.recv_from(&mut bytes) else {
                break;
            };
            let Some(peer) = from.as_pathname().filter(|p| valid_peer(&self.path, p)) else {
                continue;
            };
            if n == bytes.len() {
                continue;
            }
            let Ok(data) = std::str::from_utf8(&bytes[..n]) else {
                continue;
            };
            let result = self.request(state, peer, data);
            self.send(state, peer, result);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_unusable_scale_and_mode() {
        let mode = WlMode {
            size: (1280, 720).into(),
            refresh: 59940,
        };
        assert_eq!(mode_id(mode), "1280,720,59940");
        assert!(usable(mode, 150));
        assert!(!usable(mode, 175));
        assert!(!usable(mode, 110));
        assert!(!usable(mode, -100));
        assert!(!usable(mode, i32::MAX));
    }

    #[test]
    fn reply_only_to_this_sessions_display_clients() {
        let socket = Path::new("/run/x/luma.sock.display");
        assert!(valid_peer(
            socket,
            Path::new("/run/x/luma.sock.display.0123456789abcdef")
        ));
        assert!(!valid_peer(
            socket,
            Path::new("/run/x/luma.sock.display/../other")
        ));
        assert!(!valid_peer(
            socket,
            Path::new("/run/x/luma.sock.display.0123456789abcd/f")
        ));
        assert!(!valid_peer(
            socket,
            Path::new("/run/y/luma.sock.display.0123456789abcdef")
        ));
    }
}
