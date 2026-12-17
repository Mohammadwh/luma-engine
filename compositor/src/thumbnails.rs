//! On-demand taskbar thumbnails. The shell alone inherits one end of an
//! unnamed datagram socket. No paths, screen captures or shared image files.
use crate::{shell::WindowElement, state::Backend, AnvilState};
use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            element::{
                surface::{render_elements_from_surface_tree, WaylandSurfaceRenderElement},
                Kind, RenderElement,
            },
            gles::GlesRenderbuffer,
            utils::draw_render_elements,
            ExportMem, Frame, ImportAll, Offscreen,
        },
    },
    reexports::rustix::{
        io::{fcntl_setfd, FdFlags},
        net::sockopt::{set_socket_send_buffer_size, socket_send_buffer_size},
    },
    utils::{IsAlive, Logical, Physical, Point, Rectangle, Size, Transform},
};
use std::{
    collections::VecDeque,
    io,
    os::{
        fd::AsRawFd,
        unix::{net::UnixDatagram, process::CommandExt},
    },
    process::Command,
};

const MAX_PENDING: usize = 8;
type Bounds = (i32, i32);
const LEGACY: Bounds = (208, 128);
const MAX: Bounds = (640, 400);
const SEND_BUFFER: usize = 9 + 4 * MAX.0 as usize * MAX.1 as usize + 4096;

fn dimensions(message: &[u8], channel: &UnixDatagram) -> Option<Bounds> {
    if message.is_empty() {
        return Some(LEGACY);
    }
    let [a, b, c, d] = *message else {
        return None;
    };
    let width = i32::from(u16::from_be_bytes([a, b]));
    let height = i32::from(u16::from_be_bytes([c, d]));
    if !(1..=MAX.0).contains(&width) || !(1..=MAX.1).contains(&height) {
        return None;
    }
    // AF_UNIX datagrams are bounded by the sender's SO_SNDBUF. Linux may
    // silently clamp the requested buffer, so check the effective value.
    let needed = 9 + (4 * width * height) as usize + 4096;
    Some(if socket_send_buffer_size(channel).unwrap_or(0) >= needed {
        (width, height)
    } else {
        LEGACY
    })
}

#[derive(Default, Debug)]
pub(crate) struct Thumbnails {
    channel: Option<UnixDatagram>,
    pending: VecDeque<(u32, Bounds)>,
}

impl Thumbnails {
    pub(super) fn attach(&mut self, command: &mut Command) -> io::Result<()> {
        let (server, shell) = UnixDatagram::pair()?;
        server.set_nonblocking(true)?;
        let _ = set_socket_send_buffer_size(&server, SEND_BUFFER);
        shell.set_nonblocking(true)?;
        if shell.as_raw_fd() < 3 {
            return Err(io::ErrorKind::InvalidInput.into());
        }
        command.env("LUMA_PREVIEW_FD", shell.as_raw_fd().to_string());
        // SAFETY: the child only makes the async-signal-safe fcntl syscall.
        // Keep CLOEXEC set in the parent so concurrent spawns can't inherit it.
        unsafe {
            command.pre_exec(move || fcntl_setfd(&shell, FdFlags::empty()).map_err(Into::into));
        }
        self.channel = Some(server);
        Ok(())
    }

    fn next(&mut self) -> Option<(u32, Bounds)> {
        let channel = self.channel.as_ref()?;
        // One extra byte distinguishes an oversized packet from a valid one.
        let mut message = [0u8; 10];
        for _ in 0..32 {
            let Ok(n) = channel.recv(&mut message) else {
                break;
            };
            match &message[..n] {
                b"C" => self.pending.clear(),
                [b'V', a, b, c, d, tail @ ..] => {
                    let id = u32::from_be_bytes([*a, *b, *c, *d]);
                    if id != 0
                        && self.pending.len() < MAX_PENDING
                        && !self.pending.iter().any(|p| p.0 == id)
                    {
                        if let Some(bounds) = dimensions(tail, channel) {
                            self.pending.push_back((id, bounds));
                        }
                    }
                }
                _ => (),
            }
        }
        self.pending.pop_front()
    }

    pub(crate) fn draw<R>(&self, request: Request, renderer: &mut R)
    where
        R: Offscreen<GlesRenderbuffer> + ExportMem + ImportAll,
        R::TextureId: Clone + 'static,
    {
        let Some(channel) = self.channel.as_ref() else {
            return;
        };
        let bytes = request
            .window
            .as_ref()
            .and_then(|w| capture(renderer, w, request.id, request.bounds));
        // An unavailable image has zero dimensions. Drop stale frames under
        // backpressure; the shell retries only while its preview is visible.
        let _ = channel.send(bytes.as_deref().unwrap_or(&header(request.id, 0, 0)));
    }
}

pub(crate) struct Request {
    id: u32,
    window: Option<WindowElement>,
    bounds: Bounds,
}

impl<B: Backend> AnvilState<B> {
    pub(crate) fn next_thumbnail(&mut self) -> Option<Request> {
        let (id, bounds) = self.thumbnails.next()?;
        // Resolve IDs at draw time, never at enqueue time. This excludes closed
        // tasks and other desktops, and doesn't restore minimized clients.
        let window = self
            .task_windows()
            .into_iter()
            .find(|(w, _, _)| super::tasks::id(w) == id)
            .map(|(w, _, _)| w);
        Some(Request { id, window, bounds })
    }
}

fn header(id: u32, width: u16, height: u16) -> [u8; 9] {
    let mut bytes = [b'V'; 9];
    bytes[1..5].copy_from_slice(&id.to_be_bytes());
    bytes[5..7].copy_from_slice(&width.to_be_bytes());
    bytes[7..9].copy_from_slice(&height.to_be_bytes());
    bytes
}

fn fit(size: Size<i32, Logical>, bounds: Bounds) -> Option<(Size<i32, Physical>, f64)> {
    if size.is_empty() || size.w > 32768 || size.h > 32768 {
        return None;
    }
    let scale = (bounds.0 as f64 / size.w as f64)
        .min(bounds.1 as f64 / size.h as f64)
        .min(1.);
    let pixels: Size<i32, Physical> = size.to_physical_precise_round(scale);
    (!pixels.is_empty()).then_some((pixels, scale))
}

// Use only this client's retained surface tree, including subsurfaces. A
// separate, cleared renderbuffer excludes overlays, other clients and popups,
// and doesn't affect output damage, frame callbacks, focus or scan-out state.
pub(crate) fn capture<R>(renderer: &mut R, window: &WindowElement, id: u32, bounds: Bounds) -> Option<Vec<u8>>
where
    R: Offscreen<GlesRenderbuffer> + ExportMem + ImportAll,
    R::TextureId: Clone + 'static,
{
    let surface = window.wl_surface()?;
    if !window.alive() || !surface.alive() {
        return None;
    }
    let geometry = window.0.geometry();
    let (size, scale) = fit(geometry.size, bounds)?;
    let offset = (geometry.loc.x.checked_neg()?, geometry.loc.y.checked_neg()?);
    let origin = Point::<i32, Logical>::from(offset);
    let elements: Vec<WaylandSurfaceRenderElement<R>> = render_elements_from_surface_tree(
        renderer,
        &surface,
        origin.to_physical_precise_round::<_, i32>(scale),
        scale,
        1.,
        Kind::Unspecified,
    );
    if elements.is_empty() || elements.len() > 256 {
        return None;
    }
    render(renderer, id, size, scale, &elements)
}

fn render<R, E>(
    renderer: &mut R,
    id: u32,
    size: Size<i32, Physical>,
    scale: f64,
    elements: &[E],
) -> Option<Vec<u8>>
where
    R: Offscreen<GlesRenderbuffer> + ExportMem,
    R::TextureId: 'static,
    E: RenderElement<R>,
{
    let format = Fourcc::Abgr8888;
    let buffer_size = (size.w, size.h).into();
    let mut target: GlesRenderbuffer = renderer.create_buffer(format, buffer_size).ok()?;
    let mut fb = renderer.bind(&mut target).ok()?;
    {
        let mut frame = renderer.render(&mut fb, size, Transform::Normal).ok()?;
        let damage = [Rectangle::from_size(size)];
        frame.clear([0.; 4].into(), &damage).ok()?;
        draw_render_elements::<R, _, _>(&mut frame, scale, elements, &damage).ok()??;
        let _ = frame.finish().ok()?;
    }
    let mapping = renderer
        .copy_framebuffer(&fb, Rectangle::from_size(buffer_size), format)
        .ok()?;
    let rgba = renderer.map_texture(&mapping).ok()?;
    if rgba.len() != (size.w * size.h * 4) as usize {
        return None;
    }
    // GLES ABGR8888 maps to packed premultiplied RGBA, exactly Qt's
    // Format_RGBA8888_Premultiplied. No image encoder on the compositor loop.
    let mut bytes = Vec::with_capacity(9 + rgba.len());
    bytes.extend_from_slice(&header(id, size.w as u16, size.h as u16));
    bytes.extend_from_slice(rgba);
    Some(bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn preserve_aspect_ratio_without_reading_full_resolution() {
        for (size, expected) in [
            ((1920, 1080), (208, 117)),
            ((960, 1280), (96, 128)),
            ((416, 256), (208, 128)),
            ((16, 16), (16, 16)),
        ] {
            let (pixels, _) = fit(size.into(), LEGACY).unwrap();
            assert_eq!(pixels, expected.into());
            assert!(9 + 4 * pixels.w * pixels.h <= 106505);
        }
        assert!(fit((0, 200).into(), LEGACY).is_none());
        assert!(fit((90000, 90000).into(), LEGACY).is_none());
    }

    #[test]
    #[ignore = "requires a surfaceless EGL display (Mesa llvmpipe works)"]
    fn offscreen_rgba_is_top_down_and_cleared() {
        use smithay::backend::{
            egl::{native::EGLSurfacelessDisplay, EGLContext, EGLDisplay},
            renderer::{
                element::solid::{SolidColorBuffer, SolidColorRenderElement},
                gles::GlesRenderer,
            },
        };
        // SAFETY: only Smithay owns this display and this freshly-created
        // context is used exclusively by the test thread.
        let display = unsafe { EGLDisplay::new(EGLSurfacelessDisplay) }.unwrap();
        let context = EGLContext::new(&display).unwrap();
        let mut renderer = unsafe { GlesRenderer::new(context) }.unwrap();
        let (size, scale) = fit((832, 512).into(), LEGACY).unwrap();
        let band = |y, color: [f32; 4]| {
            SolidColorRenderElement::from_buffer(
                &SolidColorBuffer::new((832, 128), color),
                (0, y),
                scale,
                1.,
                Kind::Unspecified,
            )
        };
        let elements = [band(0, [1., 0., 0., 1.]), band(96, [0., 0., 1., 1.])];
        let bytes = render(&mut renderer, 123, size, scale, &elements).unwrap();
        assert_eq!(bytes.len(), 9 + 208 * 128 * 4);
        assert_eq!(bytes[..9], header(123, 208, 128));
        let sample = |row: usize| {
            let start = 9 + (row * 208 + 104) * 4;
            &bytes[start..start + 4]
        };
        assert_eq!(sample(10), [255, 0, 0, 255]);
        assert_eq!(sample(64), [0, 0, 0, 0]);
        assert_eq!(sample(118), [0, 0, 255, 255]);
    }

    #[test]
    fn size_requests_respect_socket_and_geometry() {
        let (server, shell) = UnixDatagram::pair().unwrap();
        server.set_nonblocking(true).unwrap();
        let _ = set_socket_send_buffer_size(&server, SEND_BUFFER);
        let fits = socket_send_buffer_size(&server).unwrap() >= SEND_BUFFER;
        let mut previews = Thumbnails {
            channel: Some(server),
            pending: VecDeque::new(),
        };
        for (id, width, height) in [(1, 0, 400), (2, 641, 400), (3, 640, 401), (4, 640, 400)] {
            shell.send(&header(id, width, height)).unwrap();
        }
        assert_eq!(previews.next(), Some((4, if fits { MAX } else { LEGACY })));
        assert_eq!(fit((1920, 1080).into(), MAX).unwrap().0, (640, 360).into());
        let server = previews.channel.as_ref().unwrap();
        if fits {
            let payload = vec![0; 9 + 640 * 400 * 4];
            server.send(&payload).unwrap();
            assert_eq!(
                shell.recv(&mut vec![0; payload.len()]).unwrap(),
                payload.len()
            );
        }
        set_socket_send_buffer_size(server, 120000).unwrap();
        shell.send(&header(5, 640, 400)).unwrap();
        assert_eq!(previews.next(), Some((5, LEGACY)));
    }

    #[test]
    fn requests_are_private_bounded_and_cancellable() {
        let (server, shell) = UnixDatagram::pair().unwrap();
        server.set_nonblocking(true).unwrap();
        let mut previews = Thumbnails {
            channel: Some(server),
            pending: VecDeque::new(),
        };
        for msg in [
            b"V".as_slice(),
            b"V\0\0\0\0",
            b"V\0\0\0\x01x",
            b"X\0\0\0\x01",
        ] {
            shell.send(msg).unwrap();
        }
        assert_eq!(previews.next(), None);
        for id in [3, 3, 2, 1, 4, 5, 6, 7, 8, 9] {
            shell.send(&[b'V', 0, 0, 0, id]).unwrap();
        }
        assert_eq!(previews.next(), Some((3, LEGACY)));
        assert_eq!(previews.pending.len(), MAX_PENDING - 1);
        assert_eq!(previews.next(), Some((2, LEGACY)));
        shell.send(b"C").unwrap();
        shell.send(b"V\x01\x02\x03\x04").unwrap();
        assert_eq!(previews.next(), Some((0x01020304, LEGACY)));
        assert_eq!(previews.next(), None);
        assert_eq!(
            header(0x01020304, 208, 117),
            [b'V', 1, 2, 3, 4, 0, 208, 0, 117]
        );
    }
}
