// SPDX-License-Identifier: MIT

//! The last guard before the amplifiers, on its own model of every speaker.
//!
//! The protection unit follows macOS, and macOS may turn a hot speaker down by
//! 12 dB at most: it relies on the crossover ahead of it. If anything ahead of
//! the unit is wrong (bass reaches a tweeter, say), 12 dB is not enough. This
//! guard shares no code and no state with the unit. It reads the same
//! data of the Mac, works out heat and movement from the samples that really
//! leave, and has no lower bound: it goes down to silence.
//!
//! The six speakers of the 15-inch Mac come with heat data only (`spp3`). There
//! it guards the heat; the crossover ahead of the unit limits the movement.
//!
//! With healthy sound it does nothing, which `transparent_for_music` checks.

use sgv2_core::lsm2::{ChannelParams, Params};
use sgv2_core::spp3;
use sgv2_core::{HandOff, Health, MAX_CHANNELS};

/// Copper: resistance per kelvin.
const ALPHA: f64 = 0.0039;
/// Turning down starts this far below the hard limit of the tuning.
const KNEE_K: f64 = 5.0;
const DB_PER_K: f64 = 3.0;
/// Beyond the hard limit by this much: silence until the coil has cooled down.
const TRIP_K: f64 = 10.0;
const COOL_K: f64 = 40.0;
/// Movement allowed beyond the limit of the tuning, which the unit already keeps.
const TRAVEL: f64 = 1.25;
/// Rise over ambient a speaker is given when nobody knows how warm it is.
const UNKNOWN_K: f64 = 25.0;
const HEAT_EVERY: u32 = 32;

/// Coil and cone on a voltage: trapezoidal rule, so it is stable at any rate.
#[derive(Clone, Copy)]
struct Cone {
    a: [[f64; 2]; 2],
    b: [f64; 2],
    x: f64,
    u: f64,
}

impl Cone {
    fn new(rate: f64, r: f64, bl: f64, m: f64, rms: f64, k: f64) -> Self {
        // x' = u, u' = (Bl/R V - (rms + Bl^2/R) u - k x) / m
        let h = 0.5 / rate;
        let (kk, d, f) = (k / m, (rms + bl * bl / r) / m, bl / r / m);
        let det = 1.0 + h * d + h * h * kk;
        // (I - hA)^-1 (I + hA) and (I - hA)^-1 h B, for V(n) + V(n-1)
        let inv = [[(1.0 + h * d) / det, h / det], [-h * kk / det, 1.0 / det]];
        let p = [[1.0, h], [-h * kk, 1.0 - h * d]];
        let mut a = [[0.0; 2]; 2];
        for i in 0..2 {
            for j in 0..2 {
                a[i][j] = inv[i][0] * p[0][j] + inv[i][1] * p[1][j];
            }
        }
        Cone { a, b: [inv[0][1] * h * f, inv[1][1] * h * f], x: 0.0, u: 0.0 }
    }
    fn step(&mut self, two: f64) {
        let (x, u) = (self.x, self.u);
        self.x = self.a[0][0] * x + self.a[0][1] * u + self.b[0] * two;
        self.u = self.a[1][0] * x + self.a[1][1] * u + self.b[1] * two;
    }
}

struct Channel {
    volts: f64,
    r: f64,
    lead: f64,
    bl: f64,
    rth: [f64; 2],
    alpha: f64,
    /// The saved coil rise does not contain the one of the magnet.
    apart: bool,
    keep: [f64; 2],
    ambient: f64,
    hard: f64,
    travel: f64,
    moves: Cone,
    draws: Cone,
    last_in: f64,
    last_out: f64,
    heat: f64,
    samples: u32,
    coil: f64,
    magnet: f64,
    calm: f64,
    travel_gain: f64,
    out: bool,
}

pub struct Backstop {
    ch: Vec<Channel>,
    down: f64,
    up: f64,
    travel_up: f64,
    /// It has turned something down by a decibel or more.
    pub works: bool,
}

fn sane(p: &ChannelParams) -> bool {
    let within = |v: f32, lo: f32, hi: f32| v.is_finite() && v >= lo && v <= hi;
    within(p.volts_full_scale, 1.0, 30.0)
        && within(p.rdc, 1.0, 40.0)
        && within(p.parasitic_resistance, 0.0, 2.0)
        && within(p.disp_rdc, 1.0, 40.0)
        && within(p.bl, 1e-3, 20.0)
        && within(p.disp_bl, 1e-3, 20.0)
        && within(p.mms_kg, 1e-6, 0.1)
        && within(p.disp_mms_kg, 1e-6, 0.1)
        && within(p.rms, 0.0, 100.0)
        && within(p.disp_rms, 0.0, 100.0)
        && within(p.kms, 10.0, 1e6)
        && within(p.disp_kms, 10.0, 1e6)
        && within(p.rth_vc, 0.1, 2000.0)
        && within(p.rth_mag, 0.1, 2000.0)
        && within(p.tau_vc, 0.01, 1000.0)
        && within(p.tau_mag, 0.01, 10_000.0)
        && within(p.ambient, 0.0, 80.0)
        && within(p.temperature_hard_limit, 85.0, 160.0)
        && within(p.displacement_limit, 1e-6, 5e-3)
}

impl Backstop {
    /// `None` when the data cannot be right. Then nothing may play.
    pub fn new(p: &Params, rate: u32) -> Option<Self> {
        let n = p.channels as usize;
        if n == 0 || n > MAX_CHANNELS || !(8_000..=192_000).contains(&rate) || !p.ch[..n].iter().all(sane) {
            return None;
        }
        let fs = f64::from(rate);
        let ch = p.ch[..n]
            .iter()
            .map(|c| {
                let f = f64::from;
                let dt = f64::from(HEAT_EVERY) / fs;
                Channel {
                    volts: f(c.volts_full_scale),
                    r: f(c.rdc),
                    lead: f(c.parasitic_resistance),
                    bl: f(c.bl),
                    rth: [f(c.rth_vc), f(c.rth_mag)],
                    alpha: ALPHA,
                    apart: false,
                    keep: [(-dt / f(c.tau_vc)).exp(), (-dt / f(c.tau_mag)).exp()],
                    ambient: f(c.ambient),
                    hard: f(c.temperature_hard_limit),
                    travel: f(c.displacement_limit) * TRAVEL,
                    moves: Cone::new(fs, f(c.disp_rdc), f(c.disp_bl), f(c.disp_mms_kg), f(c.disp_rms), f(c.disp_kms)),
                    draws: Cone::new(fs, f(c.rdc) + f(c.parasitic_resistance), f(c.bl), f(c.mms_kg), f(c.rms), f(c.kms)),
                    last_in: 0.0,
                    last_out: 0.0,
                    heat: 0.0,
                    samples: 0,
                    coil: UNKNOWN_K,
                    magnet: UNKNOWN_K,
                    calm: 1.0,
                    travel_gain: 1.0,
                    out: false,
                }
            })
            .collect();
        let per = |s: f64| 1.0 - (-1.0 / (fs * s)).exp();
        Some(Backstop { ch, down: per(0.005), up: per(0.5), travel_up: per(0.2), works: false })
    }

    /// For a tuning with heat data only. Every volt counts as heat: what the
    /// moving cone gives back is unknown, and leaving it out is the safe side.
    pub fn heat_only(p: &spp3::Params, rate: u32) -> Option<Self> {
        let n = p.channels as usize;
        let within = |v: f32, lo: f32, hi: f32| v.is_finite() && v >= lo && v <= hi;
        if n == 0 || n > MAX_CHANNELS || !(8_000..=192_000).contains(&rate) || !within(p.thermal_ambient_temp, 0.0, 80.0) {
            return None;
        }
        let good = |c: &spp3::ChannelParams| {
            within(c.ag, 1.0, 30.0)
                && within(c.reb_ref, 1.0, 40.0)
                && within(c.rshunt + c.rampout, 0.0, 2.0)
                && within(c.t_sett_vc, 0.1, 2000.0)
                && within(c.t_sett_mg, 0.1, 2000.0)
                && within(c.tau_tvc, 0.01, 1000.0)
                && within(c.tau_tmg, 0.01, 10_000.0)
                && within(c.temperature_limit, 85.0, 160.0)
        };
        if !p.ch[..n].iter().all(good) {
            return None;
        }
        let fs = f64::from(rate);
        let dt = f64::from(HEAT_EVERY) / fs;
        let f = f64::from;
        let still = Cone { a: [[0.0; 2]; 2], b: [0.0; 2], x: 0.0, u: 0.0 };
        let ch = p.ch[..n]
            .iter()
            .map(|c| Channel {
                volts: f(c.ag),
                r: f(c.reb_ref),
                lead: f(c.rshunt) + f(c.rampout),
                bl: 0.0,
                rth: [f(c.t_sett_vc), f(c.t_sett_mg)],
                alpha: 0.0,
                apart: true,
                keep: [(-dt / f(c.tau_tvc)).exp(), (-dt / f(c.tau_tmg)).exp()],
                ambient: f(p.thermal_ambient_temp),
                hard: f(c.temperature_limit),
                travel: f64::INFINITY,
                moves: still,
                draws: still,
                last_in: 0.0,
                last_out: 0.0,
                heat: 0.0,
                samples: 0,
                coil: UNKNOWN_K,
                magnet: UNKNOWN_K,
                calm: 1.0,
                travel_gain: 1.0,
                out: false,
            })
            .collect();
        let per = |s: f64| 1.0 - (-1.0 / (fs * s)).exp();
        Some(Backstop { ch, down: per(0.005), up: per(0.5), travel_up: per(0.2), works: false })
    }

    /// How warm the speakers are from the last stream, cooled down since.
    pub fn warm(&mut self, rec: &HandOff, _age_s: f64) {
        // The age is left out on purpose: too warm is the safe side.
        for (c, n) in self.ch.iter_mut().zip(&rec.node) {
            if n[0].is_finite() && n[1].is_finite() {
                c.magnet = n[1].clamp(0.0, 400.0);
                c.coil = if c.apart { n[0].max(0.0) + n[1].max(0.0) } else { n[0].max(n[1]) }.clamp(0.0, 400.0);
            }
        }
    }

    /// The hottest coil, in degrees Celsius.
    pub fn hottest(&self) -> f64 {
        self.ch.iter().map(|c| c.ambient + c.coil).fold(0.0, f64::max)
    }

    /// Interleaved samples on their way to the amplifiers. Real-time safe.
    pub fn process(&mut self, buf: &mut [f32], frames: usize) -> Health {
        let n = self.ch.len();
        self.works = false;
        let mut bits = 0u32;
        for (at, c) in self.ch.iter_mut().enumerate() {
            for f in 0..frames {
                let Some(s) = buf.get_mut(f * n + at) else { break };
                let mut v = f64::from(*s);
                if !v.is_finite() {
                    v = 0.0;
                    bits |= Health::MODEL_RANGE;
                }
                v = v.clamp(-1.0, 1.0);

                // Movement, from the sound as it comes in
                c.moves.step((v + c.last_in) * c.volts);
                c.last_in = v;
                let far = c.moves.x.abs();
                let want = if far > c.travel { c.travel / far } else { 1.0 };
                c.travel_gain = if want < c.travel_gain { want } else { c.travel_gain + (want - c.travel_gain) * self.travel_up };

                // Heat, from the sound as it leaves
                let t = c.ambient + c.coil;
                if t >= c.hard + TRIP_K || !t.is_finite() {
                    c.out = true;
                } else if t < c.hard - COOL_K {
                    c.out = false;
                }
                let over = t - (c.hard - KNEE_K);
                let want = if c.out {
                    0.0
                } else if over > 0.0 {
                    10f64.powf(-over * DB_PER_K / 20.0)
                } else {
                    1.0
                };
                c.calm += (want - c.calm) * if want < c.calm { self.down } else { self.up };
                let out = if c.out && c.calm < 1e-4 { 0.0 } else { v * c.calm * c.travel_gain };
                c.draws.step((out + c.last_out) * c.volts);
                c.last_out = out;
                let amps = (out * c.volts - c.bl * c.draws.u) / (c.r + c.lead);
                let hot = c.r * (1.0 + c.alpha * c.coil);
                // A hot coil draws less: the current falls with its resistance
                let i = amps * (c.r + c.lead) / (hot + c.lead);
                c.heat += i * i * hot;
                c.samples += 1;
                if c.samples == HEAT_EVERY {
                    let w = c.heat / f64::from(HEAT_EVERY);
                    c.magnet = c.magnet * c.keep[1] + w * c.rth[1] * (1.0 - c.keep[1]);
                    c.coil = c.coil * c.keep[0] + (w * c.rth[0] + c.magnet) * (1.0 - c.keep[0]);
                    (c.heat, c.samples) = (0.0, 0);
                }
                *s = out as f32;
            }
            if !c.coil.is_finite() || !c.moves.x.is_finite() || !c.draws.u.is_finite() || !c.calm.is_finite() {
                // Never trust it again: a new stream starts anew
                c.out = true;
                (c.coil, c.calm) = (f64::MAX, 0.0);
                (c.moves.x, c.moves.u, c.draws.x, c.draws.u) = (0.0, 0.0, 0.0, 0.0);
            }
            self.works |= c.calm < 0.89 || c.travel_gain < 0.89;
            // It has to take far more than the unit should ever leave: the unit is wrong
            if c.calm < 0.4 || c.travel_gain < 0.4 {
                bits |= Health::MODEL_RANGE;
            }
            if c.out {
                bits |= Health::MODEL_FAULT;
            }
        }
        Health(bits)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn six() -> spp3::Params {
        let mut p = spp3::Params { channels: 6, thermal_ambient_temp: 50.0, ..Default::default() };
        for c in &mut p.ch[..6] {
            (c.ag, c.reb_ref, c.rshunt, c.rampout) = (11.89, 4.2, 0.0, 0.0);
            (c.t_sett_vc, c.t_sett_mg, c.tau_tvc, c.tau_tmg, c.temperature_limit) = (40.0, 26.0, 3.0, 35.0, 140.0);
        }
        p
    }
    /// Seconds of a 1 kHz tone on one speaker; the hottest coil on the way
    fn play(g: &mut Backstop, level: f32, on: usize, secs: usize) -> (f64, f32, Health) {
        let (mut most, mut last, mut h) = (0f64, 0f32, Health(0));
        for k in 0..secs * 100 {
            let mut b = vec![0f32; 480 * 6];
            for f in 0..480 { b[f * 6 + on] = level * ((k * 480 + f) as f32 * 1000.0 / 48000.0 * std::f32::consts::TAU).sin(); }
            h = g.process(&mut b, 480);
            most = most.max(g.hottest());
            last = b.iter().fold(0.0, |m, v| m.max(v.abs()));
        }
        (most, last, h)
    }

    #[test]
    fn heat_only_leaves_quiet_sound_alone() {
        let mut g = Backstop::heat_only(&six(), 48000).unwrap();
        let (_, last, h) = play(&mut g, 0.2, 1, 60);
        assert!((last - 0.2).abs() < 1e-3 && h.0 == 0 && !g.works);
    }
    #[test]
    fn heat_only_stops_what_the_unit_let_through() {
        for on in 0..6 {
            let mut g = Backstop::heat_only(&six(), 48000).unwrap();
            let (most, _, _) = play(&mut g, 1.0, on, 60);
            assert!(most < 155.0, "speaker {on}: {most}");
            assert!(g.works);
        }
    }
    #[test]
    fn heat_only_takes_over_a_hot_speaker() {
        let mut g = Backstop::heat_only(&six(), 48000).unwrap();
        let mut rec = HandOff::EMPTY;
        (rec.node[3][0], rec.node[3][1]) = (60.0, 45.0);
        g.warm(&rec, 0.0);
        assert!((g.hottest() - 155.0).abs() < 1e-9);
        assert!(play(&mut g, 1.0, 3, 1).2.0 & Health::MODEL_FAULT != 0);
    }
    #[test]
    fn heat_only_refuses_data_that_cannot_be_right() {
        for bad in [0.0, f32::NAN, 1e9] {
            let mut p = six(); p.ch[5].t_sett_vc = bad;
            assert!(Backstop::heat_only(&p, 48000).is_none());
            let mut p = six(); p.ch[2].temperature_limit = bad;
            assert!(Backstop::heat_only(&p, 48000).is_none());
        }
    }
}
