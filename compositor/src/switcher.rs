//! Hold Alt to inspect a stable snapshot. No client is focused or restored
//! until the selection is committed. Only decoration pixels are cached.
mod carousel;
pub(crate) mod frame;

use crate::{
    render::OutputRenderElements,
    shell::{WindowElement, WindowRenderElement},
    state::Backend,
    AnvilState,
};
use carousel::Carousel;
use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            element::{
                solid::{SolidColorBuffer, SolidColorRenderElement},
                texture::{TextureBuffer, TextureRenderElement},
                utils::{ConstrainAlign, ConstrainScaleBehavior},
                Kind,
            },
            ContextId, ImportAll, ImportMem, Renderer, Texture,
        },
    },
    desktop::space::{
        constrain_space_element, ConstrainBehavior, ConstrainReference, SpaceElement,
    },
    input::pointer::MotionEvent,
    output::Output,
    utils::{
        user_data::UserDataMap, IsAlive, Logical, Point, Rectangle, Size, Transform, SERIAL_COUNTER,
    },
};
use std::{cell::RefCell, time::Instant};

type Rect = Rectangle<i32, Logical>;
type Dimensions = Size<i32, Logical>;

#[derive(Default)]
struct Overlay(RefCell<Option<Switcher>>);

struct Switcher {
    entries: Vec<Entry>,
    selected: usize,
    desktops: Vec<Entry>,
    desktop_focus: Option<usize>,
    dim: SolidColorBuffer,
    carousel: Option<Carousel>,
    backdrop: u8,
    wheel: f64,
    cached_slots: Vec<usize>,
}

impl Switcher {
    // A real client can refuse a close request or present a save dialog.
    // Keep it in the snapshot until its toplevel is actually gone.
    fn prune(&mut self) {
        if self.carousel.is_none() {
            return;
        }
        let mut dead = (0..self.entries.len())
            .rev()
            .filter(|&i| !self.entries[i].window.as_ref().is_some_and(IsAlive::alive))
            .peekable();
        if dead.peek().is_none() {
            return;
        }
        let dead: Vec<_> = dead.collect();
        let c = self.carousel.as_mut().unwrap();
        c.start_navigation(self.selected, self.entries.len());
        for i in dead {
            self.entries.remove(i);
            if self.selected > i {
                self.selected -= 1;
            }
            c.removed(i);
        }
        if self.selected >= self.entries.len() {
            self.selected = 0;
        }
        self.cached_slots.clear();
        // The active frame's counter includes the number of entries.
        for entry in &mut self.entries {
            entry.cache = UserDataMap::new();
        }
    }
}

struct Entry {
    window: Option<WindowElement>,
    desktop: Option<bool>,
    app: String,
    title: String,
    minimized: bool,
    cache: UserDataMap,
}

impl Entry {
    fn new((window, minimized, _): (WindowElement, bool, bool)) -> Self {
        let (app, mut title) = window.task_labels().unwrap_or_default();
        if title.trim().is_empty() {
            title.clone_from(&app);
        }
        Self {
            window: Some(window),
            desktop: None,
            minimized,
            app,
            title,
            cache: UserDataMap::new(),
        }
    }
}

// One texture per visible card, renderer and current selection state. Drop
// them all on release, including any title strings read from client surfaces.
struct CachedCard<T: Texture> {
    context: ContextId<T>,
    size: Dimensions,
    scale: i32,
    selected: Option<usize>,
    texture: TextureBuffer<T>,
}

impl Entry {
    fn card<R: ImportMem>(
        &self,
        renderer: &mut R,
        rect: Rect,
        scale: f64,
        selected: bool,
    ) -> Option<TextureRenderElement<R::TextureId>>
    where
        R::TextureId: Clone + 'static,
    {
        cached_card(
            &self.cache,
            renderer,
            rect,
            scale,
            selected.then_some(0),
            |density| {
                frame::draw(
                    rect.size,
                    density,
                    &self.title,
                    &self.app,
                    selected,
                    self.minimized,
                    self.desktop,
                )
            },
        )
    }
}

// Overview, Alt+Tab and Snap Layouts share the same scale-aware texture cache.
pub(crate) fn cached_card<R: ImportMem>(
    cache: &UserDataMap,
    renderer: &mut R,
    rect: Rect,
    scale: f64,
    selected: Option<usize>,
    draw: impl FnOnce(i32) -> Option<Vec<u8>>,
) -> Option<TextureRenderElement<R::TextureId>>
where
    R::TextureId: Clone + 'static,
{
    cached_frame(cache, renderer, rect, rect.size, scale, 1., selected, draw)
}

// Animated cards keep their full-size texture while the GPU interpolates
// their position and size. Never rasterize a label at each animation tick.
#[allow(clippy::too_many_arguments)]
fn cached_frame<R: ImportMem>(
    cache: &UserDataMap,
    renderer: &mut R,
    rect: Rect,
    intrinsic: Dimensions,
    scale: f64,
    alpha: f32,
    selected: Option<usize>,
    draw: impl FnOnce(i32) -> Option<Vec<u8>>,
) -> Option<TextureRenderElement<R::TextureId>>
where
    R::TextureId: Clone + 'static,
{
    // Only the text-free backdrop can be wider than 800 logical pixels.
    // Cap its upload size without changing physical monitor coordinates.
    let density = if intrinsic.w > 800 {
        1
    } else {
        scale.ceil().clamp(1.0, 3.0) as i32
    };
    let slot = cache.get_or_insert(|| RefCell::new(None::<CachedCard<R::TextureId>>));
    let mut cached = slot.borrow_mut();
    if !cached.as_ref().is_some_and(|c| {
        c.size == intrinsic
            && c.scale == density
            && c.selected == selected
            && c.context == renderer.context_id()
    }) {
        let pixels = draw(density)?;
        let texture = TextureBuffer::from_memory(
            renderer,
            &pixels,
            Fourcc::Argb8888,
            (intrinsic.w * density, intrinsic.h * density),
            false,
            density,
            Transform::Normal,
            None,
        )
        .ok()?;
        *cached = Some(CachedCard {
            size: intrinsic,
            scale: density,
            selected,
            context: renderer.context_id(),
            texture,
        });
    }
    let pos = rect.loc.to_f64().to_physical(scale);
    Some(TextureRenderElement::from_texture_buffer(
        pos,
        &cached.as_ref()?.texture,
        Some(alpha),
        None,
        Some(rect.size),
        Kind::Unspecified,
    ))
}

// Bound the number of live previews on one page. Make sparse final rows
// symmetrical and use the exact same bounds for clicks and rendering.
fn layout(size: Dimensions, count: usize, selected: usize) -> Vec<(usize, Rect)> {
    if count == 0 || size.w < 110 || size.h < 110 {
        return vec![];
    }
    let columns = ((size.w - 24) / 244).clamp(1, 5) as usize;
    let rows = ((size.h - 32) / 180).clamp(1, 3) as usize;
    let capacity = columns * rows;
    let start = selected / capacity * capacity;
    let visible = (count - start).min(capacity);
    let used_rows = visible.div_ceil(columns) as i32;
    let used_cols = visible.min(columns) as i32;
    let gap = 12;
    let width = ((size.w - 24 + gap) / used_cols - gap).min(348);
    let height = ((size.h - 24 + gap) / used_rows - gap).min(width * 9 / 16 + 46);
    let top = (size.h - (height + gap) * used_rows + gap) / 2;
    (0..visible)
        .map(|i| {
            let row = i / columns;
            let col = i % columns;
            let n = (visible - row * columns).min(columns) as i32;
            let x = (size.w - n * (width + gap) + gap) / 2 + col as i32 * (width + gap);
            let y = top + row as i32 * (height + gap);
            (i + start, Rect::new((x, y).into(), (width, height).into()))
        })
        .collect()
}

// The desktop strip always fits on a single row. Its lower edge clears
// the taskbar, with tighter spacing on small displays.
fn desktop_layout(size: Dimensions, count: usize) -> Vec<Rect> {
    let n = count.max(1) as i32;
    let gap = (size.w / 70).clamp(2, 14);
    let w = ((size.w - gap * (n + 1)) / n).clamp(0, 206);
    let h = (w / 2 + 45).clamp(80, 148).min(size.h.max(0));
    let y = (size.h - h - (size.h / 10).min(74)).max(0);
    let x = (size.w - w * n - gap * (n - 1)) / 2;
    (0..count).map(|i| Rect::new((x + i as i32 * (w + gap), y).into(), (w, h).into())).collect()
}

fn window_area(mut size: Dimensions, count: usize) -> Dimensions {
    if count > 0 {
        size.h = desktop_layout(size, count)[0].loc.y;
    }
    size
}

pub(crate) fn step(from: Option<usize>, reverse: bool, len: usize) -> usize {
    match (from, reverse) {
        (None, false) => 0,
        (None | Some(0), true) => len - 1,
        (Some(i), true) => i - 1,
        (Some(i), false) => (i + 1) % len,
    }
}

impl<B: Backend> AnvilState<B> {
    pub fn switcher_active(&self) -> bool {
        self.policy.switching.is_some()
    }

    pub fn toggle_overview(&mut self) {
        if self.switcher_active() {
            self.finish_switcher(false);
        } else {
            self.open_switcher(false, true);
        }
    }

    pub(crate) fn focus_desktop_cards(&mut self, on: bool) {
        if let Some(slot) = self
            .policy
            .switching
            .as_ref()
            .and_then(|o| o.user_data().get::<Overlay>())
        {
            if let Some(s) = slot.0.borrow_mut().as_mut() {
                if on {
                    s.desktop_focus
                        .get_or_insert((self.desk_number() - 1) as usize);
                } else if !s.entries.is_empty() {
                    s.desktop_focus = None;
                }
            }
        }
    }

    pub fn step_switcher(&mut self, reverse: bool) {
        if let Some(output) = self.policy.switching.as_ref() {
            if let Some(slot) = output.user_data().get::<Overlay>() {
                if let Some(s) = slot.0.borrow_mut().as_mut() {
                    if let Some(selected) = s.desktop_focus {
                        s.desktop_focus = Some(step(Some(selected), reverse, s.desktops.len()));
                        return;
                    }
                    s.prune();
                    if let Some(c) = s.carousel.as_mut() {
                        c.start_navigation(s.selected, s.entries.len());
                    }
                    let next = (0..s.entries.len())
                        .map(|_| {
                            s.selected = step(Some(s.selected), reverse, s.entries.len());
                            s.selected
                        })
                        .find(|&i| s.entries[i].window.as_ref().is_some_and(IsAlive::alive));
                    if next.is_some() {
                        return;
                    }
                    if !s.desktops.is_empty() {
                        s.desktop_focus = Some((self.desk_number() - 1) as usize);
                        return;
                    }
                }
            }
            self.finish_switcher(false);
        }
        self.open_switcher(reverse, false);
    }

    fn open_switcher(&mut self, reverse: bool, overview: bool) {
        let tasks = self.switching_order();
        if tasks.is_empty() && !overview {
            return;
        }
        let Some(output) = self
            .space
            .output_under(self.pointer.current_location())
            .next()
            .or_else(|| self.space.outputs().next())
            .cloned()
        else {
            return;
        };
        let Some(geo) = self.space.output_geometry(&output) else {
            return;
        };
        let selected = step(tasks.iter().position(|t| t.2), reverse, tasks.len());
        let desktop_focus = tasks
            .is_empty()
            .then_some((self.desk_number() - 1) as usize);
        let desktops = if overview {
            (1..=self.desk_count())
                .map(|desk| Entry {
                    window: self.desktop_preview(desk),
                    title: format!("Desktop {desk}"),
                    app: desk.to_string(),
                    minimized: false,
                    desktop: Some(self.desk_number() == desk),
                    cache: UserDataMap::new(),
                })
                .collect()
        } else {
            Vec::new()
        };
        let entries = tasks.into_iter().map(Entry::new).collect();
        let dim = SolidColorBuffer::new(geo.size, [0.018, 0.015, 0.043, 0.61]);
        let cfg = self.effects;
        let carousel = (!overview && cfg.alt_style == 0 && geo.size.w >= 240 && geo.size.h >= 200)
            .then(|| {
                Carousel::new(
                    self.input_preferences.accent,
                    cfg.alt_size,
                    if cfg.animations { cfg.alt_motion } else { 0 },
                )
            });
        *output
            .user_data()
            .get_or_insert(Overlay::default)
            .0
            .borrow_mut() = Some(Switcher {
            entries,
            selected,
            desktops,
            desktop_focus,
            dim,
            carousel,
            backdrop: if overview { 1 } else { cfg.alt_backdrop },
            wheel: 0.,
            cached_slots: Vec::new(),
        });
        self.policy.overview = overview;
        self.policy.switching = Some(output);
    }

    pub fn finish_switcher(&mut self, commit: bool) {
        self.policy.overview = false;
        let Some(output) = self.policy.switching.take() else {
            return;
        };
        let Some(mut s) = output
            .user_data()
            .get::<Overlay>()
            .and_then(|slot| slot.0.take())
        else {
            return;
        };
        if commit {
            s.prune();
            if let Some(desktop) = s.desktop_focus {
                self.switch_desk((desktop + 1) as u8);
            } else if let Some(window) = s
                .entries
                .get(s.selected)
                .and_then(|entry| entry.window.as_ref())
            {
                self.select_task(window);
            }
            // Let the active Wayland drag see the new destination even when
            // the pointer did not move between Alt-up and releasing the file.
            if self.dnd_icon.is_some() {
                let pointer = self.pointer.clone();
                let location = pointer.current_location();
                let under = self.surface_under(location);
                pointer.motion(
                    self,
                    under,
                    &MotionEvent {
                        location,
                        serial: SERIAL_COUNTER.next_serial(),
                        time: self.clock.now().as_millis(),
                    },
                );
                pointer.frame(self);
            }
        }
    }

    pub(crate) fn switcher_scroll(&mut self, amount: f64) {
        let movement = self.policy.switching.as_ref().and_then(|output| {
            let mut slot = output.user_data().get::<Overlay>()?.0.borrow_mut();
            let s = slot.as_mut()?;
            if !amount.is_finite() || amount == 0. {
                return None;
            }
            if s.wheel.signum() != amount.signum() {
                s.wheel = 0.;
            }
            s.wheel += amount;
            if s.wheel.abs() < 12. {
                return None;
            }
            s.wheel %= 12.;
            Some(amount < 0.)
        });
        if let Some(reverse) = movement {
            self.step_switcher(reverse);
        }
    }

    pub(crate) fn close_switcher_selection(&self) {
        let Some(slot) = self
            .policy
            .switching
            .as_ref()
            .and_then(|output| output.user_data().get::<Overlay>())
        else {
            return;
        };
        let target = slot
            .0
            .borrow()
            .as_ref()
            .filter(|s| s.desktop_focus.is_none())
            .and_then(|s| s.entries.get(s.selected))
            .and_then(|e| e.window.clone());
        if let Some(window) = target.filter(IsAlive::alive) {
            window.request_close();
        }
    }

    pub(crate) fn pick_switcher(&mut self, button: u32) {
        let hit = self.policy.switching.as_ref().and_then(|output| {
            let geo = self.space.output_geometry(output)?;
            let pos = self.pointer.current_location().to_i32_round() - geo.loc;
            let mut slot = output.user_data().get::<Overlay>()?.0.borrow_mut();
            let s = slot.as_mut()?;
            let overview = !s.desktops.is_empty();
            if button != 0x110 && (button != 0x112 || overview) {
                return None;
            }
            if overview {
                if let Some(idx) = desktop_layout(geo.size, s.desktops.len())
                    .iter()
                    .position(|r| r.contains(pos))
                {
                    s.desktop_focus = Some(idx);
                    return Some(false);
                }
            }
            let (idx, close) = if let Some(c) = &s.carousel {
                c.hit(pos)?
            } else {
                let (idx, _) = layout(window_area(geo.size, s.desktops.len()), s.entries.len(), s.selected)
                    .into_iter()
                    .find(|(_, rect)| rect.contains(pos))?;
                (idx, false)
            };
            if close || button == 0x112 {
                if let Some(win) = s.entries.get(idx)?.window.as_ref().filter(|w| w.alive()) {
                    win.request_close();
                }
                return Some(true);
            }
            s.selected = idx;
            s.desktop_focus = None;
            Some(false)
        });
        if hit != Some(true) {
            self.finish_switcher(hit.is_some());
        }
    }
}

pub(crate) fn render<R>(
    output: &Output,
    renderer: &mut R,
    elements: &mut Vec<OutputRenderElements<R, WindowRenderElement<R>>>,
) where
    R: Renderer + ImportAll + ImportMem,
    R::TextureId: Clone + 'static,
{
    let Some(slot) = output.user_data().get::<Overlay>() else {
        return;
    };
    let mut slot = slot.0.borrow_mut();
    let Some(s) = slot.as_mut() else { return };
    let Some(mode) = output.current_mode() else {
        return;
    };
    let scale = output.current_scale().fractional_scale();
    let size = output
        .current_transform()
        .transform_size(mode.size)
        .to_f64()
        .to_logical(scale)
        .to_i32_round();
    let behavior = ConstrainBehavior {
        reference: ConstrainReference::BoundingBox,
        behavior: ConstrainScaleBehavior::Fit,
        align: ConstrainAlign::CENTER,
    };
    s.prune();
    if let Some(c) = &mut s.carousel {
        if s.entries.is_empty() || size.w < 220 || size.h < 190 {
            return;
        }
        let scene = c.scene(size, s.selected, s.entries.len(), Instant::now());
        // Limit GPU-side card memory to the currently drawn neighborhood.
        s.cached_slots.retain(|&idx| {
            let visible = c.visible().iter().any(|tile| tile.index == idx);
            if !visible {
                s.entries[idx].cache = UserDataMap::new();
            }
            visible
        });
        for tile in c.visible() {
            if !s.cached_slots.contains(&tile.index) {
                s.cached_slots.push(tile.index);
            }
            let entry = &s.entries[tile.index];
            if let Some(window) = entry
                .window
                .as_ref()
                .filter(|w| w.alive() && !w.bbox().is_empty())
            {
                elements.extend(constrain_space_element(
                    renderer,
                    window,
                    tile.preview.loc,
                    tile.alpha,
                    scale,
                    tile.preview,
                    behavior,
                ));
            }
            let active = (tile.index == s.selected).then_some((tile.index, s.entries.len()));
            if let Some(card) = cached_frame(
                &entry.cache,
                renderer,
                tile.frame,
                scene.intrinsic,
                scale,
                tile.alpha,
                active.map(|(idx, _)| idx),
                |density| frame::carousel(scene.intrinsic, density, entry, active, c.accent),
            ) {
                elements.push(OutputRenderElements::Card(card));
            }
        }
        if s.backdrop == 0 {
            if let Some(panel) = cached_frame(
                &c.panel,
                renderer,
                scene.panel,
                scene.panel_size,
                scale,
                scene.alpha,
                None,
                |density| frame::panel(scene.panel_size, density, c.accent),
            ) {
                elements.push(OutputRenderElements::Card(panel));
            }
        }
        if s.backdrop != 2 {
            let a = if s.backdrop == 1 { 0.65 } else { 0.28 };
            s.dim.update(size, [0.012, 0.013, 0.024, a]);
            elements.push(OutputRenderElements::Dim(
                SolidColorRenderElement::from_buffer(
                    &s.dim,
                    (0, 0),
                    scale,
                    scene.alpha,
                    Kind::Unspecified,
                ),
            ));
        }
        return;
    }
    let area = window_area(size, s.desktops.len());
    let windows = layout(area, s.entries.len(), s.selected)
        .into_iter()
        .map(|(i, rect)| {
            (
                &s.entries[i],
                rect,
                s.desktop_focus.is_none() && i == s.selected,
            )
        });
    let desktops = s
        .desktops
        .iter()
        .zip(desktop_layout(size, s.desktops.len()))
        .enumerate()
        .map(|(i, (entry, rect))| (entry, rect, s.desktop_focus == Some(i)));
    for (entry, rect, selected) in windows.chain(desktops) {
        if rect.size.w < 26 || rect.size.h < 80 {
            continue;
        }
        if let Some(window) = entry.window.as_ref().filter(|w| w.alive()) {
            let preview = Rect::new(
                rect.loc + Point::from((12, 41)),
                (rect.size.w - 24, rect.size.h - 54).into(),
            );
            if !window.bbox().is_empty() {
                elements.extend(constrain_space_element(
                    renderer,
                    window,
                    preview.loc,
                    1.0,
                    scale,
                    preview,
                    behavior,
                ));
            }
        } else if entry.desktop.is_none() {
            continue;
        }
        if let Some(card) = entry.card(renderer, rect, scale, selected) {
            elements.push(OutputRenderElements::Card(card));
        }
    }
    if s.backdrop == 2 {
        return;
    }
    s.dim.resize(size);
    elements.push(OutputRenderElements::Dim(
        SolidColorRenderElement::from_buffer(&s.dim, (0, 0), scale, 1.0, Kind::Unspecified),
    ));
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn switcher_steps_and_wraps() {
        assert_eq!(step(None, false, 3), 0);
        assert_eq!(step(Some(0), false, 3), 1);
        assert_eq!(step(Some(2), false, 3), 0);
        assert_eq!(step(Some(0), true, 3), 2);
        assert_eq!(step(Some(0), true, 1), 0);
    }
    #[test]
    fn desktop_strip_and_windows_never_overlap() {
        for dimensions in [
            (320, 220),
            (640, 480),
            (1366, 768),
            (1920, 1080),
            (3840, 2160),
        ] {
            let size = dimensions.into();
            for n in 1..=9 {
                let area = window_area(size, n);
                let strip = desktop_layout(size, n);
                assert_eq!(strip.len(), n);
                for &card in &strip {
                    assert!(card.size.w >= 26 && card.size.h >= 80);
                    assert_eq!(card.intersection(Rect::from_size(size)), Some(card));
                    assert_eq!(strip.iter().filter(|r| r.overlaps(card)).count(), 1);
                    assert!(!card.overlaps(Rect::from_size(area)));
                }
            }
            assert_eq!(window_area(size, 0), size);
        }
    }

    #[test]
    fn selection_is_visible_on_every_page() {
        for size in [(320, 220), (800, 600), (1920, 1080), (2560, 1440)] {
            let size = Dimensions::from(size);
            for count in [1, 3, 5, 23, 41] {
                for cursor in 0..count {
                    let cards = layout(size, count, cursor);
                    assert!(cards.iter().any(|(i, _)| *i == cursor));
                    for (_, rect) in &cards {
                        assert!(rect.size.w > 24 && rect.size.h > 54);
                        assert_eq!(rect.intersection(Rect::from_size(size)), Some(*rect));
                        assert_eq!(
                            cards
                                .iter()
                                .filter(|(_, other)| other.overlaps(*rect))
                                .count(),
                            1
                        );
                    }
                }
            }
        }
    }
}
