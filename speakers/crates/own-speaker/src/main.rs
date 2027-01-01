// SPDX-License-Identifier: GPL-3.0-or-later
//! The sound of this Mac. Android plays into a loop; from there the sound goes to the headphones, or through the
//! protection to the speakers. The kernel only opens the speakers for 30 ms at a time, and a second thread asks for that
//! again only while the protection works, the amplifiers report no fault and nothing is late. Whatever ends this
//! program also ends the sound of the speakers.
mod pcm;
use pcm::{Pace, Pcm};
use sgv2_core::Health;
use sgv2_supervisor::brake::Brake;
use sgv2_supervisor::kernel::{Kernel, Macaudio, Recorder, GAIN_CONTROL_SUFFIX};
use sgv2_supervisor::lease::{Observation, Regrant};
use sgv2_supervisor::machine::{blob_full_scales, Amp, Machine};
use sgv2_supervisor::supervise::{Event, Expect, Supervisor};
use sgv2_engine::{engine::Engine, page::EnginePage};
use std::fs;
use std::io::Write;
use std::os::fd::AsRawFd;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering::SeqCst};
use std::time::{Duration, Instant};

const N: usize = 480;
const BAD: u32 = Health::FAILSAFE | Health::NO_PARAMS | Health::CHANNEL_MISMATCH | Health::MODEL_FAULT;
/// Never louder than this below full, in decibels, until these speakers have proven themselves
const TOP: u32 = 6;
/// The six speakers of the 15-inch Mac: hardly anybody has heard them with this yet, so they stay at half of that
const TOP_LARGE: u32 = 12;
const FIRST: u32 = 20;
const STATE: &str = "/metadata/own-speaker";

#[derive(Default)]
struct Shared { beat: AtomicU64, healthy: AtomicBool, demand: AtomicBool, granted: AtomicBool, dead: AtomicBool, faults: AtomicU32, down: AtomicU32, hot: AtomicU32 }
static S: Shared = Shared { beat: AtomicU64::new(0), healthy: AtomicBool::new(false), demand: AtomicBool::new(false), granted: AtomicBool::new(false), dead: AtomicBool::new(false), faults: AtomicU32::new(0), down: AtomicU32::new(60), hot: AtomicU32::new(0) };

fn now() -> u64 {
    let mut t = libc::timespec { tv_sec: 0, tv_nsec: 0 };
    // SAFETY: a live structure.
    unsafe { libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut t) };
    t.tv_sec as u64 * 1_000_000_000 + t.tv_nsec as u64
}
fn say(s: &str) {
    println!("{s}");
    if let Ok(mut f) = fs::OpenOptions::new().write(true).open("/dev/kmsg") { let _ = f.write_all(format!("<4>hackbook: speaker: {s}\n").as_bytes()); }
}
fn number(name: &str) -> Option<u32> { fs::read_to_string(format!("{STATE}/{name}")).ok()?.trim().parse().ok() }
fn keep(name: &str, v: u32) {
    let (t, p) = (format!("{STATE}/{name}.new"), format!("{STATE}/{name}"));
    let _ = fs::File::create(&t).and_then(|mut f| { writeln!(f, "{v}")?; f.sync_all() }).and_then(|()| fs::rename(&t, &p));
}
/// The microphones are a card of their own with nearly the same name, so the whole name counts
fn card(id: &str) -> Option<u32> { (0..8).find(|c| fs::read_to_string(format!("/proc/asound/card{c}/id")).is_ok_and(|s| s.trim() == id)) }
fn fifo(prio: i32) {
    // SAFETY: a live structure.
    unsafe { libc::sched_setscheduler(0, libc::SCHED_FIFO | 0x4000_0000, &libc::sched_param { sched_priority: prio }) };
}
/// Headphones in the jack
struct Jack(Option<fs::File>);
impl Jack {
    fn find() -> Jack {
        for e in 0..32 {
            let Ok(s) = fs::read_to_string(format!("/sys/class/input/event{e}/device/capabilities/sw")) else { continue };
            if u64::from_str_radix(s.trim(), 16).unwrap_or(0) & 4 != 0 { return Jack(fs::File::open(format!("/dev/input/event{e}")).ok()); }
        }
        Jack(None)
    }
    fn inside(&self) -> bool {
        let Some(f) = &self.0 else { return false };
        let mut b = [0u8; 8];
        // SAFETY: EVIOCGSW with the size of the buffer.
        (unsafe { libc::ioctl(f.as_raw_fd(), (2u32 << 30 | 8 << 16 | 0x45 << 8 | 0x1b) as _, b.as_mut_ptr()) }) >= 0 && b[0] & 4 != 0
    }
}
/// What the amplifiers measure themselves, as the brake expects it
fn heat() -> Vec<u32> {
    let Ok(d) = fs::read_dir("/sys/class/hwmon") else { return vec![] };
    d.flatten().filter(|e| fs::read_to_string(e.path().join("name")).is_ok_and(|n| n.contains("tas27") || n.contains("sn012776")))
        .map(|e| fs::read_to_string(e.path().join("temp1_input")).ok().and_then(|s| s.trim().parse::<i64>().ok()).map_or(0, |m| (m / 1000 + 93).max(0) as u32)).collect()
}

fn guard(mut k: Box<dyn Kernel + Send>, expect: Expect, pretend: bool) {
    fifo(60);
    let (mut sup, mut again, mut problem) = (Supervisor::new(expect), Regrant::default(), String::new());
    let (mut next, mut shut) = (Instant::now(), 0u32);
    loop {
        next += Duration::from_millis(10);
        std::thread::sleep(next.saturating_duration_since(Instant::now()));
        if Instant::now() > next + Duration::from_millis(50) { next = Instant::now(); }
        let t = now();
        let fresh = t.saturating_sub(S.beat.load(SeqCst)) < 45_000_000;
        let obs = Observation { heartbeat_fresh: fresh, plugin_ok: S.healthy.load(SeqCst), links_ok: true, carrier_ok: true, pcm_owner_ok: true, pcm_state_ok: true,
            route_ok: true, amps_ok: true, demand: S.demand.load(SeqCst) && !again.holding(t) && !S.dead.load(SeqCst) };
        let was = sup.granted();
        let asked = obs.demand;
        match sup.tick(obs, k.as_mut()) {
            Ok(Event::Granted) => { again.granted(t); static ONCE: AtomicBool = AtomicBool::new(false); if !ONCE.swap(true, SeqCst) { say("the speakers are open"); } }
            Ok(Event::Released { why }) => { again.released(t, true); if !(why.plugin_ok && why.amps_ok) { S.faults.fetch_add(1, SeqCst); } say(&format!("taken back: beat {} sound {} amplifiers {}", why.heartbeat_fresh, why.plugin_ok, why.amps_ok)); }
            // The kernel always refuses the first time after a sleep. Nothing was open then, so nothing went wrong
            Ok(Event::Lapsed) if !was => { again.released(t, false); },
            Ok(Event::Lapsed) => { again.released(t, true); S.faults.fetch_add(1, SeqCst); say("the permission ran out"); }
            Ok(Event::Idle) => { again.released(t, false); again.idle(); }
            Ok(_) => {}
            Err(_) => { S.granted.store(false, SeqCst); S.dead.store(true, SeqCst); say("the kernel took the speakers away"); return; }
        }
        S.granted.store(sup.granted(), SeqCst);
        // Nobody else would tell why nothing is heard
        shut = if asked && !sup.granted() { shut + 1 } else { 0 };
        if shut == 100 { say(&format!("sound waits, the speakers stay closed: beat {fresh}, sound {}, kernel {:?}", S.healthy.load(SeqCst), k.speaker_route())); }
        if let Some(f) = sup.latched_fault() { if !S.dead.swap(true, SeqCst) { S.faults.fetch_add(100, SeqCst); say(&format!("off: {f}")); } }
        let p = sup.problem().unwrap_or("").to_owned();
        if p != problem { if !p.is_empty() { say(&p); } problem = p; }
        if pretend && was != sup.granted() { say(if was { "pretended: closed" } else { "pretended: open" }); }
    }
}

/// How loud: slowly up from very quiet, and down again when the amplifiers get warm
fn loudness(pretend: bool, top: u32, amps: usize) {
    let mut brake = Brake::new(amps);
    let (mut level, mut good, mut step) = (number("level").unwrap_or(FIRST).clamp(top, FIRST), 0u32, 0u32);
    let mut faults = S.faults.load(SeqCst);
    loop {
        std::thread::sleep(Duration::from_millis(20)); step += 1;
        let playing = S.granted.load(SeqCst);
        static HEAT: std::sync::Mutex<Vec<u32>> = std::sync::Mutex::new(Vec::new());
        if step % 5 == 1 && playing { *HEAT.lock().unwrap() = if pretend { vec![133; amps] } else { heat() }; }
        let raw = HEAT.lock().unwrap().clone();
        S.hot.store(raw.iter().copied().max().unwrap_or(0).saturating_sub(93), SeqCst);
        S.down.store(brake.tick(Some(level), raw.iter().copied(), playing).unwrap_or(200), SeqCst);
        let f = S.faults.load(SeqCst);
        if f != faults {
            // A fault of an amplifier counts for the next starts too: after the second one the speakers stay off
            if f - faults >= 100 { keep("faults", number("faults").unwrap_or(0) + 1); }
            (faults, good, level) = (f, 0, FIRST); keep("level", level);
        } else if playing && raw.len() >= amps && raw.iter().all(|&r| r > 0 && r < 93 + 65) {
            good += 1;
            if good == 1500 { for n in ["playing", "starts"] { let _ = fs::remove_file(format!("{STATE}/{n}")); } }
            if good >= 3000 && level > top { good = 1501; level = level.saturating_sub(2).max(top); keep("level", level); say(&format!("{level} dB below full from now on, the amplifiers are at {} C", S.hot.load(SeqCst))); }
        }
    }
}

struct Voice { engine: Engine, page: EnginePage, buf: Vec<f32>, gain: f32 }
impl Voice {
    fn load(blob: Vec<u8>, board: &str) -> Voice {
        let channels = sgv2_core::blob::Header::parse(&blob).map_or(4, |(h, _)| h.channels as usize);
        let mut v = Voice { engine: Engine::from_blob_safe_stack(Some(blob), Some(board.into()), channels, 48000), page: EnginePage::new_in_memory(), buf: vec![0.0; N * channels], gain: 0.0 };
        v.engine.attach_and_restore(&v.page); v
    }
    /// The speakers cooled down while nothing played
    fn wake(&mut self) {
        if let Some((rec, t)) = self.page.header().saved.read_raw() { self.page.provide(&rec, t, self.engine.params_crc()); }
        if !self.engine.attach_and_restore(&self.page) { self.engine.reset_audio(None); }
        self.gain = 0.0;
    }
    fn work(&mut self, stereo: &[i32], out: &mut [i32], down: u32) -> u32 {
        let ch = self.engine.channels(); let frames = stereo.len() / 2;
        self.buf.fill(0.0);
        for f in 0..frames { for c in 0..2 { self.buf[f * ch + c] = (stereo[f * 2 + c] << 8 >> 8) as f32 / 8_388_608.0; } }
        let h = self.engine.process_in_place_f32(&mut self.buf[..frames * ch], frames, Some(&self.page)).0;
        let want = if h & BAD != 0 || down >= 100 { 0.0 } else { 10f32.powf(-(down as f32) / 20.0) };
        for f in 0..frames {
            // Down within milliseconds, up within half a second
            self.gain = if want < self.gain { self.gain + (want - self.gain) * 0.01 } else { self.gain + (want - self.gain) * 0.0001 };
            for c in 0..ch { out[f * ch + c] = ((self.buf[f * ch + c] * self.gain).clamp(-1.0, 1.0) * 8_388_607.0) as i32; }
        }
        h
    }
}

#[derive(PartialEq, Clone, Copy, Debug)]
enum To { Nothing, Jack, Speakers }

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let get = |n: &str| a.iter().position(|x| x == n).and_then(|i| a.get(i + 1)).cloned();
    let pretend = a.iter().any(|x| x == "--pretend");
    let blob = get("--params").and_then(|p| fs::read(p).ok());
    if let Some(f) = get("--check") { return check(blob.expect("params"), &get("--board").unwrap_or("j813".into()), &f); }
    let _ = fs::create_dir_all(STATE);
    // Another version starts from the beginning
    let id = blob.as_deref().map_or(0, |b| b.iter().fold(env!("CARGO_PKG_VERSION").len() as u32 + 1, |h, &x| h.wrapping_mul(31).wrapping_add(x.into())));
    if number("id") != Some(id) { for n in ["level", "faults", "starts", "playing"] { let _ = fs::remove_file(format!("{STATE}/{n}")); } keep("id", id); }
    // SAFETY: no pointers.
    unsafe { libc::mlockall(libc::MCL_CURRENT | libc::MCL_FUTURE) };
    let mut mac = None;
    for _ in 0..get("--wait").and_then(|w| w.parse().ok()).unwrap_or(60) { mac = card("AppleJ813").or_else(|| card("AppleJ815")); if mac.is_some() || pretend { break; } std::thread::sleep(Duration::from_secs(1)); }
    let (board, id): (&'static str, &'static str) = if card("AppleJ815").is_some() { ("j815", "AppleJ815") } else { ("j813", "AppleJ813") };
    let Some(from) = card("Loopback") else { say("no loop"); std::process::exit(1) };
    // The end the system asks for is not a bad one
    extern "C" fn end(_: i32) { unsafe { libc::unlink(c"/metadata/own-speaker/playing".as_ptr()); libc::_exit(0) } }
    // SAFETY: the handler only calls what is allowed in one.
    unsafe { libc::signal(libc::SIGTERM, end as *const () as libc::sighandler_t) };
    let mut broken = number("starts").unwrap_or(0);
    if number("playing").is_some() { broken += 1; keep("starts", broken); keep("level", FIRST); let _ = fs::remove_file(format!("{STATE}/playing")); say(&format!("the last start ended while it played ({broken})")); }
    let mut voice = None;
    'speakers: {
        let Some(blob) = blob.filter(|_| mac.is_some() || pretend) else { say("no speakers"); break 'speakers };
        if number("faults").unwrap_or(0) >= 2 { say("left out, an amplifier reported a fault twice"); break 'speakers }
        // Somebody may have turned the Mac off while it played. So they stay off for this start only, and the next one tries again
        if broken >= 2 { keep("starts", 1); say("left out for this start, the last two ended while it played"); break 'speakers }
        let scales = match blob_full_scales(&blob) { Ok(s) => s, Err(e) => { say(&e); break 'speakers } };
        let v = Voice::load(blob, board);
        if let Some(e) = v.engine.load_error() { say(&format!("no protection: {e:?}")); break 'speakers }
        let n = v.engine.channels();
        if !pretend && n != if board == "j815" { 6 } else { 4 } { say(&format!("speakers left out: settings for {n} of them")); break 'speakers }
        let k: Box<dyn Kernel + Send> = if pretend { let mut r = Recorder::healthy(n); r.route = Some("Secondary".into()); Box::new(r) } else {
            match Macaudio::open(mac.unwrap()) {
                Ok(mut k) => {
                    match k.take_interface() { Ok(_) => {} Err(e) => { say(&format!("the kernel keeps the speakers: {e:?}")); break 'speakers } }
                    match k.declare_crossover(true) { Ok(_) => {} Err(e) => { say(&format!("crossover: {e:?}")); break 'speakers } }
                    let g = k.levels(GAIN_CONTROL_SUFFIX).map(|l| l.iter().map(|x| x.centi_db.unwrap_or(-1)).collect::<Vec<_>>());
                    say(&format!("protection is ours, amplifiers {g:?}, tuning {scales:?} mV, way {:?}", k.speaker_route()));
                    Box::new(k)
                }
                Err(e) => { say(&format!("no protection in the kernel: {e:?}")); break 'speakers }
            }
        };
        let expect = Expect::new(&Machine { board, card_id: id, amps: n, amp: Amp::Sn012776 }, scales, "Secondary");
        S.healthy.store(true, SeqCst); S.beat.store(now(), SeqCst);
        std::thread::spawn(move || guard(k, expect, pretend));
        std::thread::spawn(move || if board == "j815" { loudness(pretend, TOP_LARGE, n) } else { loudness(pretend, TOP, 1) });
        voice = Some(v);
    }
    fifo(50);
    let mut jack = Jack::find();
    let mut pace = Pace::open(from);
    let mut source = None;
    let (mut way, mut out): (To, Option<Pcm>) = (To::Nothing, None);
    let (mut quiet, mut turn, mut fails, mut mean) = (u32::MAX / 2, 0u32, 0u32, 0f64);
    let mut wait_until = 0u64;
    let mut heard = (0u32, 0u32, 0u32);
    let mut told = 0;
    say(&format!("jack {}, {}", if jack.0.is_some() { "found" } else { "missing" }, if jack.inside() { "headphones in" } else { "empty" }));
    let (mut stereo, mut late) = (vec![0i32; N * 2], 0);
    loop {
        let Some(src) = &source else {
            match Pcm::open(from, 1, false, 2, N, 8) { Ok(p) => source = Some(p), Err(e) => { late += 1; if late == 25 { say(&format!("no loop from Android: {e}")); } std::thread::sleep(Duration::from_millis(200)) } }
            continue;
        };
        if src.read(&mut stereo).is_err() { if src.prepare().is_err() { source = None; } std::thread::sleep(Duration::from_millis(5)); S.beat.store(now(), SeqCst); continue; }
        S.beat.store(now(), SeqCst); turn = turn.wrapping_add(1);
        quiet = if stereo.iter().any(|&s| s << 8 != 0) { 0 } else { quiet.saturating_add(1) };
        if turn % 500 == 0 && jack.0.is_none() { jack = Jack::find(); }
        let mut want = if quiet > 300 { To::Nothing } else if mac.is_some() && jack.inside() { To::Jack } else if voice.is_some() && !S.dead.load(SeqCst) { To::Speakers } else { To::Nothing };
        if now() < wait_until { want = To::Nothing; }
        if want != way {
            told += 1; if told < 40 { say(&format!("sound goes to {want:?}")); }
            if let Some(p) = out.take() { p.stop(); }
            if way == To::Speakers { let _ = fs::remove_file(format!("{STATE}/playing")); }
            S.demand.store(want == To::Speakers, SeqCst); way = want;
        }
        let (c, d, ch) = match way { To::Nothing => continue, To::Jack => (mac.unwrap(), 0, 2), To::Speakers => {
            if !S.granted.load(SeqCst) { if let Some(p) = out.take() { p.stop(); } continue }
            if pretend { (from, 0, 4) } else { (mac.unwrap(), 1, voice.as_ref().unwrap().engine.channels()) } } };
        let r = (|| -> std::io::Result<()> {
            let first = out.is_none();
            if first {
                if pretend && way == To::Speakers { out = Some(Pcm::open(from, 1, true, 4, N, 4)?); } else { out = Some(Pcm::open(c, d, true, ch, N, 4)?); }
                mean = 0.0;
                if way == To::Speakers {
                    voice.as_mut().unwrap().wake();
                    if number("playing").is_none() && fails == 0 && turn != 0 { static ONCE: AtomicBool = AtomicBool::new(false); if !ONCE.swap(true, SeqCst) { keep("playing", 1); } }
                }
            }
            let mut sent = 0;
            let p = out.as_ref().unwrap();
            if first { p.write(&vec![0; ch * N * 2])?; p.start()?; }
            if way == To::Jack { p.write(&stereo)?; } else {
                let v = voice.as_mut().unwrap();
                let mut b = vec![0i32; N * ch];
                let h = v.work(&stereo, &mut b, S.down.load(SeqCst));
                S.healthy.store(h & BAD == 0, SeqCst);
                sent = b.iter().map(|&s| s.unsigned_abs()).max().unwrap_or(0);
                p.write(&b)?;
            }
            let d = p.delay()? as f64;
            if way == To::Speakers {
                let top = |b: &[i32]| b.iter().map(|&s| (s << 8 >> 8).unsigned_abs()).max().unwrap_or(0);
                (heard.0, heard.1, heard.2) = (heard.0.max(top(&stereo)), heard.1.max(sent), heard.2 + 1);
                if heard.2 == 300 { let db = |v: u32| 20.0 * (f64::from(v.max(1)) / 8_388_607.0).log10(); say(&format!("three seconds played: Android {:.0} dB, speakers {:.0} dB, {} dB below full, {d:.0} frames ahead", db(heard.0), db(heard.1), S.down.load(SeqCst))); }
            }
            mean = if mean == 0.0 { d } else { mean + (d - mean) * 0.01 };
            if turn % 50 == 0 { if let Some(pc) = &mut pace { pc.set(100_000 + ((mean - 2.0 * N as f64) / 4.0).clamp(-300.0, 300.0) as i64); } }
            Ok(())
        })();
        if let Err(e) = r {
            if let Some(p) = out.take() { p.stop(); }
            fails += 1; if fails < 20 || fails % 100 == 0 { say(&format!("{way:?}: {e}")); }
            if fails % 5 == 0 { wait_until = now() + 2_000_000_000; }
        } else if turn % 6000 == 0 {
            fails = 0;
            if let Some(v) = &voice { if way == To::Speakers { say(&format!("playing, {} dB below full, coils {:.0} C, amplifiers {} C, {:.0} frames ahead", S.down.load(SeqCst), v.engine.hottest(), S.hot.load(SeqCst), mean)); } }
        }
    }
}

/// Without a sound card: a tone, noise and silence through everything, and what each speaker gets
fn check(blob: Vec<u8>, board: &str, what: &str) {
    println!("tuning {:?} mV", blob_full_scales(&blob));
    let mut v = Voice::load(blob, board);
    println!("error {:?}, {} channels, late by {}, voicing {}", v.engine.load_error(), v.engine.channels(), v.engine.latency_frames(), v.engine.has_voicing());
    let ch = v.engine.channels();
    let secs: usize = 20;
    for part in what.split(',') {
        let hz: f64 = part.parse().unwrap_or(0.0);
        let (mut st, mut b, mut top, mut sum, mut bad, mut seed) = (vec![0i32; N * 2], vec![0i32; N * ch], vec![0f64; ch], vec![0f64; ch], 0u32, 1u32);
        let t = Instant::now(); let mut worst = Duration::ZERO;
        for k in 0..secs * 100 {
            for f in 0..N { for c in 0..2 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let x = if hz > 0.0 { ((k * N + f) as f64 * hz / 48000.0 * std::f64::consts::TAU).sin() } else { f64::from(seed as i32) / 2147483648.0 };
                st[f * 2 + c] = if c == 0 { (x * 8_388_607.0) as i32 } else { 0 };
            } }
            let one = Instant::now(); bad |= v.work(&st, &mut b, 0); worst = worst.max(one.elapsed());
            if k > secs * 50 { for f in 0..N { for c in 0..ch { let x = f64::from(b[f * ch + c]) / 8_388_607.0; top[c] = top[c].max(x.abs()); sum[c] += x * x; } } }
        }
        let el = t.elapsed();
        println!("{part:>6}: left only, full; dB {:?} peak {:?} hottest {:.0} C, health {bad:#x}, {:.1} % of the time, worst {:.2} ms",
            sum.iter().map(|s| (10.0 * (s / (secs * 50 - 1) as f64 / N as f64 + 1e-20).log10()).round()).collect::<Vec<_>>(), top.iter().map(|x| (x * 100.0).round() / 100.0).collect::<Vec<_>>(),
            v.engine.hottest(), el.as_secs_f64() * 100.0 / secs as f64, worst.as_secs_f64() * 1e3);
        v.engine = { let e = v.engine; e };
    }
}
