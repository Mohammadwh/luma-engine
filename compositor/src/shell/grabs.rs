use std::cell::RefCell;

#[cfg(feature = "xwayland")]
use smithay::xwayland::xwm::ResizeEdge as X11ResizeEdge;
use smithay::{
    desktop::{space::SpaceElement, WindowSurface},
    input::{
        pointer::{
            AxisFrame, ButtonEvent, GestureHoldBeginEvent, GestureHoldEndEvent,
            GesturePinchBeginEvent, GesturePinchEndEvent, GesturePinchUpdateEvent,
            GestureSwipeBeginEvent, GestureSwipeEndEvent, GestureSwipeUpdateEvent,
            GrabStartData as PointerGrabStartData, MotionEvent, PointerGrab, PointerInnerHandle,
            RelativeMotionEvent,
        },
        touch::{GrabStartData as TouchGrabStartData, TouchGrab},
    },
    reexports::wayland_protocols::xdg::shell::server::xdg_toplevel,
    utils::{IsAlive, Logical, Point, Rectangle, Serial, Size},
    wayland::{compositor::with_states, shell::xdg::SurfaceCachedState},
};

use super::{SurfaceData, WindowElement};
use crate::{
    focus::PointerFocusTarget,
    state::{AnvilState, Backend},
};

pub struct PointerMoveSurfaceGrab<BackendData: Backend + 'static> {
    pub start_data: PointerGrabStartData<AnvilState<BackendData>>,
    pub window: WindowElement,
    pub(super) drag: super::snap::MoveDrag,
}

impl<BackendData: Backend> PointerGrab<AnvilState<BackendData>>
    for PointerMoveSurfaceGrab<BackendData>
{
    fn motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(PointerFocusTarget, Point<f64, Logical>)>,
        event: &MotionEvent,
    ) {
        // While the grab is active, no client has pointer focus
        handle.motion(data, None, event);

        self.drag
            .motion(data, &self.window, self.start_data.location, event.location);
    }

    fn relative_motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        focus: Option<(PointerFocusTarget, Point<f64, Logical>)>,
        event: &RelativeMotionEvent,
    ) {
        handle.relative_motion(data, focus, event);
    }

    fn button(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &ButtonEvent,
    ) {
        handle.button(data, event);
        if handle.current_pressed().is_empty() {
            // The final motion can precede a client's move request (CSD).
            self.drag.motion(
                data,
                &self.window,
                self.start_data.location,
                handle.current_location(),
            );
            self.drag.released(data, &self.window);
            handle.unset_grab(self, data, event.serial, event.time, true);
        }
    }

    fn axis(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        details: AxisFrame,
    ) {
        handle.axis(data, details)
    }

    fn frame(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
    ) {
        handle.frame(data);
    }

    fn gesture_swipe_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeBeginEvent,
    ) {
        handle.gesture_swipe_begin(data, event);
    }

    fn gesture_swipe_update(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeUpdateEvent,
    ) {
        handle.gesture_swipe_update(data, event);
    }

    fn gesture_swipe_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeEndEvent,
    ) {
        handle.gesture_swipe_end(data, event);
    }

    fn gesture_pinch_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchBeginEvent,
    ) {
        handle.gesture_pinch_begin(data, event);
    }

    fn gesture_pinch_update(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchUpdateEvent,
    ) {
        handle.gesture_pinch_update(data, event);
    }

    fn gesture_pinch_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchEndEvent,
    ) {
        handle.gesture_pinch_end(data, event);
    }

    fn gesture_hold_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureHoldBeginEvent,
    ) {
        handle.gesture_hold_begin(data, event);
    }

    fn gesture_hold_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureHoldEndEvent,
    ) {
        handle.gesture_hold_end(data, event);
    }

    fn start_data(&self) -> &PointerGrabStartData<AnvilState<BackendData>> {
        &self.start_data
    }

    fn unset(&mut self, data: &mut AnvilState<BackendData>) {
        data.clear_snap_preview();
    }
}

pub struct TouchMoveSurfaceGrab<BackendData: Backend + 'static> {
    pub start_data: TouchGrabStartData<AnvilState<BackendData>>,
    pub window: WindowElement,
    pub(super) drag: super::snap::MoveDrag,
}

impl<BackendData: Backend> TouchGrab<AnvilState<BackendData>>
    for TouchMoveSurfaceGrab<BackendData>
{
    fn down(
        &mut self,
        _data: &mut AnvilState<BackendData>,
        _handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(
            <AnvilState<BackendData> as smithay::input::SeatHandler>::TouchFocus,
            Point<f64, Logical>,
        )>,
        _event: &smithay::input::touch::DownEvent,
        _seq: Serial,
    ) {
    }

    fn up(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::UpEvent,
        seq: Serial,
    ) {
        if event.slot != self.start_data.slot {
            return;
        }

        handle.up(data, event, seq);
        self.drag.released(data, &self.window);
        handle.unset_grab(self, data);
    }

    fn motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        _handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(
            <AnvilState<BackendData> as smithay::input::SeatHandler>::TouchFocus,
            Point<f64, Logical>,
        )>,
        event: &smithay::input::touch::MotionEvent,
        _seq: Serial,
    ) {
        if event.slot != self.start_data.slot {
            return;
        }

        self.drag
            .motion(data, &self.window, self.start_data.location, event.location);
    }

    fn frame(
        &mut self,
        _data: &mut AnvilState<BackendData>,
        _handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _seq: Serial,
    ) {
    }

    fn cancel(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        seq: Serial,
    ) {
        handle.cancel(data, seq);
        handle.unset_grab(self, data);
    }

    fn shape(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::ShapeEvent,
        seq: Serial,
    ) {
        handle.shape(data, event, seq);
    }

    fn orientation(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::OrientationEvent,
        seq: Serial,
    ) {
        handle.orientation(data, event, seq);
    }

    fn start_data(&self) -> &smithay::input::touch::GrabStartData<AnvilState<BackendData>> {
        &self.start_data
    }

    fn unset(&mut self, data: &mut AnvilState<BackendData>) {
        data.clear_snap_preview();
    }
}

bitflags::bitflags! {
    #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
    pub struct ResizeEdge: u32 {
        const NONE = 0;
        const TOP = 1;
        const BOTTOM = 2;
        const LEFT = 4;
        const TOP_LEFT = 5;
        const BOTTOM_LEFT = 6;
        const RIGHT = 8;
        const TOP_RIGHT = 9;
        const BOTTOM_RIGHT = 10;
    }
}

impl From<xdg_toplevel::ResizeEdge> for ResizeEdge {
    #[inline]
    fn from(x: xdg_toplevel::ResizeEdge) -> Self {
        Self::from_bits(x as u32).unwrap()
    }
}

impl From<ResizeEdge> for xdg_toplevel::ResizeEdge {
    #[inline]
    fn from(x: ResizeEdge) -> Self {
        Self::try_from(x.bits()).unwrap()
    }
}

#[cfg(feature = "xwayland")]
impl From<X11ResizeEdge> for ResizeEdge {
    #[inline]
    fn from(edge: X11ResizeEdge) -> Self {
        match edge {
            X11ResizeEdge::Bottom => ResizeEdge::BOTTOM,
            X11ResizeEdge::BottomLeft => ResizeEdge::BOTTOM_LEFT,
            X11ResizeEdge::BottomRight => ResizeEdge::BOTTOM_RIGHT,
            X11ResizeEdge::Left => ResizeEdge::LEFT,
            X11ResizeEdge::Right => ResizeEdge::RIGHT,
            X11ResizeEdge::Top => ResizeEdge::TOP,
            X11ResizeEdge::TopLeft => ResizeEdge::TOP_LEFT,
            X11ResizeEdge::TopRight => ResizeEdge::TOP_RIGHT,
        }
    }
}

/// Information about the resize operation.
#[derive(Debug, Clone, Copy, Eq, PartialEq)]
pub struct ResizeData {
    /// The edges the surface is being resized with.
    pub edges: ResizeEdge,
    /// The initial window location.
    pub initial_window_location: Point<i32, Logical>,
    /// The initial client size, excluding the separate server title bar.
    pub initial_window_size: Size<i32, Logical>,
}

/// State of the resize operation.
#[derive(Debug, Clone, Copy, Eq, PartialEq, Default)]
pub enum ResizeState {
    /// The surface is not being resized.
    #[default]
    NotResizing,
    /// The surface is currently being resized.
    Resizing(ResizeData),
    /// The resize has finished, and the surface needs to ack the final configure.
    WaitingForFinalAck(ResizeData, Serial),
    /// The resize has finished, and the surface needs to commit its final state.
    WaitingForCommit(ResizeData),
}

impl ResizeData {
    /// The client may round to whole character cells. The opposite edge
    /// stays fixed using the actual committed dimensions, even after release.
    pub(super) fn anchored_location(
        self,
        mut current: Point<i32, Logical>,
        client_size: Size<i32, Logical>,
    ) -> Point<i32, Logical> {
        if self.edges.contains(ResizeEdge::LEFT) {
            current.x = self
                .initial_window_location
                .x
                .saturating_add(self.initial_window_size.w.saturating_sub(client_size.w));
        }
        if self.edges.contains(ResizeEdge::TOP) {
            current.y = self
                .initial_window_location
                .y
                .saturating_add(self.initial_window_size.h.saturating_sub(client_size.h));
        }
        current
    }

    fn requested_size(
        self,
        delta: Point<f64, Logical>,
        min: Size<i32, Logical>,
        max: Size<i32, Logical>,
        header: i32,
        area: Option<Rectangle<i32, Logical>>,
    ) -> Size<i32, Logical> {
        let initial = self.initial_window_size;
        let origin = self.initial_window_location;
        // Keep a usable strip of caption and a few text rows for decorated
        // clients with no minimum. A smaller fixed-size window still wins.
        let mut lower = (min.w.max(1), min.h.max(1));
        if header > 0 {
            lower.0 = lower.0.max(initial.w.min(144));
            lower.1 = lower.1.max(initial.h.min(64));
        }
        let mut upper = (
            if max.w > 0 { max.w } else { i32::MAX },
            if max.h > 0 { max.h } else { i32::MAX },
        );
        if let Some(rect) = area {
            let x = origin.x.saturating_sub(rect.loc.x);
            let y = origin.y.saturating_sub(rect.loc.y);
            let width = if self.edges.contains(ResizeEdge::LEFT) {
                x.saturating_add(initial.w)
            } else {
                rect.size.w.saturating_sub(x)
            };
            let height = if self.edges.contains(ResizeEdge::TOP) {
                y.saturating_add(initial.h)
            } else {
                rect.size.h.saturating_sub(y).saturating_sub(header)
            };
            // Don't jump on the first motion if the original window was
            // partially outside the work area. It can still shrink.
            upper.0 = upper.0.min(width.max(initial.w));
            upper.1 = upper.1.min(height.max(initial.h));
        }
        let mut result = initial;
        if self.edges.intersects(ResizeEdge::LEFT | ResizeEdge::RIGHT) {
            let dx = if self.edges.contains(ResizeEdge::LEFT) {
                -delta.x
            } else {
                delta.x
            };
            let bound = upper.0.max(min.w).max(1);
            result.w = initial
                .w
                .saturating_add(dx.round() as i32)
                .clamp(lower.0.min(bound), bound);
        }
        if self.edges.intersects(ResizeEdge::TOP | ResizeEdge::BOTTOM) {
            let dy = if self.edges.contains(ResizeEdge::TOP) {
                -delta.y
            } else {
                delta.y
            };
            let bound = upper.1.max(min.h).max(1);
            result.h = initial
                .h
                .saturating_add(dy.round() as i32)
                .clamp(lower.1.min(bound), bound);
        }
        result
    }

    fn update<B: Backend>(
        self,
        data: &AnvilState<B>,
        window: &WindowElement,
        start: Point<f64, Logical>,
        current: Point<f64, Logical>,
        last: &mut Size<i32, Logical>,
    ) {
        let header = window.geometry().size.h - window.0.geometry().size.h;
        // Never acquire the pointer lock recursively while handling its grab.
        let area = if header > 0 {
            data.space
                .output_under(start)
                .next()
                .and_then(|output| crate::policy::work_area(&data.space, output))
        } else {
            None
        };
        let Some(surface) = window.wl_surface() else {
            return;
        };
        let next = with_states(&surface, |states| {
            let mut cached = states.cached_state.get::<SurfaceCachedState>();
            let hints = cached.current();
            let (min, max) = (hints.min_size, hints.max_size);
            #[cfg(feature = "xwayland")]
            let (min, max) = window.0.x11_surface().map_or((min, max), |x11| {
                (x11.min_size().unwrap_or(min), x11.max_size().unwrap_or(max))
            });
            let size = self.requested_size(current - start, min, max, header, area);
            if size != *last {
                if let Some(cell) = states.data_map.get::<RefCell<SurfaceData>>() {
                    // Only a real resize discards a previous snap position.
                    let mut state = cell.borrow_mut();
                    state.geometry = None;
                    state.snap_target = None;
                }
            }
            size
        });
        if *last == next {
            return;
        }
        *last = next;
        match window.0.underlying_surface() {
            WindowSurface::Wayland(xdg) => {
                xdg.with_pending_state(|state| {
                    state.states.set(xdg_toplevel::State::Resizing);
                    state.size = Some(next);
                });
                xdg.send_pending_configure();
            }
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(x11) => {
                if let Some(location) = data.space.element_location(window) {
                    let _ =
                        x11.configure(Rectangle::new(self.anchored_location(location, next), next));
                }
            }
        }
    }

    fn finish<B: Backend>(
        self,
        _data: &AnvilState<B>,
        window: &WindowElement,
        size: Size<i32, Logical>,
    ) {
        if !window.alive() {
            return;
        }
        let Some(surface) = window.wl_surface() else {
            return;
        };
        let owns_resize = with_states(&surface, |states| {
            states
                .data_map
                .get::<RefCell<SurfaceData>>()
                .is_some_and(|cell| cell.borrow().resize_state == ResizeState::Resizing(self))
        });
        if !owns_resize {
            return;
        }
        let next = match window.0.underlying_surface() {
            WindowSurface::Wayland(xdg) => {
                xdg.with_pending_state(|state| {
                    state.states.unset(xdg_toplevel::State::Resizing);
                    state.size = Some(size);
                });
                // A release is an input event, not an xdg configure serial.
                // A client may coalesce several configures into one commit.
                match xdg.send_pending_configure() {
                    Some(serial) => ResizeState::WaitingForFinalAck(self, serial),
                    None => ResizeState::NotResizing,
                }
            }
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(x11) => {
                let Some(location) = _data.space.element_location(window) else {
                    return;
                };
                let _ = x11.configure(Rectangle::new(self.anchored_location(location, size), size));
                ResizeState::WaitingForCommit(self)
            }
        };
        with_states(&surface, |states| {
            if let Some(cell) = states.data_map.get::<RefCell<SurfaceData>>() {
                cell.borrow_mut().resize_state = next;
            }
        });
    }
}

pub struct PointerResizeSurfaceGrab<BackendData: Backend + 'static> {
    pub start_data: PointerGrabStartData<AnvilState<BackendData>>,
    pub window: WindowElement,
    pub edges: ResizeEdge,
    pub initial_window_location: Point<i32, Logical>,
    pub initial_window_size: Size<i32, Logical>,
    pub last_window_size: Size<i32, Logical>,
}

impl<B: Backend> PointerResizeSurfaceGrab<B> {
    fn resize(&self) -> ResizeData {
        ResizeData {
            edges: self.edges,
            initial_window_location: self.initial_window_location,
            initial_window_size: self.initial_window_size,
        }
    }
}

impl<BackendData: Backend> PointerGrab<AnvilState<BackendData>>
    for PointerResizeSurfaceGrab<BackendData>
{
    fn motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(PointerFocusTarget, Point<f64, Logical>)>,
        event: &MotionEvent,
    ) {
        // While the grab is active, no client has pointer focus
        handle.motion(data, None, event);

        if !self.window.alive() || data.space.element_location(&self.window).is_none() {
            handle.unset_grab(self, data, event.serial, event.time, true);
            return;
        }
        self.resize().update(
            data,
            &self.window,
            self.start_data.location,
            event.location,
            &mut self.last_window_size,
        );
    }

    fn relative_motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        focus: Option<(PointerFocusTarget, Point<f64, Logical>)>,
        event: &RelativeMotionEvent,
    ) {
        handle.relative_motion(data, focus, event);
    }

    fn button(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &ButtonEvent,
    ) {
        handle.button(data, event);
        if handle.current_pressed().is_empty() {
            // Fast drags can deliver motion before the client or the
            // decoration has established its grab.
            if self.window.alive() && data.space.element_location(&self.window).is_some() {
                self.resize().update(
                    data,
                    &self.window,
                    self.start_data.location,
                    handle.current_location(),
                    &mut self.last_window_size,
                );
            }
            handle.unset_grab(self, data, event.serial, event.time, true);
        }
    }

    fn axis(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        details: AxisFrame,
    ) {
        handle.axis(data, details)
    }

    fn frame(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
    ) {
        handle.frame(data);
    }

    fn gesture_swipe_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeBeginEvent,
    ) {
        handle.gesture_swipe_begin(data, event);
    }

    fn gesture_swipe_update(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeUpdateEvent,
    ) {
        handle.gesture_swipe_update(data, event);
    }

    fn gesture_swipe_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureSwipeEndEvent,
    ) {
        handle.gesture_swipe_end(data, event);
    }

    fn gesture_pinch_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchBeginEvent,
    ) {
        handle.gesture_pinch_begin(data, event);
    }

    fn gesture_pinch_update(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchUpdateEvent,
    ) {
        handle.gesture_pinch_update(data, event);
    }

    fn gesture_pinch_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GesturePinchEndEvent,
    ) {
        handle.gesture_pinch_end(data, event);
    }

    fn gesture_hold_begin(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureHoldBeginEvent,
    ) {
        handle.gesture_hold_begin(data, event);
    }

    fn gesture_hold_end(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut PointerInnerHandle<'_, AnvilState<BackendData>>,
        event: &GestureHoldEndEvent,
    ) {
        handle.gesture_hold_end(data, event);
    }

    fn start_data(&self) -> &PointerGrabStartData<AnvilState<BackendData>> {
        &self.start_data
    }

    fn unset(&mut self, data: &mut AnvilState<BackendData>) {
        use smithay::input::pointer::{CursorIcon::*, CursorImageStatus};
        if matches!(
            data.cursor_status,
            CursorImageStatus::Named(
                EwResize
                    | EResize
                    | WResize
                    | NsResize
                    | NResize
                    | SResize
                    | NwseResize
                    | NwResize
                    | SeResize
                    | NeswResize
                    | NeResize
                    | SwResize
            )
        ) {
            data.cursor_status = CursorImageStatus::default_named();
        }
        self.resize()
            .finish(data, &self.window, self.last_window_size);
    }
}

pub struct TouchResizeSurfaceGrab<BackendData: Backend + 'static> {
    pub start_data: TouchGrabStartData<AnvilState<BackendData>>,
    pub window: WindowElement,
    pub edges: ResizeEdge,
    pub initial_window_location: Point<i32, Logical>,
    pub initial_window_size: Size<i32, Logical>,
    pub last_window_size: Size<i32, Logical>,
}

impl<B: Backend> TouchResizeSurfaceGrab<B> {
    fn resize(&self) -> ResizeData {
        ResizeData {
            edges: self.edges,
            initial_window_location: self.initial_window_location,
            initial_window_size: self.initial_window_size,
        }
    }
}

impl<BackendData: Backend> TouchGrab<AnvilState<BackendData>>
    for TouchResizeSurfaceGrab<BackendData>
{
    fn down(
        &mut self,
        _data: &mut AnvilState<BackendData>,
        _handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(
            <AnvilState<BackendData> as smithay::input::SeatHandler>::TouchFocus,
            Point<f64, Logical>,
        )>,
        _event: &smithay::input::touch::DownEvent,
        _seq: Serial,
    ) {
    }

    fn up(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::UpEvent,
        _seq: Serial,
    ) {
        if event.slot != self.start_data.slot {
            return;
        }
        handle.unset_grab(self, data);
    }

    fn motion(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _focus: Option<(
            <AnvilState<BackendData> as smithay::input::SeatHandler>::TouchFocus,
            Point<f64, Logical>,
        )>,
        event: &smithay::input::touch::MotionEvent,
        _seq: Serial,
    ) {
        if event.slot != self.start_data.slot {
            return;
        }

        if !self.window.alive() || data.space.element_location(&self.window).is_none() {
            handle.unset_grab(self, data);
            return;
        }
        self.resize().update(
            data,
            &self.window,
            self.start_data.location,
            event.location,
            &mut self.last_window_size,
        );
    }

    fn frame(
        &mut self,
        _data: &mut AnvilState<BackendData>,
        _handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        _seq: Serial,
    ) {
    }

    fn cancel(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        seq: Serial,
    ) {
        handle.cancel(data, seq);
        handle.unset_grab(self, data);
    }

    fn shape(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::ShapeEvent,
        seq: Serial,
    ) {
        handle.shape(data, event, seq);
    }

    fn orientation(
        &mut self,
        data: &mut AnvilState<BackendData>,
        handle: &mut smithay::input::touch::TouchInnerHandle<'_, AnvilState<BackendData>>,
        event: &smithay::input::touch::OrientationEvent,
        seq: Serial,
    ) {
        handle.orientation(data, event, seq);
    }

    fn start_data(&self) -> &smithay::input::touch::GrabStartData<AnvilState<BackendData>> {
        &self.start_data
    }

    fn unset(&mut self, data: &mut AnvilState<BackendData>) {
        self.resize()
            .finish(data, &self.window, self.last_window_size);
    }
}

#[cfg(test)]
mod resize_tests {
    use super::*;

    fn drag(edges: ResizeEdge) -> ResizeData {
        ResizeData {
            edges,
            initial_window_location: (-1020, 120).into(),
            initial_window_size: (760, 420).into(),
        }
    }

    #[test]
    fn terminal_cell_rounding_keeps_opposite_edges_still() {
        // The final client size can differ from both the suggestion and the
        // most recent intermediate commit. No accumulated drift, no header jump.
        let resize = drag(ResizeEdge::TOP_LEFT);
        let first = resize.anchored_location(resize.initial_window_location, (714, 386).into());
        let last = resize.anchored_location(first, (680, 362).into());
        assert_eq!(last, (-940, 178).into());
        assert_eq!(last.x + 680, -1020 + 760);
        assert_eq!(last.y + 362 + 32, 120 + 420 + 32);
        let from_left = drag(ResizeEdge::LEFT);
        assert_eq!(
            from_left.anchored_location(first, (680, 362).into()),
            (-940, first.y).into()
        );
    }

    #[test]
    fn decorated_resize_respects_monitor_and_panel() {
        let area = Some(Rectangle::new((-1200, 10).into(), (1200, 800).into()));
        let zero = Size::default();
        let bottom = drag(ResizeEdge::BOTTOM_RIGHT).requested_size(
            (9999., 9999.).into(),
            zero,
            zero,
            32,
            area,
        );
        assert_eq!(bottom, (1020, 658).into());
        let top = drag(ResizeEdge::TOP_LEFT).requested_size(
            (-9999., -9999.).into(),
            zero,
            zero,
            32,
            area,
        );
        assert_eq!(top, (940, 530).into());
        let small = drag(ResizeEdge::BOTTOM_RIGHT).requested_size(
            (-9999., -9999.).into(),
            zero,
            zero,
            32,
            area,
        );
        assert_eq!(small, (144, 64).into());
    }

    #[test]
    fn client_hints_and_unchanged_axis_survive_resize() {
        let min = (340, 260).into();
        let max = (900, 600).into();
        let left = drag(ResizeEdge::LEFT).requested_size((1300., 220.).into(), min, max, 32, None);
        assert_eq!(left, (340, 420).into());
        let top = drag(ResizeEdge::TOP).requested_size((500., -1900.).into(), min, max, 32, None);
        assert_eq!(top, (760, 600).into());
        let free = drag(ResizeEdge::BOTTOM_RIGHT).requested_size(
            (-750., -400.).into(),
            Size::default(),
            Size::default(),
            0,
            None,
        );
        assert_eq!(free, (10, 20).into());
        let fixed =
            drag(ResizeEdge::TOP_RIGHT).requested_size((1900., -1900.).into(), min, min, 32, None);
        assert_eq!(fixed, min);
    }

    #[test]
    fn fractional_motion_uses_initial_press_for_all_eight_directions() {
        for (edge, expected) in [
            (ResizeEdge::TOP, (760, 410)),
            (ResizeEdge::LEFT, (744, 420)),
            (ResizeEdge::RIGHT, (776, 420)),
            (ResizeEdge::BOTTOM, (760, 430)),
            (ResizeEdge::TOP_LEFT, (744, 410)),
            (ResizeEdge::TOP_RIGHT, (776, 410)),
            (ResizeEdge::BOTTOM_LEFT, (744, 430)),
            (ResizeEdge::BOTTOM_RIGHT, (776, 430)),
        ] {
            let next = drag(edge).requested_size(
                (15.8, 10.2).into(),
                Size::default(),
                Size::default(),
                32,
                None,
            );
            assert_eq!(next, expected.into());
        }
    }
}
