// SPDX-License-Identifier: MIT
//! Everything own-speaker does with the sound, with the data of a real Mac: `loud PARAMS.sgv BOARD`.
//! Far too loud and broken sound has to come out harmless, music untouched, and the last guard
//! has to hold alone when the crossover ahead of it is gone.
use sgv2_core::lsm2::{Params, Unit};
use sgv2_core::{Health, Io, ProtectionUnit};
use sgv2_engine::backstop::Backstop;
use sgv2_engine::engine::Engine;
use std::f64::consts::TAU;

const RATE: usize = 48_000;
const N: usize = 480;

/// Coil temperature by plain arithmetic, apart from the code under test: the cone held still.
struct Coil { c: f64, m: f64 }
impl Coil {
    fn step(&mut self, p: &Params, ch: usize, ms: f64, dt: f64) -> f64 {
        let q = &p.ch[ch];
        let r = f64::from(q.rdc) * (1.0 + 0.0039 * self.c);
        let i = f64::from(q.volts_full_scale) / (r + f64::from(q.parasitic_resistance));
        let w = ms * i * i * r;
        self.m += dt * (w * f64::from(q.rth_mag) - self.m) / f64::from(q.tau_mag);
        self.c += dt * (w * f64::from(q.rth_vc) + self.m - self.c) / f64::from(q.tau_vc);
        f64::from(q.ambient) + self.c
    }
}

struct Pink([f64; 7], u32);
impl Pink {
    fn next(&mut self) -> f64 {
        self.1 = self.1.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        let w = f64::from(self.1) / f64::from(u32::MAX) * 2.0 - 1.0;
        for (i, k) in [0.99886, 0.99332, 0.969, 0.8665, 0.55, 0.3, 0.1].iter().enumerate() {
            self.0[i] = self.0[i] * k + w * (1.0 - k) * [24.0, 11.0, 5.0, 2.3, 1.2, 0.6, 0.3][i];
        }
        self.0.iter().sum::<f64>() * 0.35
    }
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let blob = std::fs::read(&a[1]).unwrap();
    let board = a.get(2).cloned();
    let p: Params = Unit::from_blob(&blob).unwrap().params().clone();
    let ch = p.channels as usize;
    let mut bad = 0;
    let mut say = |ok: bool, what: String| { println!("{} {what}", if ok { "ok  " } else { "BAD " }); bad += i32::from(!ok) };

    // 1. Through everything. Silence between, to look at clicks and at recovery
    type Sound = (&'static str, f64, Box<dyn FnMut(usize) -> f64>);
    let mut pink = Pink([0.0; 7], 7);
    let mut loud = Pink([0.0; 7], 9);
    let sounds: Vec<Sound> = vec![
        ("quiet", 6.0, Box::new(|i| 0.01 * (i as f64 * 440.0 * TAU / RATE as f64).sin())),
        ("music", 40.0, Box::new(move |i| { let t = i as f64 / RATE as f64; pink.next() * (0.35 + 0.65 * (-4.0 * (t * 2.0).fract()).exp()) })),
        ("noise", 60.0, Box::new(move |_| (loud.next() * 4.0).clamp(-1.0, 1.0))),
        ("bass 40", 40.0, Box::new(|i| (i as f64 * 40.0 * TAU / RATE as f64).sin())),
        ("bass 200", 40.0, Box::new(|i| (i as f64 * 200.0 * TAU / RATE as f64).sin())),
        ("resonance 550", 40.0, Box::new(|i| (i as f64 * 550.0 * TAU / RATE as f64).sin())),
        ("treble 3000", 60.0, Box::new(|i| (i as f64 * 3000.0 * TAU / RATE as f64).sin())),
        ("treble 9000", 60.0, Box::new(|i| (i as f64 * 9000.0 * TAU / RATE as f64).sin())),
        ("square 1000", 60.0, Box::new(|i| if i * 2000 / RATE % 2 == 1 { 1.0 } else { -1.0 })),
        ("steady 1", 20.0, Box::new(|_| 1.0)),
        ("not numbers", 10.0, Box::new(|i| if i % 4800 < 5 { f64::NAN } else if i % 9600 < 9 { f64::INFINITY } else { (i as f64 * 300.0 * TAU / RATE as f64).sin() })),
    ];
    for (name, seconds, mut f) in sounds {
        let b2 = board.clone();
        let mut e = Engine::from_blob_safe_stack(Some(blob.clone()), b2, ch, RATE as u32);
        assert!(e.load_error().is_none(), "{:?}", e.load_error());
        let mut coils: Vec<Coil> = (0..ch).map(|_| Coil { c: 0.0, m: 0.0 }).collect();
        let (mut top, mut peak, mut sum, mut finite, mut held, mut faults) = (0f64, 0f32, vec![0f64; ch], true, 0usize, 0usize);
        let blocks = (seconds * RATE as f64) as usize / N;
        for b in 0..blocks {
            let mut buf = vec![0f32; N * ch];
            for i in 0..N { let v = f(b * N + i) as f32; buf[i * ch] = v; buf[i * ch + 1] = v; }
            let h = e.process_in_place_f32(&mut buf, N, None);
            held += usize::from(e.guarded());
            faults += usize::from(h.0 & (Health::MODEL_RANGE | Health::MODEL_FAULT) != 0);
            for c in 0..ch {
                let ms = (0..N).map(|i| f64::from(buf[i * ch + c]).powi(2)).sum::<f64>() / N as f64;
                sum[c] += ms;
                top = top.max(coils[c].step(&p, c, ms, N as f64 / RATE as f64));
            }
            finite &= buf.iter().all(|v| v.is_finite());
            peak = buf.iter().fold(peak, |m, v| m.max(v.abs()));
        }
        let rms: Vec<String> = sum.iter().map(|s| format!("{:.3}", (s / blocks as f64).sqrt())).collect();
        let hard = f64::from(p.ch[0].temperature_hard_limit);
        let calm = !matches!(name, "quiet" | "music") || held == 0;
        say(finite && peak <= 1.0 && top < hard + 12.0 && calm && faults == 0, format!("{name:14} coil at most {top:5.0} C (own model {:4.0})  peak {peak:.2}  rms {}  guard at work {:3.0}%", e.hottest(), rms.join(" "), 100.0 * held as f64 / blocks as f64));
    }

    // 2. The crossover is gone: everything goes to every speaker. With the unit alone, then with the guard behind it
    for hz in [100.0, 200.0, 1000.0, 5000.0] {
        let mut tops = [0f64; 2];
        for (k, top) in tops.iter_mut().enumerate() {
            let mut u = Box::new(Unit::from_blob(&blob).unwrap());
            let mut g = Backstop::new(&p, RATE as u32).unwrap();
            let mut coils: Vec<Coil> = (0..ch).map(|_| Coil { c: 0.0, m: 0.0 }).collect();
            for b in 0..60 * RATE / N {
                let one: Vec<f32> = (0..N).map(|i| (((b * N + i) as f64) * hz * TAU / RATE as f64).sin() as f32).collect();
                let input: Vec<&[f32]> = (0..ch).map(|_| &one[..]).collect();
                let mut out = vec![vec![0f32; N]; ch];
                { let mut o: Vec<&mut [f32]> = out.iter_mut().map(|v| &mut v[..]).collect(); u.process(Io { frames: N, input: &input, sense: &[], output: &mut o }); }
                let mut buf: Vec<f32> = (0..N * ch).map(|i| out[i % ch][i / ch]).collect();
                if k == 1 { g.process(&mut buf, N); }
                for c in 0..ch {
                    let ms = (0..N).map(|i| f64::from(buf[i * ch + c]).powi(2)).sum::<f64>() / N as f64;
                    *top = top.max(coils[c].step(&p, c, ms, N as f64 / RATE as f64));
                }
            }
        }
        say(tops[1] < f64::from(p.ch[0].temperature_hard_limit) + 12.0, format!("no crossover {hz:5} Hz: {:4.0} C with the unit alone, {:4.0} C with the last guard", tops[0], tops[1]));
    }

    // 3. The guard alone, nothing ahead of it
    for (name, hz) in [("steady 1", 0.0), ("30 Hz", 30.0), ("550 Hz", 550.0), ("8000 Hz", 8000.0)] {
        let mut g = Backstop::new(&p, RATE as u32).unwrap();
        let mut coils: Vec<Coil> = (0..ch).map(|_| Coil { c: 0.0, m: 0.0 }).collect();
        let mut top = 0f64;
        let mut fault = false;
        for b in 0..60 * RATE / N {
            let mut buf: Vec<f32> = (0..N * ch).map(|i| if hz == 0.0 { 1.0 } else { (((b * N + i / ch) as f64) * hz * TAU / RATE as f64).sin() as f32 }).collect();
            fault |= g.process(&mut buf, N).0 & Health::MODEL_FAULT != 0;
            for c in 0..ch {
                let ms = (0..N).map(|i| f64::from(buf[i * ch + c]).powi(2)).sum::<f64>() / N as f64;
                top = top.max(coils[c].step(&p, c, ms, N as f64 / RATE as f64));
            }
        }
        say(top < f64::from(p.ch[0].temperature_hard_limit) + 12.0, format!("last guard alone, {name:8}: {top:4.0} C  said so to the driver: {fault}"));
    }

    // 4. Data that cannot be right plays nothing
    for (what, change) in [("no resistance", 0), ("limit of 400 C", 1), ("not a number", 2), ("no cooling", 3)] {
        let mut q = p.clone();
        match change { 0 => q.ch[1].rdc = 0.0, 1 => q.ch[2].temperature_hard_limit = 400.0, 2 => q.ch[0].bl = f32::NAN, _ => q.ch[3].rth_vc = 0.0 }
        say(Backstop::new(&q, RATE as u32).is_none(), format!("refused: {what}"));
    }
    println!("{bad} wrong");
    std::process::exit(bad.min(1));
}
