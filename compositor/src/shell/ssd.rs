use smithay::{
    backend::renderer::{
        element::{
            solid::{SolidColorBuffer, SolidColorRenderElement},
            AsRenderElements, Kind,
        },
        Renderer,
    },
    desktop::WindowSurface,
    input::{
        pointer::{CursorIcon, CursorImageStatus},
        Seat,
    },
    reexports::wayland_protocols::xdg::shell::server::xdg_toplevel,
    utils::{IsAlive, Logical, Physical, Point, Scale, Serial, Size},
    wayland::{
        compositor::with_states,
        shell::xdg::{SurfaceCachedState, XdgShellHandler},
    },
};
use std::{
    cell::{RefCell, RefMut},
    time::{Duration, Instant},
};

use super::{ResizeEdge, WindowElement};
use crate::{state::Backend, AnvilState};

pub const HEADER_BAR_HEIGHT: i32 = 32;
const BUTTON_WIDTH: i32 = 46;
const MIN_BUTTON: i32 = 20;
const DRAG_MARGIN: i32 = 12;

type Color = [f32; 4];
const PANEL: Color = [0.110, 0.106, 0.192, 1.0];
const INK: Color = [0.957, 0.949, 1.0, 1.0];
const HOVER: Color = [0.222, 0.204, 0.344, 1.0];
const PRESSED: Color = [0.310, 0.267, 0.450, 1.0];
const CLOSE_HOVER: Color = [0.769, 0.169, 0.110, 1.0];
const CLOSE_PRESSED: Color = [0.635, 0.145, 0.102, 1.0];

#[derive(Default)]
pub struct WindowState {
    pub is_ssd: bool,
    pub header_bar: HeaderBar,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Control {
    Close,
    Maximize,
    Minimize,
    Drag,
}

// Layout and input share half-open logical bounds. Compress the buttons before
// dropping any, and leave a drag target even on very narrow utility windows.
fn buttons(width: i32) -> impl Iterator<Item = (Control, i32, i32)> {
    let available = (width.max(0) - DRAG_MARGIN).max(0);
    let count = (available / MIN_BUTTON).min(3);
    let step = (available / count.max(1)).min(BUTTON_WIDTH);
    [Control::Close, Control::Maximize, Control::Minimize]
        .into_iter()
        .take(count as usize)
        .enumerate()
        .map(move |(i, control)| {
            let right = width - step * i as i32;
            (control, right - step, right)
        })
}

pub(super) fn in_header(width: i32, p: Point<f64, Logical>) -> bool {
    (0.0..width as f64).contains(&p.x) && (0.0..HEADER_BAR_HEIGHT as f64).contains(&p.y)
}

// Let the pointer land just outside the frame without covering a full column
// of text inside the terminal. Dimensions here are logical pixels.
pub(super) const OUTER_GRIP: i32 = 4;
fn grip(size: Size<i32, Logical>, p: Point<f64, Logical>) -> ResizeEdge {
    let (w, h) = (size.w as f64, size.h as f64);
    let outer = OUTER_GRIP as f64;
    if size.is_empty() || !(-outer..w + outer).contains(&p.x) || !(-outer..h + outer).contains(&p.y)
    {
        return ResizeEdge::NONE;
    }
    let dx = p.x.min(w - p.x);
    let dy = p.y.min(h - p.y);
    let mut edge = ResizeEdge::NONE;
    // Wider corners make the diagonal gesture easy to pick up.
    let corner = dx < 10.0 && dy < 10.0;
    if dx < 4.0 || corner {
        edge |= if p.x < w * 0.5 {
            ResizeEdge::LEFT
        } else {
            ResizeEdge::RIGHT
        };
    }
    if dy < 4.0 || corner {
        edge |= if p.y < h * 0.5 {
            ResizeEdge::TOP
        } else {
            ResizeEdge::BOTTOM
        };
    }
    edge
}

pub(super) fn resize_cursor(edge: ResizeEdge) -> CursorImageStatus {
    CursorImageStatus::Named(match edge {
        ResizeEdge::TOP => CursorIcon::NResize,
        ResizeEdge::TOP_RIGHT => CursorIcon::NeResize,
        ResizeEdge::RIGHT => CursorIcon::EResize,
        ResizeEdge::BOTTOM_RIGHT => CursorIcon::SeResize,
        ResizeEdge::BOTTOM => CursorIcon::SResize,
        ResizeEdge::BOTTOM_LEFT => CursorIcon::SwResize,
        ResizeEdge::LEFT => CursorIcon::WResize,
        ResizeEdge::TOP_LEFT => CursorIcon::NwResize,
        _ => CursorIcon::Default,
    })
}

#[derive(Debug, PartialEq)]
struct Appearance {
    width: i32,
    maximized: bool,
    hover: Option<Control>,
    pressed: bool,
    scale: Scale<f64>,
}

#[derive(Default)]
pub struct HeaderBar {
    pointer_loc: Option<Point<f64, Logical>>,
    pressed: Option<Control>,
    caption_click: Option<(Instant, Point<f64, Logical>)>,
    cached: Option<Appearance>,
    parts: Vec<(Point<i32, Physical>, SolidColorBuffer)>,
}

impl HeaderBar {
    pub fn pointer_enter(&mut self, loc: Point<f64, Logical>) {
        self.pointer_loc = Some(loc);
    }

    pub fn pointer_leave(&mut self) {
        self.pointer_loc = None;
        self.pressed = None;
    }

    fn target(&self, width: i32) -> Option<Control> {
        let p = self.pointer_loc.filter(|p| in_header(width, *p))?;
        Some(
            buttons(width)
                .find(|(_, left, right)| (*left as f64..*right as f64).contains(&p.x))
                .map_or(Control::Drag, |(control, _, _)| control),
        )
    }

    // Begin moving on press, but only activate a button on release over the same button.
    fn input(&mut self, width: i32, down: bool) -> Option<Control> {
        let hit = self.target(width);
        if down {
            self.pressed = hit.filter(|&c| c != Control::Drag);
            let previous = self.caption_click.take();
            if hit != Some(Control::Drag) {
                return None;
            }
            let point = self.pointer_loc?;
            if previous.is_some_and(|(at, last)| {
                let delta = point - last;
                at.elapsed() <= Duration::from_millis(400) && delta.x.abs().max(delta.y.abs()) < 5.0
            }) {
                return Some(Control::Maximize);
            }
            self.caption_click = Some((Instant::now(), point));
            Some(Control::Drag)
        } else {
            self.pressed.take().filter(|&c| Some(c) == hit)
        }
    }

    pub(super) fn cancel_click(&mut self) {
        self.caption_click = None;
    }

    fn rect(&mut self, x: i32, y: i32, w: i32, h: i32, color: Color) {
        if w > 0 && h > 0 {
            let mut buffer = SolidColorBuffer::default();
            buffer.update((w, h), color);
            self.parts.push(((x, y).into(), buffer));
        }
    }

    fn outline(&mut self, x: i32, y: i32, size: i32, pen: i32) {
        self.rect(x, y, size, pen, INK);
        self.rect(x, y + size - pen, size, pen, INK);
        self.rect(x, y + pen, pen, size - 2 * pen, INK);
        self.rect(x + size - pen, y + pen, pen, size - 2 * pen, INK);
    }

    pub fn redraw(&mut self, width: i32, maximized: bool, scale: Scale<f64>) {
        let hover = self.target(width).filter(|&c| c != Control::Drag);
        let pressed = hover.is_some() && hover == self.pressed;
        let look = Appearance {
            width,
            maximized,
            hover,
            pressed,
            scale,
        };
        // Keep the same buffer IDs between updates so the damage tracker can skip unchanged bars.
        if self.cached.as_ref() == Some(&look) {
            return;
        }
        self.cached = Some(look);
        self.parts.clear();
        let px = |x: i32| (x as f64 * scale.x).round() as i32;
        let height = (HEADER_BAR_HEIGHT as f64 * scale.y).round() as i32;
        let unit = scale.x.min(scale.y);
        let pen = (1.25 * unit).round().max(1.0) as i32;
        // Smithay renders front to back. Build the glyphs on the physical pixel grid,
        // then add their hover fills and finally the dark Eclipse background.
        for (control, left, right) in buttons(width) {
            let left = px(left);
            let span = px(right) - left;
            let size = ((12.0 * unit).round() as i32).min(span).min(height);
            if size < 4 {
                continue;
            }
            let x = left + (span - size) / 2;
            let y = (height - size) / 2;
            match control {
                Control::Minimize => self.rect(x, y + size / 2, size, pen, INK),
                Control::Maximize if maximized => {
                    let offset = size / 4;
                    let edge = size - offset;
                    self.outline(x, y + offset, edge, pen);
                    // Draw only the visible part of the rear window.
                    self.rect(x + offset, y, edge, pen, INK);
                    self.rect(x + offset, y + pen, pen, offset - pen, INK);
                    self.rect(x + size - pen, y + pen, pen, edge - pen, INK);
                    self.rect(x + edge, y + edge - pen, offset - pen, pen, INK);
                }
                Control::Maximize => self.outline(x, y, size, pen),
                Control::Close => {
                    let stroke = (1.9 * unit).round().max(1.0) as i32;
                    for row in 0..size {
                        let dx = row * (size - stroke) / (size - 1);
                        self.rect(x + dx, y + row, stroke, 1, INK);
                        self.rect(x + size - stroke - dx, y + row, stroke, 1, INK);
                    }
                }
                Control::Drag => unreachable!(),
            }
            if Some(control) == hover {
                let color = match (control, pressed) {
                    (Control::Close, true) => CLOSE_PRESSED,
                    (Control::Close, false) => CLOSE_HOVER,
                    (_, true) => PRESSED,
                    (_, false) => HOVER,
                };
                self.rect(left, 0, span, height, color);
            }
        }
        self.rect(0, 0, px(width), height, PANEL);
    }
}

impl<R: Renderer> AsRenderElements<R> for HeaderBar {
    type RenderElement = SolidColorRenderElement;

    fn render_elements<C: From<Self::RenderElement>>(
        &self,
        _renderer: &mut R,
        location: Point<i32, Physical>,
        _scale: Scale<f64>,
        alpha: f32,
    ) -> Vec<C> {
        self.parts
            .iter()
            .map(|(offset, buffer)| {
                SolidColorRenderElement::from_buffer(
                    buffer,
                    location + *offset,
                    Scale::from(1.0),
                    alpha,
                    Kind::Unspecified,
                )
                .into()
            })
            .collect()
    }
}

impl WindowElement {
    pub fn decoration_state(&self) -> RefMut<'_, WindowState> {
        self.user_data()
            .insert_if_missing(|| RefCell::new(WindowState::default()));
        self.user_data()
            .get::<RefCell<WindowState>>()
            .unwrap()
            .borrow_mut()
    }

    pub fn set_ssd(&self, ssd: bool) {
        let mut state = self.decoration_state();
        if !ssd {
            state.header_bar.pointer_leave();
        }
        state.is_ssd = ssd;
    }

    pub(crate) fn maximized(&self) -> bool {
        match self.0.underlying_surface() {
            WindowSurface::Wayland(top) => top
                .current_state()
                .states
                .contains(xdg_toplevel::State::Maximized),
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(w) => w.is_maximized(),
        }
    }

    // Called for server-decorated windows only. No nested borrow of WindowState.
    pub(super) fn grip_at(&self, p: Point<f64, Logical>) -> ResizeEdge {
        let mut size = self.0.geometry().size;
        size.h += HEADER_BAR_HEIGHT;
        let mut edges = grip(size, p);
        if edges.is_empty() {
            return edges;
        }
        #[cfg(feature = "xwayland")]
        if let Some(x11) = self.0.x11_surface() {
            if x11.is_maximized() || x11.is_fullscreen() {
                return ResizeEdge::NONE;
            }
            if let (Some(min), Some(max)) = (x11.min_size(), x11.max_size()) {
                if max.w > 0 && min.w >= max.w {
                    edges.remove(ResizeEdge::LEFT | ResizeEdge::RIGHT);
                }
                if max.h > 0 && min.h >= max.h {
                    edges.remove(ResizeEdge::TOP | ResizeEdge::BOTTOM);
                }
            }
            return edges;
        }
        let Some(top) = self.0.toplevel() else {
            return ResizeEdge::NONE;
        };
        let current = top.current_state();
        if current.states.contains(xdg_toplevel::State::Maximized)
            || current.states.contains(xdg_toplevel::State::Fullscreen)
        {
            return ResizeEdge::NONE;
        }
        with_states(top.wl_surface(), |states| {
            let mut cached = states.cached_state.get::<SurfaceCachedState>();
            let hints = cached.current();
            if hints.max_size.w > 0 && hints.min_size.w >= hints.max_size.w {
                edges.remove(ResizeEdge::LEFT | ResizeEdge::RIGHT);
            }
            if hints.max_size.h > 0 && hints.min_size.h >= hints.max_size.h {
                edges.remove(ResizeEdge::TOP | ResizeEdge::BOTTOM);
            }
        });
        edges
    }

    pub(super) fn start_frame_resize<B: Backend>(
        &self,
        seat: &Seat<AnvilState<B>>,
        state: &mut AnvilState<B>,
        serial: Serial,
        edge: ResizeEdge,
    ) {
        self.decoration_state().header_bar.cancel_click();
        let seat = seat.clone();
        let window = self.clone();
        // Smithay installs the implicit click grab only after button() returns.
        state.handle.insert_idle(move |data| {
            if !window.alive() || !window.decoration_state().is_ssd || window.maximized() {
                return;
            }
            if let Some(top) = window.0.toplevel() {
                data.resize_request_xdg(top, &seat, serial, edge);
            }
            #[cfg(feature = "xwayland")]
            if let Some(x11) = window.0.x11_surface() {
                data.resize_request_x11(x11, edge);
            }
        });
    }

    pub(super) fn caption_event<B: Backend>(
        &self,
        seat: &Seat<AnvilState<B>>,
        state: &mut AnvilState<B>,
        serial: Serial,
        down: bool,
    ) {
        let action = {
            let mut decoration = self.decoration_state();
            if !decoration.is_ssd {
                return;
            }
            decoration.header_bar.input(self.0.geometry().size.w, down)
        };
        let Some(action) = action else { return };
        // Defer until Smithay has released the pointer/touch grab lock. Mapping
        // and unmapping can also re-enter the window's decoration state.
        let window = self.clone();
        let seat = seat.clone();
        state.handle.insert_idle(move |data| {
            if !window.alive() || data.space.element_location(&window).is_none() {
                return;
            }
            if action == Control::Minimize {
                data.minimize(window);
                return;
            }
            match window.0.underlying_surface() {
                WindowSurface::Wayland(top) => match action {
                    Control::Close => top.send_close(),
                    Control::Maximize if window.maximized() => data.unmaximize_request(top.clone()),
                    Control::Maximize => data.maximize_request(top.clone()),
                    Control::Drag => data.move_request_xdg(top, &seat, serial),
                    Control::Minimize => unreachable!(),
                },
                #[cfg(feature = "xwayland")]
                WindowSurface::X11(w) => match action {
                    Control::Close => {
                        let _ = w.close();
                    }
                    Control::Maximize if w.is_maximized() => {
                        if let Some(id) = w.xwm_id() {
                            smithay::xwayland::XwmHandler::unmaximize_request(data, id, w.clone());
                        }
                    }
                    Control::Maximize => data.maximize_request_x11(w),
                    Control::Drag => data.move_request_x11(w),
                    Control::Minimize => unreachable!(),
                },
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_eight_grips_preserve_caption_buttons_and_client_area() {
        let size = (780, 482).into();
        for (x, y, dir) in [
            (1., 1., ResizeEdge::TOP_LEFT),
            (570., 2., ResizeEdge::TOP),
            (774., 4., ResizeEdge::TOP_RIGHT),
            (781., 50., ResizeEdge::RIGHT),
            (780., 482., ResizeEdge::BOTTOM_RIGHT),
            (310., 481., ResizeEdge::BOTTOM),
            (1., 479., ResizeEdge::BOTTOM_LEFT),
            (-2., 300., ResizeEdge::LEFT),
        ] {
            assert_eq!(grip(size, (x, y).into()), dir);
            assert_ne!(resize_cursor(dir), CursorImageStatus::default_named());
        }
        for (x, y) in [
            (50., 16.),
            (758., 16.),
            (714., 16.),
            (670., 16.),
            (6., 42.),
            (10., 440.),
            (-5., 70.),
            (100., 490.),
        ] {
            assert_eq!(grip(size, (x, y).into()), ResizeEdge::NONE);
        }
    }

    #[test]
    fn clicks_fire_once_and_cancel_outside_the_original_button() {
        let mut bar = HeaderBar::default();
        let width = 300;
        for (x, expected) in [
            (161.9, Control::Drag),
            (162.0, Control::Minimize),
            (208.0, Control::Maximize),
            (254.0, Control::Close),
        ] {
            bar.pointer_enter((x, 9.0).into());
            let pressed = bar.input(width, true);
            let released = bar.input(width, false);
            assert_eq!(pressed.or(released), Some(expected));
            assert_ne!(pressed.is_some(), released.is_some());
            assert_eq!(bar.input(width, false), None);
        }
        bar.pointer_enter((280.0, 9.0).into());
        assert_eq!(bar.input(width, true), None);
        bar.pointer_enter((225.0, 9.0).into());
        assert_eq!(bar.input(width, false), None);
        for point in [(-1.0, 0.0), (300.0, 0.0), (276.0, -0.1), (276.0, 32.0)] {
            bar.pointer_enter(point.into());
            assert_eq!(bar.target(width), None);
        }
    }

    #[test]
    fn double_click_toggles_maximize_and_drag_resets_it() {
        let mut bar = HeaderBar::default();
        bar.pointer_enter((48.0, 12.0).into());
        assert_eq!(bar.input(320, true), Some(Control::Drag));
        // A compositor grab temporarily clears the pointer focus.
        bar.pointer_leave();
        bar.pointer_enter((49.0, 11.0).into());
        assert_eq!(bar.input(320, true), Some(Control::Maximize));
        assert_eq!(bar.input(320, false), None);
        assert_eq!(bar.input(320, true), Some(Control::Drag));
        bar.cancel_click();
        assert_eq!(bar.input(320, true), Some(Control::Drag));
        bar.pointer_enter((90.0, 11.0).into());
        assert_eq!(bar.input(320, true), Some(Control::Drag));
    }

    #[test]
    fn narrow_and_fractionally_scaled_bars_stay_within_bounds() {
        let mut bar = HeaderBar::default();
        for width in 0..=150 {
            let mut right_edge = width;
            for (control, left, right) in buttons(width) {
                assert!(left >= DRAG_MARGIN && right - left >= MIN_BUTTON);
                assert_eq!(right, right_edge);
                right_edge = left;
                bar.pointer_enter((left as f64, 16.0).into());
                assert_eq!(bar.target(width), Some(control));
            }
            for factor in [1.0_f64, 1.25, 1.5, 2.0] {
                for maximized in [false, true] {
                    bar.redraw(width, maximized, Scale::from(factor));
                    assert_eq!(bar.parts.is_empty(), width == 0);
                    for (offset, _) in &bar.parts {
                        assert!((0..(width as f64 * factor).round() as i32).contains(&offset.x));
                        assert!((0..(32.0 * factor).round() as i32).contains(&offset.y));
                    }
                }
            }
        }
    }
}
