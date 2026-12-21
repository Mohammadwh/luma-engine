//! Anonymous, inherited, pull-only channel to the session consent broker.
use super::{Capture, Duration, Instant, Output, WindowElement};
use crate::{state::Backend, AnvilState};
use std::{
    io::{self, Read, Write},
    os::{fd::OwnedFd, unix::net::UnixStream},
    process::{Child, Command, Stdio},
    sync::mpsc::{self, Receiver, SyncSender},
};

#[derive(Debug)]
pub struct Connection {
    child: Child,
    commands: Receiver<u8>,
    frames: SyncSender<Vec<u8>>,
}
impl Drop for Connection {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}
impl Connection {
    pub fn spawn(mut cmd: Command) -> io::Result<Self> {
        let (mut link, peer) = UnixStream::pair()?;
        let mut reader = link.try_clone()?;
        let (tx, commands) = mpsc::sync_channel(4);
        let (frames, rx) = mpsc::sync_channel::<Vec<u8>>(1);
        reader.set_read_timeout(Some(Duration::from_secs(2)))?;
        let mut child = cmd.stdin(Stdio::from(OwnedFd::from(peer))).spawn()?;
        // Advertise the backend before desktop clients activate the portal.
        // The helper must signal before opening a Wayland display.
        let mut ready = [0];
        if reader.read_exact(&mut ready).is_err()
            || ready != [250]
            || reader.set_read_timeout(None).is_err()
        {
            let _ = child.kill();
            let _ = child.wait();
            return Err(io::Error::other("ScreenCast broker failed to start"));
        }
        std::thread::spawn(move || {
            let mut op = [0];
            while reader.read_exact(&mut op).is_ok() && tx.send(op[0]).is_ok() {}
        });
        std::thread::spawn(move || {
            while let Ok(frame) = rx.recv() {
                if link
                    .write_all(&(frame.len() as u32).to_be_bytes())
                    .and_then(|_| link.write_all(&frame))
                    .is_err()
                {
                    break;
                }
            }
        });
        Ok(Self {
            child,
            commands,
            frames,
        })
    }
}

#[derive(Debug)]
pub struct Broker {
    link: Connection,
    sources: Vec<(Output, Option<WindowElement>)>,
}
impl Broker {
    pub fn new(link: Connection) -> Self {
        Self {
            link,
            sources: vec![],
        }
    }

    pub fn exit_status(&mut self) -> Option<std::process::ExitStatus> {
        self.link.child.try_wait().ok().flatten()
    }

    pub fn tick<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        if let Some(c) = &state.capture.cast {
            if !state.space.outputs().any(|o| o == &c.output)
                || (c.live || c.pending) && c.last.elapsed() > Duration::from_secs(8)
                || c.window
                    .as_ref()
                    .is_some_and(|win| !state.task_windows().iter().any(|(w, _, _)| w == win))
            {
                state.capture.cancel_cast();
            }
        }
        while let Ok(op) = self.link.commands.try_recv() {
            match op {
                0 => {
                    state.capture.cast = None;
                    self.sources.clear();
                    let mut list = String::new();
                    for output in state.space.outputs().take(32) {
                        self.sources.push((output.clone(), None));
                        list.push_str(&format!("1{}\n", output.name().replace(['\n', '\r'], " ")));
                    }
                    if let Some(o) = state.space.outputs().next() {
                        for (w, _, _) in state.task_windows().into_iter().take(216) {
                            if let Some((app, title)) = w.task_labels() {
                                list.push_str(&format!(
                                    "2{}\n",
                                    format!("{app} — {title}")
                                        .replace(['\n', '\r'], " ")
                                        .chars()
                                        .take(140)
                                        .collect::<String>()
                                ));
                                self.sources.push((o.clone(), Some(w)));
                            }
                        }
                    }
                    let _ = self.link.frames.try_send(list.into_bytes());
                }
                255 => state.capture.cast = None,
                254 => {
                    if let Some(c) = &mut state.capture.cast {
                        c.live = true;
                        c.started = Instant::now();
                    }
                }
                253 => {
                    if let Some(c) = &mut state.capture.cast {
                        c.pending = true;
                    } else {
                        let _ = self.link.frames.try_send(vec![]);
                    }
                }
                n => {
                    if let Some((o, w)) = self.sources.get(n as usize - 1).filter(|_| {
                        state.capture.video.is_none()
                            && state.capture.source.is_none()
                            && state.capture.writer.is_none()
                            && state.capture.next.is_none()
                    }) {
                        state.capture.cast = Some(Cast {
                            output: o.clone(),
                            window: w.clone(),
                            frames: self.link.frames.clone(),
                            pending: true,
                            live: false,
                            started: Instant::now(),
                            last: Instant::now(),
                        });
                    } else {
                        let _ = self.link.frames.try_send(vec![]);
                    }
                }
            }
        }
    }
}
#[derive(Debug)]
pub struct Cast {
    pub output: Output,
    pub window: Option<WindowElement>,
    frames: SyncSender<Vec<u8>>,
    pub pending: bool,
    pub live: bool,
    pub started: Instant,
    last: Instant,
}
impl Cast {
    pub fn frame(&mut self, bytes: Vec<u8>) {
        self.pending = false;
        self.last = Instant::now();
        let _ = self.frames.try_send(bytes);
    }
}
impl Capture {
    pub fn cancel_cast(&mut self) {
        if let Some(c) = self.cast.take() {
            let _ = c.frames.try_send(vec![]);
        }
    }
}
