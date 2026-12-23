//! User-initiated capture of the output under the pointer. No global
//! screencopy protocol or general-purpose IPC screenshot endpoint is exposed.
use crate::{
    recording::Recording, render::render_output, shell::WindowElement, state::Backend, AnvilState,
};
use image::{codecs::png::PngEncoder, ExtendedColorType, ImageEncoder};
use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            damage::OutputDamageTracker, gles::GlesRenderbuffer, ExportMem, ImportAll, ImportMem,
            Offscreen,
        },
    },
    desktop::Space,
    output::Output,
    utils::{Rectangle, Transform},
};
use std::{
    env, fs,
    io::{self, Write},
    os::fd::OwnedFd,
    os::unix::fs::OpenOptionsExt,
    path::Path,
    process::{Command, Stdio},
    sync::mpsc::{self, Receiver, TryRecvError},
    sync::{Arc, Weak},
    time::{Duration, Instant, SystemTime, UNIX_EPOCH},
};
use tracing::warn;

#[path="cast.rs"]
pub mod cast;
#[derive(Debug, Default)]
pub struct Capture {
    next: Option<(Output, Instant)>,
    // A socket name means the user requested the interactive region picker.
    picker: Option<String>,
    writer: Option<Receiver<Outcome>>,
    result: Option<Outcome>,
    // The clipboard owns the PNG. A toast must not retain an extra full frame.
    copied: Option<(u64, Weak<Vec<u8>>)>,
    saving: Option<Receiver<Vec<u8>>>,
    source: Option<Source>,
    video: Option<Video>,
    cast: Option<cast::Cast>,
}

#[derive(Debug)]
struct Source {
    output: Output,
    transform: Transform,
    scale: f64,
    size: (i32, i32),
}

impl Source {
    fn valid(&self) -> bool {
        self.output.current_transform() == self.transform
            && self.output.current_scale().fractional_scale() == self.scale
            && self.output.current_mode().is_some_and(|m| {
                let size = self.transform.transform_size(m.size);
                (size.w, size.h) == self.size
            })
    }
}

#[derive(Debug)]
struct Video {
    source: Source,
    area: [u32; 4],
    encoder: Recording,
    started: Instant,
    due: Instant,
    last: Instant,
    stopped: Option<Instant>,
}

impl Video {
    fn stop(&mut self) {
        self.stopped.get_or_insert_with(Instant::now);
        self.encoder.stop();
    }

    fn pending(&self, output: &Output) -> bool {
        self.stopped.is_none() && &self.source.output == output && Instant::now() >= self.due
    }
}

#[derive(Debug)]
enum Outcome {
    Ready(Vec<u8>, u64, Vec<u8>),
    Text(Vec<u8>),
    Record([u32; 4]),
    Cancelled,
    Failed,
}

impl<B: Backend> AnvilState<B> {
    pub fn request_region(&mut self) {
        if self.capture.cast.is_some() || self.capture.video.is_some() {
            self.capture.stop_recording();
            return;
        }
        if let Some(socket) = self.socket_name.clone() {
            self.begin_capture(Some(socket));
        }
    }

    // Ownership stays with the seat until another application takes the clipboard.
    // No helper process needs to keep running after the selection is complete.
    pub fn publish_capture(&mut self) -> Option<Vec<u8>> {
        if let Some(rx) = &self.capture.saving {
            match rx.try_recv() {
                Err(TryRecvError::Empty) => (),
                result => {
                    self.capture.saving = None;
                    return Some(result.unwrap_or_else(|_| vec![b'X']));
                }
            }
        }
        if let Some(video) = &mut self.capture.video {
            if video.last.elapsed() > Duration::from_secs(2)
                || !video.source.valid()
                || !self.space.outputs().any(|o| o == &video.source.output)
            {
                video.stop();
            }
            if let Some(saved) = video.encoder.poll() {
                self.capture.video = None;
                return Some(vec![if saved { b'D' } else { b'E' }]);
            }
        }
        let outcome = self.capture.poll()?;
        let source = self.capture.source.take();
        match outcome {
            Outcome::Record(area) => {
                let Some(source) =
                    source.filter(|s| s.valid() && self.space.outputs().any(|o| o == &s.output))
                else {
                    return Some(vec![b'E']);
                };
                let Ok(encoder) = Recording::start(area[2], area[3]) else {
                    return Some(vec![b'E']);
                };
                let now = Instant::now();
                self.capture.video = Some(Video {
                    source,
                    area,
                    encoder,
                    started: now,
                    last: now,
                    stopped: None,
                    // Let Wayland retire the picker before reading live pixels.
                    due: now + Duration::from_millis(80),
                });
                None
            }
            Outcome::Failed => Some(vec![b'F']),
            Outcome::Cancelled => None,
            Outcome::Text(text) => {
                if crate::lock::active()
                    || !source.is_some_and(|s| s.valid() && self.space.outputs().any(|o| o == &s.output))
                {
                    return None;
                }
                self.capture.copied = None;
                smithay::wayland::selection::data_device::set_data_device_selection(
                    &self.display_handle,
                    &self.seat,
                    vec!["text/plain;charset=utf-8".into(), "text/plain".into()],
                    Some(Arc::new(text)),
                );
                None
            }
            Outcome::Ready(bytes, stamp, notice) => {
                let bytes = Arc::new(bytes);
                self.capture.copied = matches!(notice[0], b'C' | b'U').then(|| (stamp, Arc::downgrade(&bytes)));
                smithay::wayland::selection::data_device::set_data_device_selection(
                    &self.display_handle,
                    &self.seat,
                    vec!["image/png".into()],
                    Some(bytes),
                );
                Some(notice)
            }
        }
    }

    pub fn request_screenshot(&mut self) {
        self.begin_capture(None);
    }

    fn begin_capture(&mut self, picker: Option<String>) {
        if self.capture.next.is_some() || self.capture.writer.is_some() {
            return;
        }
        let output = self
            .space
            .output_under(self.pointer.current_location())
            .next()
            .or_else(|| self.space.outputs().next())
            .cloned();
        if let Some(output) = output {
            self.capture.picker = picker;
            self.capture.next = Some((output, Instant::now()));
        } else {
            self.capture.result = Some(Outcome::Failed);
        }
    }
}

impl Capture {
    // Only the private shell may request saving the exact region selected.
    // Copying a newer image invalidates the previous toast's action.
    pub(crate) fn save_copy(&mut self, stamp: u64) {
        if self.saving.is_some() {
            return;
        }
        let source = self.copied.as_ref()
            .filter(|(id, _)| *id == stamp)
            .and_then(|(_, data)| data.upgrade());
        let (tx, rx) = mpsc::channel();
        self.saving = Some(rx);
        let _ = std::thread::Builder::new().name("luma-save-snip".into()).spawn(move || {
            let packet = match source {
                Some(png) if save_to_pictures(&png, stamp) => {
                    let mut packet = vec![b'P'];
                    packet.extend(stamp.to_be_bytes());
                    packet
                }
                Some(_) => vec![b'X'],
                None => vec![b'Z'],
            };
            let _ = tx.send(packet);
        });
    }

    pub(crate) fn stop_recording(&mut self) {
        self.cancel_cast();
        if let Some(video) = &mut self.video {
            video.stop();
        }
        // Also drop authorization if the seat becomes inactive with the picker open.
        self.source = None;
    }

    pub(crate) fn busy_for_reload(&self) -> bool {
        self.next.is_some() || self.picker.is_some() || self.writer.is_some()
            || self.result.is_some() || self.saving.is_some() || self.source.is_some()
            || self.video.is_some() || self.cast.is_some()
    }

    pub(crate) fn status(&self) -> [u8; 6] {
        let mut status = [b'R', 0, 0, 0, 0, 0];
        if let Some(video) = &self.video {
            status[1] = if video.stopped.is_some() { 2 } else { 1 };
            let seconds = video
                .stopped
                .unwrap_or_else(Instant::now)
                .duration_since(video.started)
                .as_secs();
            status[2..].copy_from_slice(&(seconds as u32).to_be_bytes());
        }
        if let Some(c)=self.cast.as_ref().filter(|c|c.live){
            status[1]=3;
            status[2..].copy_from_slice(&(c.started.elapsed().as_secs() as u32).to_be_bytes());
        }
        status
    }

    pub fn pending_for(&self, output: &Output) -> bool {
        self.cast.as_ref().is_some_and(|c|c.pending && &c.output==output) || self.video.as_ref().is_some_and(|v| v.pending(output))
            || self.next.as_ref().is_some_and(|(o, _)| o == output)
    }

    fn poll(&mut self) -> Option<Outcome> {
        if self
            .next
            .as_ref()
            .is_some_and(|(_, at)| at.elapsed() > Duration::from_secs(3))
        {
            self.next = None;
            self.result = Some(Outcome::Failed);
        }
        if let Some(recv) = &self.writer {
            match recv.try_recv() {
                Err(TryRecvError::Empty) => (),
                res => {
                    self.result = Some(res.unwrap_or(Outcome::Failed));
                    self.writer = None;
                }
            }
        }
        self.result.take()
    }

    pub fn draw<R>(
        &mut self,
        output: &Output,
        space: &Space<WindowElement>,
        renderer: &mut R,
        preview: bool,
    ) where
        R: Offscreen<GlesRenderbuffer> + ExportMem + ImportAll + ImportMem + crate::render::GlassRenderer,
        R::TextureId: Clone + 'static,
    {
        if !self.pending_for(output) {
            return;
        }
        if let Some(c)=self.cast.as_mut().filter(|_|self.next.is_none()) {
            if let Some(win)=&c.window {
                let frame=crate::session::thumbnails::capture(renderer,win,0,(1920,1080)).unwrap_or_default();
                c.frame(frame);
                return;
            }
        }
        let still = self.next.as_ref().is_some_and(|(o, _)| o == output);
        if still {
            self.next = None;
            self.result = Some(Outcome::Failed);
        }
        let Some(mode) = output.current_mode() else {
            return;
        };
        let size = output.current_transform().transform_size(mode.size);
        let (w, h) = (size.w, size.h);
        if w <= 0 || h <= 0 || i64::from(w) * i64::from(h) > 40_000_000 {
            return;
        }
        let area = if still || self.cast.is_some() {
            [0, 0, w, h]
        } else {
            let video = self.video.as_mut().unwrap();
            if !video.source.valid() {
                video.stop();
                return;
            }
            let now = Instant::now();
            video.due = now + Duration::from_millis(50);
            video.area.map(|v| v as i32)
        };
        let [x, y, width, height] = area;
        // Render into a separate target. This keeps the monitor's damage,
        // frame callbacks and scan-out state untouched, even with overlays.
        let format = Fourcc::Abgr8888;
        let mut tracker = OutputDamageTracker::new(
            size,
            output.current_scale().fractional_scale(),
            Transform::Normal,
        );
        let mut read = || -> Result<Vec<u8>, String> {
            let buffer_size = (w, h).into();
            let mut target: GlesRenderbuffer = renderer
                .create_buffer(format, buffer_size)
                .map_err(|e| e.to_string())?;
            let mut fb = renderer.bind(&mut target).map_err(|e| e.to_string())?;
            render_output(
                output,
                space,
                [],
                renderer,
                &mut fb,
                &mut tracker,
                0,
                preview,
            )
            .map_err(|e| format!("{e:?}"))?;
            let map = renderer
                .copy_framebuffer(
                    &fb,
                    Rectangle::new((x, y).into(), (width, height).into()),
                    format,
                )
                .map_err(|e| e.to_string())?;
            renderer
                .map_texture(&map)
                .map(|p| p.to_vec())
                .map_err(|e| e.to_string())
        };
        let pixels = match read() {
            Ok(p) if p.len() == (width * height * 4) as usize => p,
            Ok(_) => return,
            Err(e) => {
                warn!("Could not capture screen: {e}");
                return;
            }
        };
        if let Some(c)=self.cast.as_mut().filter(|_|!still) {
            let mut frame=vec![b'V',0,0,0,0];
            frame.extend((w as u16).to_be_bytes());
            frame.extend((h as u16).to_be_bytes());
            frame.extend_from_slice(&pixels);
            c.frame(frame);
            return;
        }
        if !still {
            let video = self.video.as_mut().unwrap();
            video.last = Instant::now();
            video.encoder.frame(pixels);
            return;
        }
        let picker = self.picker.take();
        self.source = picker.as_ref().map(|_| Source {
            output: output.clone(),
            transform: output.current_transform(),
            scale: output.current_scale().fractional_scale(),
            size: (w, h),
        });
        let name = output.name();
        let (tx, rx) = mpsc::channel();
        if std::thread::Builder::new()
            .name("luma-capture".into())
            .spawn(move || {
                let result =
                    prepare(picker, name, pixels, w as u32, h as u32).unwrap_or_else(|e| {
                        warn!("Screenshot failed: {e}");
                        Outcome::Failed
                    });
                let _ = tx.send(result);
            })
            .is_ok()
        {
            self.writer = Some(rx);
            self.result = None;
        }
    }
}

fn prepare(
    picker: Option<String>,
    name: String,
    mut pixels: Vec<u8>,
    w: u32,
    h: u32,
) -> Result<Outcome, Box<dyn std::error::Error>> {
    let save_full = picker.is_none();
    let (width, height) = if let Some(socket) = picker {
        // Hand the frozen frame to the bundled layer via a private pipe. The full
        // desktop is never persisted or published during a region capture.
        let picker_path = env::current_exe()?.with_file_name("luma-desktop");
        let mut child = Command::new(&picker_path)
            .env_remove("DISPLAY")
            .env_remove("QT_WAYLAND_SHELL_INTEGRATION")
            .env_remove("LUMA_CONTROL")
            .env("WAYLAND_DISPLAY", socket)
            .env("QT_QPA_PLATFORM", "wayland")
            .arg("--snip")
            .arg(w.to_string())
            .arg(h.to_string())
            .arg(name)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .spawn()
            .map_err(|e| format!("Cannot launch Snip at {}: {e}", picker_path.display()))?;
        let sent = child.stdin.take().unwrap().write_all(&pixels);
        if sent.is_err() {
            let _ = child.kill();
        }
        let reply = child.wait_with_output()?;
        sent?;
        if !reply.status.success() {
            return Err("Region picker unavailable".into());
        }
        let response = std::str::from_utf8(&reply.stdout)?;
        if let Some(text) = response.strip_prefix("text ") {
            return lens_text(text).ok_or_else(|| "Invalid Lens text".into());
        }
        let response = response.trim();
        if response.is_empty() {
            return Ok(Outcome::Cancelled);
        }
        if let Some(region) = response.strip_prefix("video ") {
            let area = rectangle(w, h, region)
                .filter(|area| area[2] >= 2 && area[3] >= 2)
                .ok_or("Invalid recording rectangle")?;
            return Ok(Outcome::Record(area));
        }
        crop(&mut pixels, w, h, response).ok_or("Invalid capture rectangle")?
    } else {
        (w, h)
    };
    let mut png = Vec::new();
    PngEncoder::new(&mut png).write_image(&pixels, width, height, ExtendedColorType::Rgba8)?;
    let stamp = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_millis() as u64;
    let saved = save_full && save_to_pictures(&png, stamp);
    let status = if saved { b'S' } else if save_full { b'U' } else { b'C' };
    let notice = capture_notice(status, stamp, &pixels, width, height);
    Ok(Outcome::Ready(png, stamp, notice))
}

// Preserve line breaks and the user's edits. Lens never encodes or saves a PNG.
fn lens_text(text: &str) -> Option<Outcome> {
    if text.len() > 1024 * 1024 || text.contains('\0') || text.trim().is_empty() {
        return None;
    }
    Some(Outcome::Text(text.as_bytes().to_vec()))
}

// Datagram sent only to the desktop process: tag, file timestamp, preview
// dimensions and RGB bytes. Build the preview here on the encoder thread
// after cropping, never from the user's clipboard or a directory scan.
fn capture_notice(tag: u8, stamp: u64, pixels: &[u8], w: u32, h: u32) -> Vec<u8> {
    let factor = (240.0 / f64::from(w)).min(135.0 / f64::from(h)).min(1.0);
    let width = ((f64::from(w) * factor).round() as u16).max(1);
    let height = ((f64::from(h) * factor).round() as u16).max(1);
    let mut packet = Vec::with_capacity(13 + usize::from(width) * usize::from(height) * 3);
    packet.push(tag);
    packet.extend(stamp.to_be_bytes());
    packet.extend(width.to_be_bytes());
    packet.extend(height.to_be_bytes());
    let Some(frame) = image::ImageBuffer::<image::Rgba<u8>, _>::from_raw(w, h, pixels) else {
        return packet;
    };
    let small = image::imageops::thumbnail(&frame, width.into(), height.into());
    for pixel in small.pixels() {
        packet.extend_from_slice(&pixel.0[..3]);
    }
    packet
}

fn save_to_pictures(png: &[u8], stamp: u64) -> bool {
    env::var_os("HOME").is_some_and(|home| {
        save(&Path::new(&home).join("Pictures/Screenshots"), png, stamp)
            .map_err(|e| warn!("Could not save screenshot: {e}"))
            .is_ok()
    })
}

// The source dimensions have already passed the 40 megapixel limit in draw().
fn rectangle(w: u32, h: u32, response: &str) -> Option<[u32; 4]> {
    let mut fields = response.split_whitespace();
    let [x, y, width, height] = [(); 4].map(|_| fields.next().and_then(|s| s.parse::<u32>().ok()));
    let (x, y, width, height) = (x?, y?, width?, height?);
    if fields.next().is_some()
        || width == 0
        || height == 0
        || x.checked_add(width)? > w
        || y.checked_add(height)? > h
    {
        return None;
    }
    Some([x, y, width, height])
}

fn crop(pixels: &mut Vec<u8>, w: u32, h: u32, response: &str) -> Option<(u32, u32)> {
    let [x, y, width, height] = rectangle(w, h, response)?;
    if pixels.len() as u64 != u64::from(w) * u64::from(h) * 4 {
        return None;
    }
    let stride = (width * 4) as usize;
    for row in 0..height {
        let src = ((w * (y + row) + x) * 4) as usize;
        pixels.copy_within(src..src + stride, row as usize * stride);
    }
    pixels.truncate(height as usize * stride);
    Some((width, height))
}

fn save(dir: &Path, png: &[u8], timestamp: u64) -> Result<(), Box<dyn std::error::Error>> {
    fs::create_dir_all(dir)?;
    let path = dir.join(format!("Screenshot-{timestamp}.png"));
    let mut file = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(&path)?;
    if let Err(err) = file.write_all(png) {
        let _ = fs::remove_file(path);
        return Err(err.into());
    }
    Ok(())
}

/// A client may read slowly, request the same image many times or give us a
/// nonblocking pipe. Never wait for a paste on the compositor thread.
pub(crate) fn send_clipboard(fd: OwnedFd, bytes: Arc<Vec<u8>>) {
    use smithay::reexports::rustix::{
        event::{poll, PollFd, PollFlags, Timespec},
        fs::{fcntl_getfl, fcntl_setfl, OFlags},
    };
    let _ = std::thread::Builder::new()
        .name("luma-paste".into())
        .spawn(move || {
            let mut out = fs::File::from(fd);
            let Ok(flags) = fcntl_getfl(&out) else { return };
            if fcntl_setfl(&out, flags | OFlags::NONBLOCK).is_err() {
                return;
            }
            let timeout = Timespec {
                tv_sec: 10,
                tv_nsec: 0,
            };
            let mut data = &bytes[..];
            while !data.is_empty() {
                match out.write(data) {
                    Ok(0) => break,
                    Ok(n) => data = &data[n..],
                    Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                    Err(e) if e.kind() == io::ErrorKind::WouldBlock => {
                        let mut fds = [PollFd::new(&out, PollFlags::OUT)];
                        if !matches!(poll(&mut fds, Some(&timeout)), Ok(1)) {
                            break;
                        }
                    }
                    Err(_) => break,
                }
            }
        });
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn region_coordinates_are_validated_before_copying() {
        let mut frame = (0..48).collect::<Vec<u8>>();
        for invalid in [
            "",
            "2 1 3 2",
            "-1 0 1 1",
            "0 0 0 1",
            "1 0 4294967295 1",
            "0 0 1 1 1",
        ] {
            assert_eq!(crop(&mut frame, 4, 3, invalid), None);
        }
        assert_eq!(crop(&mut frame, 4, 3, "1 1 2 2"), Some((2, 2)));
        assert_eq!(frame, (20..28).chain(36..44).collect::<Vec<u8>>());
    }

    #[test]
    fn notice_contains_only_the_selected_pixels() {
        let mut frame = (0..48).collect::<Vec<u8>>();
        let (w, h) = crop(&mut frame, 4, 3, "1 1 2 2").unwrap();
        let packet = capture_notice(b'C', 123, &frame, w, h);
        assert_eq!(&packet[..1], b"C");
        assert_eq!(&packet[1..9], &123u64.to_be_bytes());
        assert_eq!(&packet[9..13], &[0,2,0,2]);
        assert_eq!(&packet[13..], &[20,21,22,24,25,26,36,37,38,40,41,42]);
        let wide = capture_notice(b'S', 8, &vec![255; 1920*1080*4], 1920, 1080);
        assert_eq!(wide.len(), 13 + 240*135*3);
        assert_eq!(&wide[9..13], &[0,240,0,135]);
    }

    #[test]
    fn stale_toast_cannot_save_a_new_capture() {
        let current = Arc::new(vec![8; 128]);
        let mut capture = Capture::default();
        capture.copied = Some((2, Arc::downgrade(&current)));
        capture.save_copy(1);
        assert_eq!(capture.saving.take().unwrap().recv().unwrap(), b"Z");
        drop(current);
        capture.save_copy(2);
        assert_eq!(capture.saving.take().unwrap().recv().unwrap(), b"Z");
    }

    #[test]
    fn lens_copy_preserves_edits_and_rejects_invalid_payloads() {
        let text = "  متن فارسی\nEnglish text\n";
        assert!(matches!(lens_text(text), Some(Outcome::Text(bytes)) if bytes == text.as_bytes()));
        assert!(lens_text(" \n").is_none());
        assert!(lens_text("part\0two").is_none());
        assert!(lens_text(&"a".repeat(1024 * 1024 + 1)).is_none());
    }

    #[test]
    fn clipboard_can_serve_repeated_large_requests() {
        use std::io::Read;
        let image = Arc::new(vec![27; 1024 * 1024]);
        for _ in 0..2 {
            let (rx, tx) = smithay::reexports::rustix::pipe::pipe().unwrap();
            send_clipboard(tx, image.clone());
            let mut received = Vec::new();
            fs::File::from(rx).read_to_end(&mut received).unwrap();
            assert_eq!(&received, &*image);
        }
    }
}
