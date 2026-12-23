use std::cell::RefCell;

#[cfg(feature = "xwayland")]
use smithay::xwayland::XWaylandClientData;

#[cfg(feature = "udev")]
use smithay::wayland::drm_syncobj::DrmSyncobjCachedState;

use smithay::{
    backend::renderer::utils::on_commit_buffer_handler,
    desktop::{
        layer_map_for_output, space::SpaceElement, LayerMap, LayerSurface, PopupKind, Space,
        WindowSurfaceType,
    },
    input::pointer::{CursorImageStatus, CursorImageSurfaceData},
    output::Output,
    reexports::{
        calloop::Interest,
        wayland_server::{
            protocol::{wl_buffer::WlBuffer, wl_output, wl_surface::WlSurface},
            Client, Resource,
        },
    },
    utils::{IsAlive, Logical, Point, Rectangle, Size},
    wayland::{
        buffer::BufferHandler,
        compositor::{
            add_blocker, add_pre_commit_hook, get_parent, is_sync_subsurface, with_states,
            with_surface_tree_upward, BufferAssignment, CompositorClientState, CompositorHandler,
            CompositorState, SurfaceAttributes, TraversalAction,
        },
        dmabuf::get_dmabuf,
        shell::{
            wlr_layer::{
                KeyboardInteractivity, Layer, LayerSurface as WlrLayerSurface,
                LayerSurfaceCachedState, LayerSurfaceData, WlrLayerShellHandler,
                WlrLayerShellState,
            },
            xdg::XdgToplevelSurfaceData,
        },
    },
};

use crate::{
    policy::{app_id, fit, work_area},
    state::{AnvilState, Backend},
    ClientState,
};

mod element;
mod grabs;
pub(crate) mod snap;
pub(crate) mod ssd;
#[cfg(feature = "xwayland")]
mod x11;
mod xdg;

pub use self::element::*;
pub use self::grabs::*;

fn fullscreen_output_geometry(
    window: &WindowElement,
    wl_output: Option<&wl_output::WlOutput>,
    space: &Space<WindowElement>,
    pointer: Point<f64, Logical>,
) -> Option<(Output, Rectangle<i32, Logical>)> {
    // An initial set_fullscreen(NULL) arrives before the window belongs to
    // an output. Use the same fallback as normal initial placement.
    let output = wl_output
        .and_then(Output::from_resource)
        .filter(|o| space.output_geometry(o).is_some())
        .or_else(|| space.outputs_for_element(window).into_iter().next())
        .or_else(|| space.output_under(pointer).next().cloned())
        .or_else(|| space.outputs().next().cloned())?;
    let geometry = space.output_geometry(&output)?;
    Some((output, geometry))
}

#[derive(Default)]
pub struct FullscreenSurface(RefCell<Option<WindowElement>>);

impl FullscreenSurface {
    pub fn set(&self, window: WindowElement) {
        *self.0.borrow_mut() = Some(window);
    }

    pub fn get(&self) -> Option<WindowElement> {
        let mut window = self.0.borrow_mut();
        if window.as_ref().map(|w| !w.alive()).unwrap_or(false) {
            *window = None;
        }
        window.clone()
    }

    pub fn clear(&self) -> Option<WindowElement> {
        self.0.borrow_mut().take()
    }
}

impl<BackendData: Backend> BufferHandler for AnvilState<BackendData> {
    fn buffer_destroyed(&mut self, _buffer: &WlBuffer) {}
}

impl<BackendData: Backend> CompositorHandler for AnvilState<BackendData> {
    fn compositor_state(&mut self) -> &mut CompositorState {
        &mut self.compositor_state
    }
    fn client_compositor_state<'a>(&self, client: &'a Client) -> &'a CompositorClientState {
        #[cfg(feature = "xwayland")]
        if let Some(state) = client.get_data::<XWaylandClientData>() {
            return &state.compositor_state;
        }
        if let Some(state) = client.get_data::<ClientState>() {
            return &state.compositor_state;
        }
        panic!("Unknown client data type")
    }

    fn new_surface(&mut self, surface: &WlSurface) {
        add_pre_commit_hook::<Self, _>(surface, move |state, _dh, surface| {
            #[cfg(feature = "udev")]
            let mut acquire_point = None;
            let maybe_dmabuf = with_states(surface, |surface_data| {
                #[cfg(feature = "udev")]
                acquire_point.clone_from(
                    &surface_data
                        .cached_state
                        .get::<DrmSyncobjCachedState>()
                        .pending()
                        .acquire_point,
                );
                surface_data
                    .cached_state
                    .get::<SurfaceAttributes>()
                    .pending()
                    .buffer
                    .as_ref()
                    .and_then(|assignment| match assignment {
                        BufferAssignment::NewBuffer(buffer) => get_dmabuf(buffer).cloned().ok(),
                        _ => None,
                    })
            });
            if let Some(dmabuf) = maybe_dmabuf {
                #[cfg(feature = "udev")]
                if let Some(acquire_point) = acquire_point {
                    if let Ok((blocker, source)) = acquire_point.generate_blocker() {
                        let client = surface.client().unwrap();
                        let res = state.handle.insert_source(source, move |_, _, data| {
                            let dh = data.display_handle.clone();
                            data.client_compositor_state(&client)
                                .blocker_cleared(data, &dh);
                            Ok(())
                        });
                        if res.is_ok() {
                            add_blocker(surface, blocker);
                            return;
                        }
                    }
                }
                if let Ok((blocker, source)) = dmabuf.generate_blocker(Interest::READ) {
                    if let Some(client) = surface.client() {
                        let res = state.handle.insert_source(source, move |_, _, data| {
                            let dh = data.display_handle.clone();
                            data.client_compositor_state(&client)
                                .blocker_cleared(data, &dh);
                            Ok(())
                        });
                        if res.is_ok() {
                            add_blocker(surface, blocker);
                        }
                    }
                }
            }
        });
    }

    fn commit(&mut self, surface: &WlSurface) {
        on_commit_buffer_handler::<Self>(surface);
        self.backend_data.early_import(surface);

        if !is_sync_subsurface(surface) {
            let mut root = surface.clone();
            while let Some(parent) = get_parent(&root) {
                root = parent;
            }
            if let Some(window) = self
                .window_for_surface(&root)
                .or_else(|| self.policy.unmapped(&root))
            {
                window.0.on_commit();

                if &root == surface {
                    xdg::handle_toplevel_commit(&mut self.space, &window, surface);
                    let buffer_offset = with_states(surface, |states| {
                        states
                            .cached_state
                            .get::<SurfaceAttributes>()
                            .current()
                            .buffer_delta
                            .take()
                    });

                    if let Some(index) = self.policy.pending.iter().position(|w| *w == window) {
                        if !window.0.bbox().is_empty() {
                            self.policy.pending.remove(index);
                            place_new_window(
                                &mut self.space,
                                self.pointer.current_location(),
                                &window,
                                true,
                            );
                            self.focus_window(Some(window));
                        }
                    } else if let (Some(buffer_offset), Some(current_loc)) =
                        (buffer_offset, self.space.element_location(&window))
                    {
                        // A zero-offset surface update (e.g. a new clipboard offer)
                        // must not raise a background window above the focused one.
                        if buffer_offset.x != 0 || buffer_offset.y != 0 {
                            self.space
                                .map_element(window, current_loc + buffer_offset, false);
                        }
                    }
                }
            }
        }
        self.popups.commit(surface);

        if matches!(&self.cursor_status, CursorImageStatus::Surface(cursor_surface) if cursor_surface == surface)
        {
            with_states(surface, |states| {
                let cursor_image_attributes = states.data_map.get::<CursorImageSurfaceData>();

                if let Some(mut cursor_image_attributes) =
                    cursor_image_attributes.map(|attrs| attrs.lock().unwrap())
                {
                    let buffer_delta = states
                        .cached_state
                        .get::<SurfaceAttributes>()
                        .current()
                        .buffer_delta
                        .take();
                    if let Some(buffer_delta) = buffer_delta {
                        tracing::trace!(hotspot = ?cursor_image_attributes.hotspot, ?buffer_delta, "decrementing cursor hotspot");
                        cursor_image_attributes.hotspot -= buffer_delta;
                    }
                }
            });
        }

        if matches!(&self.dnd_icon, Some(icon) if &icon.surface == surface) {
            let dnd_icon = self.dnd_icon.as_mut().unwrap();
            with_states(&dnd_icon.surface, |states| {
                let buffer_delta = states
                    .cached_state
                    .get::<SurfaceAttributes>()
                    .current()
                    .buffer_delta
                    .take()
                    .unwrap_or_default();
                tracing::trace!(offset = ?dnd_icon.offset, ?buffer_delta, "moving dnd offset");
                dnd_icon.offset += buffer_delta;
            });
        }

        let window = self
            .window_for_surface(surface)
            .or_else(|| self.policy.unmapped(surface));
        let area = window.as_ref().and_then(|w| self.window_area(w));
        ensure_initial_configure(surface, self, window, area);
        // Give the mapped menu focus before the first key. Waiting until a
        // keypress can lose the initial Escape or first search character in Qt.
        let exclusive = with_states(surface, |states| {
            if states.data_map.get::<LayerSurfaceData>().is_none() {
                return false;
            }
            let state = *states
                .cached_state
                .get::<LayerSurfaceCachedState>()
                .current();
            state.keyboard_interactivity == KeyboardInteractivity::Exclusive
                && matches!(state.layer, Layer::Top | Layer::Overlay)
        });
        if exclusive {
            self.focus_exclusive_layer(smithay::utils::SERIAL_COUNTER.next_serial());
        }
    }
}

impl<BackendData: Backend> WlrLayerShellHandler for AnvilState<BackendData> {
    fn shell_state(&mut self) -> &mut WlrLayerShellState {
        &mut self.layer_shell_state
    }

    fn new_layer_surface(
        &mut self,
        surface: WlrLayerSurface,
        wl_output: Option<wl_output::WlOutput>,
        _layer: Layer,
        namespace: String,
    ) {
        let output = wl_output
            .as_ref()
            .and_then(Output::from_resource)
            .unwrap_or_else(|| self.space.outputs().next().unwrap().clone());
        self.update_layers(&output, |map| {
            map.map_layer(&LayerSurface::new(surface, namespace))
                .unwrap();
        });
    }

    fn layer_destroyed(&mut self, surface: WlrLayerSurface) {
        let had_focus = matches!(
            self.seat.get_keyboard().and_then(|keyboard| keyboard.current_focus()),
            Some(crate::focus::KeyboardFocusTarget::LayerSurface(ref layer))
                if layer.layer_surface() == &surface
        );
        let mapped = self.space.outputs().find_map(|o| {
            let map = layer_map_for_output(o);
            let layer = map
                .layers()
                .find(|&layer| layer.layer_surface() == &surface)
                .cloned();
            layer.map(|layer| (o.clone(), layer))
        });
        if let Some((output, layer)) = mapped {
            self.update_layers(&output, |map| map.unmap_layer(&layer));
        }
        // Release the layer map before giving keyboard input back to the client.
        if had_focus && !self.focus_exclusive_layer(smithay::utils::SERIAL_COUNTER.next_serial()) {
            let previous = self.last_focused_visible();
            self.focus_window(previous);
        }
    }
}

impl<BackendData: Backend> AnvilState<BackendData> {
    // A repaint (e.g. Start's blinking search caret or a pointer leave)
    // must not pull focus from the region picker covering that menu. Use
    // the same stacking order for commits, key events and layer removal.
    pub(crate) fn focus_exclusive_layer(&mut self, serial: smithay::utils::Serial) -> bool {
        if crate::lock::active(){return true;}
        let Some(keyboard) = self.seat.get_keyboard() else {
            return false;
        };
        let mut top = None;
        for layer in self.layer_shell_state.layer_surfaces().rev() {
            if !layer.alive() {
                continue;
            }
            let state = with_states(layer.wl_surface(), |states| {
                *states
                    .cached_state
                    .get::<LayerSurfaceCachedState>()
                    .current()
            });
            if state.keyboard_interactivity != KeyboardInteractivity::Exclusive
                || !matches!(state.layer, Layer::Overlay | Layer::Top)
                || (state.layer == Layer::Top && top.is_some())
            {
                continue;
            }
            let mapped = self.space.outputs().find_map(|o| {
                let map = layer_map_for_output(o);
                let found = map.layers().find(|l| l.layer_surface() == &layer);
                found.filter(|l| !l.bbox().is_empty()).cloned()
            });
            if let Some(mapped) = mapped {
                top = Some(mapped);
                if state.layer == Layer::Overlay {
                    break;
                }
            }
        }
        let Some(top) = top else { return false };
        let focus = Some(top.into());
        if keyboard.current_focus() != focus {
            keyboard.set_focus(self, focus, serial);
        }
        true
    }

    pub(crate) fn update_layers(&mut self, output: &Output, update: impl FnOnce(&mut LayerMap)) {
        let mut map = layer_map_for_output(output);
        let mut old = map.non_exclusive_zone();
        update(&mut map);
        let mut area = map.non_exclusive_zone();
        if area == old || area.is_empty() {
            return;
        }
        drop(map);
        let Some(screen) = self.space.output_geometry(output) else {
            return;
        };
        old.loc += screen.loc;
        area.loc += screen.loc;
        self.policy.reflow(&mut self.space, |window, loc| {
            if !screen.contains(loc) || !window.alive() {
                return None;
            }
            // Fullscreen windows and override-redirect X11 surfaces ignore the bar.
            let min = snap::resizable_minimum(window)?;
            let client = Rectangle::new(loc, window.0.geometry().size);
            let rect = WorkAreaFrame::new(window, old, client, min).adjusted(area)?;
            if let Some(top) = window.0.toplevel() {
                top.with_pending_state(|state| {
                    state.bounds = Some(area.size);
                    state.size = Some(rect.size);
                });
                top.send_pending_configure();
            }
            #[cfg(feature = "xwayland")]
            if let Some(x11) = window.0.x11_surface() {
                x11.configure(rect).ok()?;
            }
            Some(rect.loc)
        });
    }

    pub fn window_for_surface(&self, surface: &WlSurface) -> Option<WindowElement> {
        self.space
            .elements()
            .find(|window| window.wl_surface().map(|s| &*s == surface).unwrap_or(false))
            .cloned()
    }
}

// Fullscreen buffers cover the whole output. Keep the previous client frame
// separate from the normal restore rectangle used by snapping and maximizing.
struct WorkAreaFrame {
    area: Rectangle<i32, Logical>,
    client: Rectangle<i32, Logical>,
    header: i32,
    min: Size<i32, Logical>,
    maximized: bool,
    has_restore: bool,
    snap_target: Option<snap::Target>,
}

impl WorkAreaFrame {
    fn new(
        window: &WindowElement,
        area: Rectangle<i32, Logical>,
        client: Rectangle<i32, Logical>,
        min: Size<i32, Logical>,
    ) -> Self {
        let (has_restore, snap_target) = window
            .wl_surface()
            .and_then(|wl| {
                with_states(&wl, |states| {
                    let data = states.data_map.get::<RefCell<SurfaceData>>()?.borrow();
                    Some((data.geometry.is_some(), data.snap_target))
                })
            })
            .unwrap_or_default();
        Self {
            area,
            client,
            header: window.geometry().size.h - window.0.geometry().size.h,
            min,
            maximized: window.maximized(),
            has_restore,
            snap_target,
        }
    }

    fn adjusted(&self, area: Rectangle<i32, Logical>) -> Option<Rectangle<i32, Logical>> {
        if self.area == area {
            return None;
        }
        let mut frame = self.client;
        frame.size.h += self.header;
        let target = self
            .snap_target
            .or_else(|| reflow_target(self.area, area, frame, self.maximized, self.has_restore))?;
        Some(snap::layout(
            area,
            target,
            self.header,
            Some(self.client),
            self.min,
        ))
    }

    fn save(self, window: &WindowElement) {
        window
            .user_data()
            .get_or_insert(RefCell::<Option<Self>>::default)
            .borrow_mut()
            .get_or_insert(self);
    }

    fn take(window: &WindowElement) -> Option<Self> {
        window.user_data().get::<RefCell<Option<Self>>>()?.take()
    }
}

fn reflow_target(
    old: Rectangle<i32, Logical>,
    area: Rectangle<i32, Logical>,
    frame: Rectangle<i32, Logical>,
    maximized: bool,
    has_restore: bool,
) -> Option<snap::Target> {
    if maximized {
        return Some(snap::Target::Maximize);
    }
    if has_restore && frame.loc.y == old.loc.y {
        // A terminal can round its client size to cell boundaries. The
        // snapped origin identifies the side even before its new buffer arrives.
        return Some(if frame.loc.x == old.loc.x {
            snap::Target::Left
        } else {
            snap::Target::Right
        });
    }
    // Don't pull intentionally overlapping windows off another monitor.
    (old.contains_rect(frame) && !area.contains_rect(frame)).then_some(snap::Target::Restore)
}

#[derive(Default)]
pub struct SurfaceData {
    snap_target: Option<snap::Target>,
    pub geometry: Option<Rectangle<i32, Logical>>,
    pub resize_state: ResizeState,
}

fn ensure_initial_configure(
    surface: &WlSurface,
    state: &mut AnvilState<impl Backend>,
    window: Option<WindowElement>,
    area: Option<Rectangle<i32, Logical>>,
) {
    with_surface_tree_upward(
        surface,
        (),
        |_, _, _| TraversalAction::DoChildren(()),
        |_, states, _| {
            states
                .data_map
                .insert_if_missing(|| RefCell::new(SurfaceData::default()));
        },
        |_, _, _| true,
    );

    if let Some(window) = window {
        // send the initial configure if relevant
        #[cfg_attr(not(feature = "xwayland"), allow(irrefutable_let_patterns))]
        if let Some(toplevel) = window.0.toplevel() {
            let initial_configure_sent = with_states(surface, |states| {
                states
                    .data_map
                    .get::<XdgToplevelSurfaceData>()
                    .unwrap()
                    .lock()
                    .unwrap()
                    .initial_configure_sent
            });
            if !initial_configure_sent {
                if window.task_labels().is_some_and(|(app, title)| app == "luma-files" && title == "Luma Drop") {
                    window.mark_drop_shelf();
                }
                if let Some(area) = area {
                    let preferred = match app_id(&window).as_deref() {
                        Some("luma-files") if window.is_drop_shelf() => Some((408, 380)),
                        Some("luma-files") => Some((966, 645)),
                        Some("luma-settings") => Some((958, 764)),
                        Some("luma-photos") => Some((936, 640)),
                        Some("luma-wallpaper") => Some((1080, 740)),
                        _ => None,
                    };
                    toplevel.with_pending_state(|state| {
                        use smithay::reexports::wayland_protocols::xdg::shell::server::xdg_toplevel::State;
                        if state.states.contains(State::Fullscreen) {
                            return;
                        }
                        state.bounds = Some(area.size);
                        if state.size.is_none() {
                            state.size = preferred.map(|(w, h): (i32, i32)| {
                                (w.min(area.size.w), h.min(area.size.h)).into()
                            });
                        }
                    });
                }
                toplevel.send_configure();
            }
        }

        with_states(surface, |states| {
            let mut data = states
                .data_map
                .get::<RefCell<SurfaceData>>()
                .unwrap()
                .borrow_mut();

            // Finish resizing.
            if let ResizeState::WaitingForCommit(_) = data.resize_state {
                data.resize_state = ResizeState::NotResizing;
            }
        });

        return;
    }

    if let Some(popup) = state.popups.find_popup(surface) {
        let popup = match popup {
            PopupKind::Xdg(ref popup) => popup,
            // Doesn't require configure
            PopupKind::InputMethod(ref _input_popup) => {
                return;
            }
        };

        if !popup.is_initial_configure_sent() {
            // NOTE: This should never fail as the initial configure is always
            // allowed.
            popup.send_configure().expect("initial configure failed");
        }

        return;
    };

    let output = state
        .space
        .outputs()
        .find(|o| {
            let map = layer_map_for_output(o);
            map.layer_for_surface(surface, WindowSurfaceType::TOPLEVEL)
                .is_some()
        })
        .cloned();
    if let Some(output) = output {
        let initial_configure_sent = with_states(surface, |states| {
            states
                .data_map
                .get::<LayerSurfaceData>()
                .unwrap()
                .lock()
                .unwrap()
                .initial_configure_sent
        });

        state.update_layers(&output, |map| {
            // Respect the size the client sent on its first commit.
            map.arrange();
            if !initial_configure_sent {
                let layer = map
                    .layer_for_surface(surface, WindowSurfaceType::TOPLEVEL)
                    .unwrap();
                layer.layer_surface().send_configure();
            }
        });
    };
}

fn place_new_window(
    space: &mut Space<WindowElement>,
    pointer_location: Point<f64, Logical>,
    window: &WindowElement,
    activate: bool,
) {
    // Only the first real buffer may take over an output. An empty toplevel
    // must not obscure the desktop while the client is still starting up.
    if let Some(top) = window.0.toplevel() {
        use smithay::reexports::wayland_protocols::xdg::shell::server::xdg_toplevel::State;
        let current = top.current_state();
        if current.states.contains(State::Fullscreen) {
            if let Some((output, full)) = fullscreen_output_geometry(
                window, current.fullscreen_output.as_ref(), space, pointer_location,
            ) {
                window.set_ssd(false);
                space.map_element(window.clone(), full.loc, activate);
                output.user_data().get_or_insert(FullscreenSurface::default).set(window.clone());
                if current.size != Some(full.size) {
                    top.with_pending_state(|state| {
                        state.size = Some(full.size);
                        state.bounds = Some(full.size);
                    });
                    top.send_pending_configure();
                }
                return;
            }
        }
    }
    let output = space
        .output_under(pointer_location)
        .next()
        .or_else(|| space.outputs().next());
    let screen = output
        .and_then(|o| space.output_geometry(o))
        .unwrap_or_else(|| Rectangle::from_size((800, 600).into()));
    let area = output.and_then(|o| work_area(space, o)).unwrap_or(screen);
    // The client may choose a different size from the initial configure.
    let size = window.geometry().size;
    let center = Point::from((
        area.loc.x + (area.size.w - size.w) / 2,
        area.loc.y + (area.size.h - size.h) / 2,
    ));
    let mut location = match app_id(window).as_deref() {
        Some("luma-files") if window.is_drop_shelf() =>
            Point::from((area.loc.x + area.size.w - size.w - 24, center.y)),
        Some("luma-files") => screen.loc + Point::from((42, 144)),
        Some("luma-settings") => screen.loc + Point::from((screen.size.w - size.w - 39, 71)),
        _ => center,
    };
    if let Some(top) = window.0.toplevel() {
        use smithay::reexports::wayland_protocols::xdg::shell::server::xdg_toplevel::State;
        if top.current_state().states.contains(State::Maximized) {
            location = area.loc;
        }
        if size.w > area.size.w || size.h > area.size.h {
            // geometry() accesses the surface state too. Read it before the
            // pending-state lock, including for a terminal restored at full height.
            let header = size.h - window.0.geometry().size.h;
            let h = (size.h.min(area.size.h) - header).max(1);
            let client_size = (size.w.min(area.size.w), h).into();
            top.with_pending_state(|s| s.size = Some(client_size));
            top.send_pending_configure();
        }
    }
    space.map_element(window.clone(), fit(location, size, area), activate);
}

pub fn fixup_positions(space: &mut Space<WindowElement>, pointer_location: Point<f64, Logical>) {
    // fixup outputs
    let mut offset = Point::<i32, Logical>::from((0, 0));
    for output in space.outputs().cloned().collect::<Vec<_>>().into_iter() {
        let size = space
            .output_geometry(&output)
            .map(|geo| geo.size)
            .unwrap_or_else(|| Size::from((0, 0)));
        space.map_output(&output, offset);
        layer_map_for_output(&output).arrange();
        offset.x += size.w;
    }

    // fixup windows
    let mut orphaned_windows = Vec::new();
    let outputs = space
        .outputs()
        .flat_map(|o| {
            let geo = space.output_geometry(o)?;
            let map = layer_map_for_output(o);
            let zone = map.non_exclusive_zone();
            Some(Rectangle::new(geo.loc + zone.loc, zone.size))
        })
        .collect::<Vec<_>>();
    for window in space.elements() {
        let window_location = match space.element_location(window) {
            Some(loc) => loc,
            None => continue,
        };
        let geo_loc = window.bbox().loc + window_location;

        if !outputs.iter().any(|o_geo| o_geo.contains(geo_loc)) {
            orphaned_windows.push(window.clone());
        }
    }
    for window in orphaned_windows.into_iter() {
        place_new_window(space, pointer_location, &window, false);
    }
}

#[cfg(test)]
mod work_area_tests {
    use super::{
        reflow_target,
        snap::{layout, Target},
        Logical, Rectangle, Size, WorkAreaFrame,
    };

    type Rect = Rectangle<i32, Logical>;

    #[test]
    fn changing_bar_edges_keeps_the_snap_and_client_decoration() {
        let bottom = Rect::new((-1601, 40).into(), (1601, 836).into());
        let top = Rect::new((-1601, 124).into(), (1601, 816).into());
        for target in [Target::Maximize, Target::Left, Target::Right] {
            let mut frame = layout(bottom, target, 0, None, Size::default());
            // An application can round down to a whole row of text.
            frame.size.h -= 8;
            let next = reflow_target(bottom, top, frame, target == Target::Maximize, true);
            assert_eq!(next, Some(target));
            let client = layout(top, next.unwrap(), 32, None, Size::default());
            assert_eq!(client.loc.y, 124);
            assert_eq!(client.size.h, 784);
            assert_eq!(client.loc.x, frame.loc.x);
            assert_eq!(client.size.w, frame.size.w);
        }
    }

    #[test]
    fn moving_the_bar_tracks_the_selected_layout_even_with_a_late_client_buffer() {
        let bottom = Rect::new((-1919, 0).into(), (1919, 1001).into());
        let top = Rect::new((-1919, 65).into(), (1919, 1015).into());
        for target in [
            Target::BottomLeft,
            Target::TopRight,
            Target::Middle,
            Target::WideLeft,
        ] {
            let frame = WorkAreaFrame {
                area: bottom,
                client: Rect::new((-500, 40).into(), (480, 700).into()),
                header: 32,
                min: Size::default(),
                maximized: false,
                has_restore: true,
                snap_target: Some(target),
            };
            assert_eq!(
                frame.adjusted(top),
                Some(layout(top, target, 32, None, Size::default()))
            );
        }
    }

    #[test]
    fn leaving_fullscreen_only_reflows_if_the_work_area_changed() {
        let bottom = Rect::from_size((1600, 836).into());
        let top = Rect::new((0, 80).into(), (1600, 820).into());
        for target in [Target::Right, Target::Maximize, Target::Restore] {
            let client = if target == Target::Restore {
                Rect::new((48, 10).into(), (760, 480).into())
            } else {
                layout(bottom, target, 32, None, Size::default())
            };
            let frame = WorkAreaFrame {
                area: bottom,
                client,
                header: 32,
                min: Size::default(),
                maximized: target == Target::Maximize,
                has_restore: target != Target::Restore,
                snap_target: None,
            };
            assert_eq!(frame.adjusted(bottom), None);
            let next = frame.adjusted(top).unwrap();
            assert_eq!(next.loc, (client.loc.x, 80).into());
            assert_eq!(next.size.w, client.size.w);
            assert_eq!(
                next.size.h,
                if target == Target::Restore { 480 } else { 788 }
            );
        }
    }

    #[test]
    fn a_floating_window_only_moves_when_the_bar_would_cover_it() {
        let full = Rect::from_size((1600, 900).into());
        let top = Rect::new((0, 64).into(), (1600, 836).into());
        let adjust = |x, y| {
            reflow_target(
                full,
                top,
                Rect::new((x, y).into(), (800, 500).into()),
                false,
                false,
            )
        };
        assert_eq!(adjust(0, 0), Some(Target::Restore));
        assert_eq!(adjust(200, 90), None);
        assert_eq!(adjust(1000, 0), None);
        assert_eq!(
            reflow_target(full, top, full, true, false),
            Some(Target::Maximize)
        );
    }
}
