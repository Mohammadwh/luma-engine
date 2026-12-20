use std::{io::Read, time::Duration};

use smithay::input::pointer::{CursorIcon, CursorImageStatus};
use tracing::warn;
use xcursor::{
    parser::{parse_xcursor, Image},
    CursorTheme,
};

static FALLBACK_CURSOR_DATA: &[u8] = include_bytes!("../resources/cursor.rgba");

pub struct Cursor {
    icons: Vec<Image>,
    resize: [Vec<Image>; 4],
    size: u32,
}

impl Cursor {
    pub fn load() -> Cursor {
        let name = std::env::var("XCURSOR_THEME")
            .ok()
            .unwrap_or_else(|| "default".into());
        let size = std::env::var("XCURSOR_SIZE")
            .ok()
            .and_then(|s| s.parse().ok())
            .unwrap_or(24);

        Self::themed(&name, size)
    }

    pub fn themed(name: &str, size: u32) -> Cursor {
        let theme = CursorTheme::load(name);
        let icons = load_icon(&theme, CursorIcon::Default)
            .map_err(|err| warn!("Unable to load xcursor: {}, using fallback cursor", err))
            .unwrap_or_else(|_| {
                vec![Image {
                    size: 32,
                    width: 64,
                    height: 64,
                    xhot: 1,
                    yhot: 1,
                    delay: 1,
                    pixels_rgba: Vec::from(FALLBACK_CURSOR_DATA),
                    pixels_argb: vec![], //unused
                }]
            });

        // Prefer two-ended arrows. Some older Xcursor themes only provide
        // directional icons, while minimal desktops may have no theme at all.
        let resize = RESIZE_ICONS.map(|names| {
            names
                .into_iter()
                .find_map(|icon| load_icon(&theme, icon).ok())
                .unwrap_or_else(|| vec![fallback_resize(names[0])])
        });
        Cursor {
            icons,
            resize,
            size: size.clamp(1, 512),
        }
    }

    pub fn get_image(&self, scale: u32, time: Duration) -> Image {
        frame(
            time.as_millis() as u32,
            self.size.saturating_mul(scale),
            &self.icons,
        )
    }

    pub fn for_output(
        &self,
        status: &CursorImageStatus,
        scale: i32,
        time: Duration,
    ) -> (Image, i32) {
        let icons = match status {
            CursorImageStatus::Named(icon) => RESIZE_ICONS
                .iter()
                .position(|row| row.contains(icon))
                .map(|index| &self.resize[index]),
            _ => None,
        }
        .unwrap_or(&self.icons);
        let scale = scale.max(1);
        let image = frame(
            time.as_millis() as u32,
            self.size.saturating_mul(scale as u32),
            icons,
        );
        // Do not shrink a 1x-only fallback when the output requests 2x.
        let density = (image.size as f64 / self.size as f64).round() as i32;
        (image, density.clamp(1, scale))
    }
}

const RESIZE_ICONS: [[CursorIcon; 3]; 4] = {
    use CursorIcon::*;
    [
        [EwResize, EResize, WResize],
        [NsResize, NResize, SResize],
        [NwseResize, NwResize, SeResize],
        [NeswResize, NeResize, SwResize],
    ]
};

// A small high-contrast, centered arrow for installations without Xcursor assets.
fn fallback_resize(axis: CursorIcon) -> Image {
    let mut pixels = vec![0; 24 * 24 * 4];
    for y in -10i32..=10 {
        for x in -10i32..=10 {
            let (u, v) = match axis {
                CursorIcon::NsResize => (y, x),
                CursorIcon::NwseResize => (x + y, x - y),
                CursorIcon::NeswResize => (x - y, x + y),
                _ => (x, y),
            };
            let diagonal = matches!(axis, CursorIcon::NwseResize | CursorIcon::NeswResize);
            let end = if diagonal { 12 } else { 9 };
            let d = end - u.abs();
            let outline = d >= -1 && (v.abs() <= 1 || (d <= 5 && (v.abs() - d).abs() <= 2));
            if outline {
                let white = d >= 0 && (v == 0 || (d <= 4 && v.abs() == d));
                let i = ((y + 12) * 24 + x + 12) as usize * 4;
                pixels[i..i + 4].copy_from_slice(&if white { [255; 4] } else { [0, 0, 0, 255] });
            }
        }
    }
    Image {
        size: 24,
        width: 24,
        height: 24,
        xhot: 12,
        yhot: 12,
        delay: 0,
        pixels_rgba: pixels,
        pixels_argb: Vec::new(),
    }
}

fn nearest_images(size: u32, images: &[Image]) -> impl Iterator<Item = &Image> {
    // Follow the nominal size of the cursor to choose the nearest
    let nearest_image = images
        .iter()
        .min_by_key(|image| (size as i32 - image.size as i32).abs())
        .unwrap();

    images.iter().filter(move |image| {
        image.width == nearest_image.width && image.height == nearest_image.height
    })
}

fn frame(mut millis: u32, size: u32, images: &[Image]) -> Image {
    let total = nearest_images(size, images).fold(0, |acc, image| acc + image.delay);
    if total == 0 {
        return nearest_images(size, images).next().unwrap().clone();
    }
    millis %= total;

    for img in nearest_images(size, images) {
        if millis < img.delay {
            return img.clone();
        }
        millis -= img.delay;
    }

    unreachable!()
}

#[derive(thiserror::Error, Debug)]
enum Error {
    #[error("Theme has no default cursor")]
    NoDefaultCursor,
    #[error("Error opening xcursor file: {0}")]
    File(#[from] std::io::Error),
    #[error("Failed to parse XCursor file")]
    Parse,
}

fn load_icon(theme: &CursorTheme, icon: CursorIcon) -> Result<Vec<Image>, Error> {
    let icon_path = std::iter::once(icon.name())
        .chain(icon.alt_names().iter().copied())
        .find_map(|name| theme.load_icon(name))
        .ok_or(Error::NoDefaultCursor)?;
    let mut cursor_file = std::fs::File::open(icon_path)?;
    let mut cursor_data = Vec::new();
    cursor_file.read_to_end(&mut cursor_data)?;
    parse_xcursor(&cursor_data)
        .filter(|images| !images.is_empty())
        .ok_or(Error::Parse)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resize_shapes_keep_their_axis_and_center_on_scaled_outputs() {
        let cursor = Cursor {
            icons: vec![fallback_resize(CursorIcon::EwResize)],
            resize: RESIZE_ICONS.map(|row| vec![fallback_resize(row[0])]),
            size: 24,
        };
        for (index, row) in RESIZE_ICONS.iter().enumerate() {
            let expected = &cursor.resize[index][0];
            for icon in row {
                let status = CursorImageStatus::Named(*icon);
                let (image, scale) = cursor.for_output(&status, 2, Duration::ZERO);
                assert_eq!(scale, 1);
                assert_eq!(&image, expected);
                assert_eq!(
                    (image.xhot, image.yhot),
                    (image.width / 2, image.height / 2)
                );
            }
            for other in &cursor.resize[..index] {
                assert_ne!(&other[0], expected);
            }
        }
    }
}
