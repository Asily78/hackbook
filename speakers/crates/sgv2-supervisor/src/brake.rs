// SPDX-License-Identifier: MIT

//! How loud the speakers may be right now: the lowest of three limits.
//!
//! 1. What the installer has released, step by step. Nothing written: 20 dB down.
//! 2. What the amplifiers' own temperature allows. This is a measurement, while the
//!    protection only calculates: it also catches a protection that is wrong.
//! 3. No temperature while sound plays: 20 dB down until there is one.
//!
//! The driver stops everything at 100 C by itself. This brake is there so that it
//! never comes to that.

/// Without a release from the installer, and without a temperature.
pub const CAREFUL_DB: u32 = 20;
/// The amplifier reports degrees Celsius plus this. 0: not measured yet.
const RAW_OFFSET: i64 = 93;
const WARM_C: i64 = 75;
const HOT_C: i64 = 92;
const COOL_C: i64 = 70;
/// Louder again by one decibel after this many ticks (20 ms each).
const UP_TICKS: u32 = 50;
/// Ticks of sound without a temperature before that counts.
const BLIND_TICKS: u32 = 50;

#[derive(Default)]
pub struct Brake {
    amps: usize,
    down: u32,
    wait: u32,
    blind: u32,
    hot: bool,
}

impl Brake {
    /// `amps`: how many amplifiers this Mac has. One that does not report at all counts like one without a temperature.
    pub fn new(amps: usize) -> Self {
        Brake { amps, ..Default::default() }
    }

    /// `None`: silent. Otherwise the decibels below full.
    pub fn tick(&mut self, released: Option<u32>, raw: impl Iterator<Item = u32>, playing: bool) -> Option<u32> {
        let (mut top, mut all, mut seen) = (None, true, 0);
        for r in raw {
            seen += 1;
            // More than 200 C or less than -40 C is no measurement
            match i64::from(r) - RAW_OFFSET {
                c @ -40..=200 if r != 0 => top = Some(top.map_or(c, |t: i64| t.max(c))),
                _ => all = false,
            }
        }
        self.blind = if playing && (!all || seen < self.amps || top.is_none()) { self.blind.saturating_add(1) } else { 0 };
        let mut want = if self.blind >= BLIND_TICKS { CAREFUL_DB } else { 0 };
        if let Some(c) = top {
            if c >= HOT_C {
                self.hot = true;
            } else if c < COOL_C {
                self.hot = false;
            }
            // 1 dB for every degree
            want = want.max((c - WARM_C).max(0) as u32);
        }
        if want >= self.down {
            (self.down, self.wait) = (want, 0);
        } else {
            self.wait += 1;
            if self.wait >= UP_TICKS {
                (self.down, self.wait) = (self.down - 1, 0);
            }
        }
        (!self.hot).then(|| self.down.max(released.map_or(CAREFUL_DB, |r| r.min(60))))
    }
}

/// After a fault: the first one takes the release back, the second one turns the speakers off
/// until the installer has tested them again.
pub fn after_fault(before: u32) -> (u32, bool) {
    let now = before.saturating_add(1);
    (now, now >= 2)
}

#[cfg(test)]
mod tests {
    use super::*;
    fn at(b: &mut Brake, c: i64, ticks: u32) -> Option<u32> {
        let mut r = None;
        for _ in 0..ticks {
            r = b.tick(Some(0), [(c + 93) as u32; 4].into_iter(), true);
        }
        r
    }

    #[test]
    fn full_only_when_released() {
        let mut b = Brake::default();
        assert_eq!(b.tick(None, [120; 4].into_iter(), true), Some(20));
        assert_eq!(b.tick(Some(10), [120; 4].into_iter(), true), Some(10));
        assert_eq!(b.tick(Some(0), [120; 4].into_iter(), true), Some(0));
        assert_eq!(b.tick(Some(u32::MAX), [120; 4].into_iter(), true), Some(60));
    }

    #[test]
    fn warm_is_quieter_at_once_and_louder_slowly() {
        let mut b = Brake::default();
        assert_eq!(at(&mut b, 75, 1), Some(0));
        assert_eq!(at(&mut b, 80, 1), Some(5));
        assert_eq!(at(&mut b, 91, 1), Some(16));
        assert_eq!(at(&mut b, 60, 49), Some(16));
        assert_eq!(at(&mut b, 60, 1), Some(15));
        assert_eq!(at(&mut b, 60, 15 * 50), Some(0));
    }

    #[test]
    fn hot_is_silent_until_it_is_cool() {
        let mut b = Brake::default();
        assert_eq!(at(&mut b, 92, 1), None);
        assert_eq!(at(&mut b, 71, 5000), None);
        assert!(at(&mut b, 69, 1).is_some());
    }

    #[test]
    fn one_hot_amplifier_is_enough() {
        let mut b = Brake::default();
        assert_eq!(b.tick(Some(0), [120, 120, 173, 120].into_iter(), true), Some(5));
    }

    #[test]
    fn no_temperature_is_careful() {
        let mut b = Brake::default();
        for _ in 0..49 {
            assert_eq!(b.tick(Some(0), [120, 0, 120, 120].into_iter(), true), Some(0));
        }
        assert_eq!(b.tick(Some(0), [120, 0, 120, 120].into_iter(), true), Some(20));
        let mut quiet = Brake::default();
        for _ in 0..500 {
            assert_eq!(quiet.tick(Some(0), [0; 4].into_iter(), false), Some(0));
        }
    }

    #[test]
    fn a_missing_amplifier_is_careful() {
        let mut b = Brake::new(4);
        for _ in 0..49 {
            assert_eq!(b.tick(Some(0), [120; 3].into_iter(), true), Some(0));
        }
        assert_eq!(b.tick(Some(0), [120; 3].into_iter(), true), Some(20));
        // All are back: louder again, one decibel after the other
        for _ in 0..20 * 50 {
            b.tick(Some(0), [120; 4].into_iter(), true);
        }
        assert_eq!(b.tick(Some(0), [120; 4].into_iter(), true), Some(0));
    }

    #[test]
    fn two_faults_turn_them_off() {
        assert_eq!(after_fault(0), (1, false));
        assert_eq!(after_fault(1), (2, true));
        assert_eq!(after_fault(u32::MAX), (u32::MAX, true));
    }
}
