//! Shared placement rules for keyboard commands and native title bar drags.
mod picker;
pub(crate) use picker::{render, SnapChoice};

use std::cell::RefCell;

use smithay::{
    desktop::{space::SpaceElement, Space},
    reexports::wayland_protocols::xdg::shell::server::xdg_toplevel::State,
    utils::{IsAlive, Logical, Point, Rectangle, Size},
    wayland::{
        compositor::with_states,
        shell::xdg::{SurfaceCachedState, ToplevelSurface},
    },
};

use super::{SurfaceData, WindowElement};
use crate::{
    policy::{fit, work_area},
    state::{AnvilState, Backend},
};

type Rect = Rectangle<i32, Logical>;
type Cursor = Point<f64, Logical>;
const EDGE: f64 = 8.0;
const DRAG_DISTANCE: f64 = 5.0;

#[derive(Clone, Copy, PartialEq, Debug)]
pub(super) enum Target {
    Left,
    Right,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
    WideLeft,
    NarrowRight,
    NarrowLeft,
    WideRight,
    Top,
    Bottom,
    QuarterLeft,
    WideCenter,
    QuarterRight,
    First,
    Middle,
    Last,
    Maximize,
    Restore,
}

// Use integer boundary coordinates, not rounded sizes. The same fractions
// drive the miniature layout, the drag preview and the actual client geometry.
impl Target {
    fn zone(self, area: Rect) -> Rect {
        use Target::*;
        let (left, right, top, bottom) = match self {
            Left => (0, 30, 0, 2),
            Right => (30, 60, 0, 2),
            TopLeft => (0, 30, 0, 1),
            TopRight => (30, 60, 0, 1),
            BottomLeft => (0, 30, 1, 2),
            BottomRight => (30, 60, 1, 2),
            WideLeft => (0, 39, 0, 2),
            NarrowRight => (39, 60, 0, 2),
            NarrowLeft => (0, 21, 0, 2),
            WideRight => (21, 60, 0, 2),
            Top => (0, 60, 0, 1),
            Bottom => (0, 60, 1, 2),
            QuarterLeft => (0, 15, 0, 2),
            WideCenter => (15, 45, 0, 2),
            QuarterRight => (45, 60, 0, 2),
            First => (0, 20, 0, 2),
            Middle => (20, 40, 0, 2),
            Last => (40, 60, 0, 2),
            Maximize | Restore => return area,
        };
        let x = |n| area.size.w * n / 60;
        let y = |n| area.size.h * n / 2;
        Rect::new(
            area.loc + Point::from((x(left), y(top))),
            (x(right) - x(left), y(bottom) - y(top)).into(),
        )
    }
}

fn step(previous: Option<Target>, side: &str) -> Option<Target> {
    use Target::*;
    Some(match (previous, side) {
        (Some(TopLeft | TopRight), "left") => TopLeft,
        (Some(TopLeft | TopRight), "right") => TopRight,
        (Some(BottomLeft | BottomRight), "left") => BottomLeft,
        (Some(BottomLeft | BottomRight), "right") => BottomRight,
        (Some(Left), "right") | (Some(Right), "left") => Restore,
        (_, "left") => Left,
        (_, "right") => Right,
        (Some(Left), "maximize") => TopLeft,
        (Some(Right), "maximize") => TopRight,
        (Some(Left), "down") => BottomLeft,
        (Some(Right), "down") => BottomRight,
        (Some(TopLeft), "down") | (Some(BottomLeft), "maximize") => Left,
        (Some(TopRight), "down") | (Some(BottomRight), "maximize") => Right,
        (_, "maximize") => Maximize,
        (_, "down") => Restore,
        _ => return None,
    })
}

fn edge(area: Rect, start: Cursor, end: Cursor) -> Option<Target> {
    let relative = end - area.loc.to_f64();
    let delta = end - start;
    let side = |half, top, bottom| {
        if relative.y <= 20.0 {
            top
        } else if relative.y >= area.size.h as f64 - 20.0 {
            bottom
        } else {
            half
        }
    };
    if relative.x <= EDGE && delta.x <= -DRAG_DISTANCE {
        Some(side(Target::Left, Target::TopLeft, Target::BottomLeft))
    } else if relative.x >= area.size.w as f64 - EDGE && delta.x >= DRAG_DISTANCE {
        Some(side(Target::Right, Target::TopRight, Target::BottomRight))
    } else if relative.y <= EDGE && delta.y <= -DRAG_DISTANCE {
        Some(Target::Maximize)
    } else {
        None
    }
}

// Use the display under the pointer, even if most of the window still lies
// on a different monitor. A clamped pointer may sit on the outermost boundary.
fn display_at(space: &Space<WindowElement>, point: Cursor) -> Option<(Rect, Rect)> {
    let output = space.output_under(point).next().or_else(|| {
        space.outputs().find(|o| {
            space.output_geometry(o).is_some_and(|rect| {
                let p = point - rect.loc.to_f64();
                (0.0..=rect.size.w as f64).contains(&p.x)
                    && (0.0..=rect.size.h as f64).contains(&p.y)
            })
        })
    })?;
    Some((space.output_geometry(output)?, work_area(space, output)?))
}

// A restore rectangle holds the outer origin and the client size, matching
// xdg_toplevel set_maximized / unset_maximized, even with server decorations.
pub(super) fn restore_rect(window: &WindowElement, next: Option<(Rect, Target)>) -> Option<Rect> {
    with_states(window.wl_surface()?.as_ref(), |states| {
        let mut data = states.data_map.get::<RefCell<SurfaceData>>()?.borrow_mut();
        data.snap_target = next.map(|(_, target)| target);
        if let Some((rect, _)) = next {
            data.geometry.get_or_insert(rect);
            data.geometry
        } else {
            data.geometry.take()
        }
    })
}

pub(super) fn layout(
    area: Rect,
    target: Target,
    header: i32,
    restore: Option<Rect>,
    min: Size<i32, Logical>,
) -> Rect {
    let Rect { mut loc, mut size } = target.zone(area);
    if target == Target::Restore {
        if let Some(saved) = restore {
            size = saved.size;
            size.h += header;
            loc = saved.loc;
        } else {
            size.w = size.w * 4 / 5;
            size.h = size.h * 4 / 5;
            loc.x += (area.size.w - size.w) / 2;
            loc.y += (area.size.h - size.h) / 2;
        }
    }
    size.w = size.w.max(min.w).min(area.size.w).max(1);
    size.h = size
        .h
        .max(min.h.saturating_add(header))
        .min(area.size.h)
        .max(1);
    loc = fit(loc, size, area);
    size.h = (size.h - header).max(1);
    Rectangle::new(loc, size)
}

pub(super) fn minimum(top: &ToplevelSurface) -> Size<i32, Logical> {
    with_states(top.wl_surface(), |s| {
        s.cached_state
            .get::<SurfaceCachedState>()
            .current()
            .min_size
    })
}

pub(super) fn resizable_minimum(window: &WindowElement) -> Option<Size<i32, Logical>> {
    #[cfg(feature = "xwayland")]
    if let Some(x11) = window.0.x11_surface() {
        return (!x11.is_fullscreen() && !x11.is_override_redirect())
            .then(|| x11.min_size().unwrap_or_default());
    }
    let top = window.0.toplevel()?;
    (!top.current_state().states.contains(State::Fullscreen)).then(|| minimum(top))
}

fn configure(top: &ToplevelSurface, size: Size<i32, Logical>, maximize: bool) {
    // All geometry and decoration reads must happen before the XDG state lock.
    top.with_pending_state(|s| {
        if maximize {
            s.states.set(State::Maximized);
        } else {
            s.states.unset(State::Maximized);
        }
        s.size = Some(size);
    });
    top.send_pending_configure();
}

// Reuse the native sizing rules without changing the active output or
// activating each window while an entire arrangement is being restored.
pub(crate) fn configure_profile(window: &WindowElement, frame: Rect, area: Rect, maximized: bool) -> Option<Point<i32, Logical>> {
    let min = resizable_minimum(window)?;
    let header = window.geometry().size.h - window.0.geometry().size.h;
    let target = if maximized { Target::Maximize } else { Target::Restore };
    let mut wanted = frame;
    wanted.size.h = (wanted.size.h - header).max(1);
    let rect = layout(area, target, header, Some(wanted), min);
    if let Some(top) = window.0.toplevel() {
        configure(top, rect.size, maximized);
    }
    #[cfg(feature = "xwayland")]
    if let Some(x11) = window.0.x11_surface() {
        x11.set_maximized(maximized).ok()?;
        x11.configure(rect).ok()?;
    }
    restore_rect(window, None);
    if maximized {
        let fallback = layout(area, Target::Restore, header, None, min);
        restore_rect(window, Some((fallback, Target::Maximize)));
    }
    Some(rect.loc)
}

impl<B: Backend> AnvilState<B> {
    pub(crate) fn move_to_display(&mut self, right: bool) {
        let Some(window) = self.active_window() else { return };
        let Some(loc) = self.space.element_location(&window) else { return };
        let mut outputs = self.space.outputs().filter_map(|output| {
            work_area(&self.space, output).map(|area| (output.clone(), area))
        }).collect::<Vec<_>>();
        outputs.sort_by_key(|(_, a)| (a.loc.x, a.loc.y));
        if outputs.len() < 2 { return; }
        let rect = Rect::new(loc, window.geometry().size);
        let Some(i) = outputs.iter().position(|(o,_)| o.user_data()
            .get::<super::FullscreenSurface>().and_then(|s| s.get()).as_ref() == Some(&window))
            .or_else(|| outputs.iter().enumerate().max_by_key(|(_, (_, area))|
                area.intersection(rect).map_or(0, |r| i64::from(r.size.w) * i64::from(r.size.h))).map(|(idx,_)|idx))
            else { return };
        let (source, old) = &outputs[i];
        let step = if right { 1 } else { outputs.len() - 1 };
        let (target, area) = &outputs[(i + step) % outputs.len()];
        if let Some(slot) = source.user_data().get::<super::FullscreenSurface>() {
            if slot.get().as_ref() == Some(&window) {
                let Some(full) = self.space.output_geometry(target) else { return };
                let next = target.user_data().get_or_insert(super::FullscreenSurface::default);
                if next.get().is_some() { return; }
                if let Some(top) = window.0.toplevel() {
                    top.with_pending_state(|s| s.size = Some(full.size));
                    top.send_pending_configure();
                }
                #[cfg(feature = "xwayland")]
                if let Some(x11) = window.0.x11_surface() {
                    if x11.configure(full).is_err() { return; }
                }
                slot.clear();
                next.set(window.clone());
                self.space.map_element(window.clone(), full.loc, true);
                self.backend_data.reset_buffers(source);
                self.backend_data.reset_buffers(target);
                self.focus_window(Some(window));
                return;
            }
        }
        let delta = area.loc - old.loc;
        let snapped = window.wl_surface().and_then(|surface| {
            with_states(&surface, |states| {
                let mut data = states.data_map.get::<RefCell<SurfaceData>>()?.borrow_mut();
                if let Some(saved) = data.geometry.as_mut() {
                    saved.loc = fit(saved.loc + delta, saved.size, *area);
                }
                data.snap_target
            })
        });
        if let Some(mode) = snapped.or_else(|| window.maximized().then_some(Target::Maximize)) {
            self.place_in_area(&window, mode, *area, None);
        } else {
            let to = fit(loc + delta, rect.size, *area);
            #[cfg(feature = "xwayland")]
            if let Some(x11) = window.0.x11_surface() {
                if x11.configure(Rect::new(to, window.0.geometry().size)).is_err() { return; }
            }
            self.space.map_element(window.clone(), to, true);
            self.focus_window(Some(window));
        }
    }

    pub(crate) fn snap_shortcut(&mut self, window: &WindowElement, side: &str) {
        if side == "layouts" {
            self.show_snap_picker(window);
            return;
        }
        let previous = window.wl_surface().and_then(|surface| {
            with_states(&surface, |states| {
                states
                    .data_map
                    .get::<RefCell<SurfaceData>>()?
                    .borrow()
                    .snap_target
            })
        });
        if let (Some(area), Some(target)) = (self.window_area(window), step(previous, side)) {
            self.place_in_area(window, target, area, None);
        }
    }

    pub(crate) fn apply_snap(&mut self, window: &WindowElement, side: &str) {
        let target = match side {
            "left" => Target::Left,
            "right" => Target::Right,
            "maximize" => Target::Maximize,
            "center" | "down" => Target::Restore,
            _ => return,
        };
        if let Some(area) = self.window_area(window) {
            self.place_in_area(window, target, area, None);
        }
    }

    fn place_in_area(
        &mut self,
        window: &WindowElement,
        target: Target,
        area: Rect,
        original: Option<Rect>,
    ) -> bool {
        let Some(loc) = self.space.element_location(window) else {
            return false;
        };
        if !window.alive() {
            return false;
        }
        let Some(min) = resizable_minimum(window) else {
            return false;
        };
        let maximized = window.maximized();
        let size = window.0.geometry().size;
        let header = window.geometry().size.h - size.h;
        let saved = if target == Target::Restore {
            let previous = restore_rect(window, None);
            if previous.is_none() && !maximized {
                self.minimize(window.clone());
                return false;
            }
            previous
        } else {
            // A client may have opened maximized without an earlier free size.
            let fallback = if maximized {
                layout(area, Target::Restore, header, None, min)
            } else {
                Rectangle::new(loc, size)
            };
            restore_rect(window, Some((original.unwrap_or(fallback), target)))
        };
        let rect = layout(area, target, header, saved, min);
        if let Some(top) = window.0.toplevel() {
            configure(top, rect.size, target == Target::Maximize);
        }
        #[cfg(feature = "xwayland")]
        if let Some(x11) = window.0.x11_surface() {
            if x11.set_maximized(target == Target::Maximize).is_err()
                || x11.configure(rect).is_err()
            {
                return false;
            }
        }
        self.space.map_element(window.clone(), rect.loc, true);
        self.focus_window(Some(window.clone()));
        true
    }
}

// A maximized window stays put on a click. After a real drag starts, keep
// the same horizontal fraction of the caption under the pointer on restore.
fn anchored(
    start: Cursor,
    loc: Point<i32, Logical>,
    width: i32,
    new_width: i32,
) -> Point<i32, Logical> {
    let fraction = ((start.x - loc.x as f64) / width.max(1) as f64).clamp(0.0, 1.0);
    (
        (start.x - fraction * new_width as f64).round() as i32,
        loc.y,
    )
        .into()
}

pub(super) struct MoveDrag {
    origin: Point<i32, Logical>,
    restore: Option<Rect>,
    menu_screen: Option<Rect>,
    pending: Option<(Rect, Target)>,
}

impl MoveDrag {
    pub(super) fn new(origin: Point<i32, Logical>) -> Self {
        Self {
            origin,
            restore: None,
            menu_screen: None,
            pending: None,
        }
    }

    pub(super) fn motion<B: Backend>(
        &mut self,
        data: &mut AnvilState<B>,
        window: &WindowElement,
        start: Cursor,
        pos: Cursor,
    ) {
        if !window.alive() || data.space.element_location(window).is_none() {
            return;
        }
        let delta = pos - start;
        if self.restore.is_none() && delta.x.abs().max(delta.y.abs()) < DRAG_DISTANCE {
            return;
        }
        let display = display_at(&data.space, pos);
        if self.restore.is_none() {
            window.decoration_state().header_bar.cancel_click();
            let Some(min) = resizable_minimum(window) else {
                return;
            };
            let Some((_, area)) = display else { return };
            let size = window.0.geometry().size;
            let saved = restore_rect(window, None);
            if saved.is_some() || window.maximized() {
                let header = window.geometry().size.h - size.h;
                let rect = layout(area, Target::Restore, header, saved, min);
                self.origin = anchored(start, self.origin, size.w, rect.size.w);
                self.restore = Some(rect);
                if let Some(top) = window.0.toplevel() {
                    configure(top, rect.size, false);
                }
                #[cfg(feature = "xwayland")]
                if let Some(x11) = window.0.x11_surface() {
                    let _ = x11.set_maximized(false);
                }
            } else {
                self.restore = Some(Rectangle::new(self.origin, size));
            }
        }
        let mut loc: Point<i32, Logical> = (self.origin.to_f64() + delta).to_i32_round();
        // Keep the title accessible when the pointer travels into the taskbar.
        if let Some((_, area)) = display {
            loc.y = loc.y.clamp(
                area.loc.y,
                area.loc.y + (area.size.h - super::ssd::HEADER_BAR_HEIGHT).max(0),
            );
        }
        #[cfg(feature = "xwayland")]
        if let (Some(x11), Some(rect)) = (window.0.x11_surface(), self.restore) {
            let _ = x11.configure(Rectangle::new(loc, rect.size));
        }
        data.space.map_element(window.clone(), loc, true);
        self.pending = None;
        if let Some((screen, area)) = display.filter(|_| data.input_preferences.edge_snap) {
            let hit = edge(screen, start, pos);
            let menu = hit == Some(Target::Maximize)
                || (self.menu_screen == Some(screen)
                    && pos.y < f64::from(area.loc.y + picker::REACH));
            self.menu_screen = menu.then_some(screen);
            let target = data.drag_snap_preview(window, screen, area, pos, menu, hit);
            self.pending = target.map(|target| (area, target));
        } else {
            self.menu_screen = None;
            data.clear_snap_preview();
        }
    }

    pub(super) fn released<B: Backend>(&self, data: &mut AnvilState<B>, window: &WindowElement) {
        // Only mouse/touch edge snapping is optional. Title bar restoration and
        // explicit keyboard/menu placement continue to work independently.
        if !data.input_preferences.edge_snap {
            return;
        }
        let (Some((area, target)), Some(original)) = (self.pending, self.restore) else {
            return;
        };
        // Changing focus while the grab is borrowed can re-enter input handling.
        let window = window.clone();
        data.handle.insert_idle(move |data| {
            if data
                .space
                .outputs()
                .any(|o| work_area(&data.space, o) == Some(area))
            {
                data.place_in_area(&window, target, area, Some(original));
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn drag_must_reach_edge_and_move_toward_it() {
        let bounds = Rect::new((1920, 40).into(), (1600, 900).into());
        let start = (2160.0, 71.0).into();
        assert_eq!(
            edge(bounds, start, (1921.0, 280.0).into()),
            Some(Target::Left)
        );
        assert_eq!(
            edge(bounds, start, (3520.0, 61.0).into()),
            Some(Target::Right)
        );
        assert_eq!(
            edge(bounds, start, (2111.0, 40.0).into()),
            Some(Target::Maximize)
        );
        assert_eq!(edge(bounds, start, (2300.0, 51.0).into()), None);
        assert_eq!(
            edge(bounds, (1924.0, 90.0).into(), (1921.0, 200.0).into()),
            None
        );
        assert_eq!(
            edge(bounds, (2100.0, 43.0).into(), (2800.0, 45.0).into()),
            None
        );
    }

    #[test]
    fn edge_drag_corners_use_logical_monitor_coordinates() {
        use Target::*;
        let screen = Rect::new((-1600, 43).into(), (1600, 900).into());
        let from = (-300., 320.).into();
        for (pos, expected) in [
            ((-1599., 43.), TopLeft),
            ((-1., 44.), TopRight),
            ((-1600., 940.), BottomLeft),
            ((0., 942.), BottomRight),
            ((-1593., 689.), Left),
            ((-3., 700.), Right),
            ((-820., 45.), Maximize),
        ] {
            assert_eq!(edge(screen, from, pos.into()), Some(expected));
        }
    }

    #[test]
    fn super_arrows_step_across_sides_and_back_to_floating() {
        use Target::*;
        let mut target = None;
        for (side, expected) in [
            ("left", Left),
            ("maximize", TopLeft),
            ("right", TopRight),
            ("down", Right),
            ("down", BottomRight),
            ("left", BottomLeft),
            ("maximize", Left),
            ("right", Restore),
        ] {
            target = step(target, side);
            assert_eq!(target, Some(expected));
        }
        assert_eq!(step(None, "maximize"), Some(Maximize));
        assert_eq!(step(Some(Maximize), "down"), Some(Restore));
        assert_eq!(step(Some(Left), "unknown"), None);
    }

    #[test]
    fn split_fills_work_area_and_accounts_for_decoration() {
        let area = Rect::new((-1701, 21).into(), (1701, 1016).into());
        for header in [0, 32] {
            let left = layout(area, Target::Left, header, None, Size::default());
            let right = layout(area, Target::Right, header, None, Size::default());
            assert_eq!(left.loc, area.loc);
            assert_eq!(left.loc.x + left.size.w, right.loc.x);
            assert_eq!(right.loc.x + right.size.w, 0);
            assert_eq!(right.size.h + header, 1016);
            let max = layout(area, Target::Maximize, header, None, Size::default());
            assert_eq!(max.size.h + header, 1016);
            assert_eq!(max.loc, area.loc);
            assert_eq!(max.size.w, area.size.w);
            let wide = layout(area, Target::Right, header, None, (930, 200).into());
            assert_eq!(wide.loc.x, -930);
        }
    }

    #[test]
    fn restore_keeps_caption_anchor_and_fits_smaller_display() {
        let area = Rect::new((0, 0).into(), (1200, 850).into());
        let saved = Rect::new((250, 50).into(), (750, 520).into());
        assert_eq!(
            layout(area, Target::Restore, 32, Some(saved), Size::default()),
            saved
        );
        let small = Rect::new((1200, 0).into(), (600, 450).into());
        let restored = layout(small, Target::Restore, 32, Some(saved), Size::default());
        assert_eq!(restored.size, (600, 418).into());
        assert_eq!(restored.loc, small.loc);
        assert_eq!(
            anchored((900.0, 18.0).into(), (0, 0).into(), 1200, 800),
            (300, 0).into()
        );
    }
}
