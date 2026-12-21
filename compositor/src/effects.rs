//! Versioned, shell-only preferences. Reject partial or malformed updates atomically.
//! Desk::setInputPreferences writes one unsigned big-endian word per setting.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct Effects {
    pub(crate) glass: bool,
    pub(crate) glass_strength: u8,
    pub(crate) animations: bool,
    pub(crate) motion_speed: u16,
    pub(crate) window_open: u8,
    pub(crate) window_minimize: u8,
    pub(crate) window_close: u8,
    pub(crate) window_switch: u8,
    pub(crate) bar_edge: u8,
    pub(crate) cursor_mode: u8,
    pub(crate) cursor_duration: u16,
    pub(crate) cursor_strength: u8,
    pub(crate) alt_style: u8,
    pub(crate) alt_size: u8,
    pub(crate) alt_backdrop: u8,
    pub(crate) alt_motion: u16,
    pub(crate) bar_height: u8,
    pub(crate) bar_hide: u8,
    pub(crate) glass_frost: u8,
    pub(crate) glass_rim: u8,
    pub(crate) bar_finish: u8,
    pub(crate) radius: u8,
}

impl Default for Effects {
    fn default() -> Self {
        Self {
            glass: false,
            glass_strength: 65,
            animations: true,
            motion_speed: 100,
            window_open: 2,
            window_minimize: 6,
            window_close: 2,
            window_switch: 1,
            bar_edge: 0,
            cursor_mode: 0,
            cursor_duration: 110,
            cursor_strength: 65,
            alt_style: 0,
            alt_size: 100,
            alt_backdrop: 0,
            alt_motion: 170,
            bar_height: 48,
            bar_hide: 0,
            glass_frost: 48,
            glass_rim: 68,
            bar_finish: 0,
            radius: 9,
        }
    }
}

impl Effects {
    pub(crate) fn parse(data: &[u8]) -> Option<Self> {
        let (&version, words) = data.split_first()?;
        if !matches!((version, words.len()), (1, 36) | (2, 44)) {
            return None;
        }
        let mut words = words.chunks_exact(2);
        let mut get = |min, max| {
            let bytes = words.next()?;
            let n = u16::from_be_bytes([bytes[0], bytes[1]]);
            (min..=max).contains(&n).then_some(n)
        };
        let mut effects = Self {
            glass: get(0, 1)? != 0,
            glass_strength: get(10, 100)? as u8,
            animations: get(0, 1)? != 0,
            motion_speed: get(40, 220)?,
            window_open: get(0, 8)? as u8,
            window_minimize: get(0, 6)? as u8,
            window_close: get(0, 8)? as u8,
            window_switch: get(0, 6)? as u8,
            bar_edge: get(0, 3)? as u8,
            cursor_mode: get(0, 3)? as u8,
            cursor_duration: get(30, 300)?,
            cursor_strength: get(10, 100)? as u8,
            alt_style: get(0, 1)? as u8,
            alt_size: get(60, 140)? as u8,
            alt_backdrop: get(0, 2)? as u8,
            alt_motion: get(0, 350)?,
            bar_height: get(44, 84)? as u8,
            bar_hide: get(0, 3)? as u8,
            ..Self::default()
        };
        if version == 2 {
            effects.glass_frost = get(0, 100)? as u8;
            effects.glass_rim = get(0, 100)? as u8;
            effects.bar_finish = get(0, 4)? as u8;
            effects.radius = get(0, 18)? as u8;
        }
        Some(effects)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn legacy_packet() -> Vec<u8> {
        let mut pkt = vec![1u8];
        for n in [
            0u16, 65, 1, 100, 2, 6, 2, 1, 0, 0, 110, 65, 0, 100, 0, 170, 48, 0,
        ] {
            pkt.extend(n.to_be_bytes());
        }
        pkt
    }

    #[test]
    fn preferences_have_a_fixed_version_size_and_range() {
        let mut pkt = legacy_packet();
        assert_eq!(Effects::parse(&pkt), Some(Effects::default()));
        for n in 0..pkt.len() {
            assert!(Effects::parse(&pkt[..n]).is_none());
        }
        for i in 0..pkt.len() {
            let mut bad = pkt.clone();
            bad[i] = 255;
            if i == 22 || i == 32 {
                continue;
            } // 255 ms is a valid duration.
            assert!(Effects::parse(&bad).is_none());
        }
        pkt[2] = 1;
        pkt[18] = 3;
        pkt[20] = 3;
        let updated = Effects::parse(&pkt).unwrap();
        assert!(updated.glass && updated.bar_edge == 3 && updated.cursor_mode == 3);
    }

    #[test]
    fn lift_and_focus_apply_only_to_open_and_close() {
        let mut pkt = legacy_packet();
        pkt[0] = 2;
        pkt.extend([0, 48, 0, 68, 0, 0, 0, 9]);
        pkt[10] = 7;
        pkt[14] = 8;
        let effects = Effects::parse(&pkt).unwrap();
        assert_eq!((effects.window_open, effects.window_close), (7, 8));
        for (index, bad_style) in [(10, 9), (12, 7), (14, 9), (16, 7)] {
            let mut invalid = pkt.clone();
            invalid[index] = bad_style;
            assert!(Effects::parse(&invalid).is_none());
        }
    }

    #[test]
    fn glass_controls_use_version_two_and_reject_partial_updates() {
        let mut pkt = legacy_packet();
        pkt[0] = 2;
        pkt.extend([0, 48, 0, 68, 0, 0, 0, 9]);
        assert_eq!(Effects::parse(&pkt), Some(Effects::default()));
        for n in 0..pkt.len() {
            assert!(Effects::parse(&pkt[..n]).is_none());
        }
        for version in [0, 1, 3] {
            pkt[0] = version;
            assert!(Effects::parse(&pkt).is_none());
        }
        pkt[0] = 2;
        for [frost, rim, finish, radius] in [[0, 0, 0, 0], [100, 100, 4, 18], [73, 21, 3, 6]] {
            pkt[37..].copy_from_slice(&[0, frost, 0, rim, 0, finish, 0, radius]);
            let cfg = Effects::parse(&pkt).unwrap();
            assert_eq!(
                [cfg.glass_frost, cfg.glass_rim, cfg.bar_finish, cfg.radius],
                [frost, rim, finish, radius]
            );
        }
        for (i, max) in [100, 100, 4, 18].into_iter().enumerate() {
            let mut bad = pkt.clone();
            bad[38 + 2 * i] = max + 1;
            assert!(Effects::parse(&bad).is_none());
            bad[38 + 2 * i] = 0;
            bad[37 + 2 * i] = 1;
            assert!(Effects::parse(&bad).is_none());
        }
        pkt.push(0);
        assert!(Effects::parse(&pkt).is_none());
    }
}
