// Copyright (c) 2026 The Aurora Silicon Contributors
// SPDX-License-Identifier: MIT

//! The engine page and lock-free thermal hand-off slots.
//!
//! Layout matches `sgv2-lv2::page` (LAYOUT 3):
//!   offset 0     PageHeader (one 4 KiB page; atomic heartbeat + handoff slots)
//!   offset 4096  Ring<Telemetry, RING>
//!
//! It lives in the memory of the program: the engine and its supervisor are two threads.

use core::sync::atomic::{fence, AtomicI32, AtomicU32, AtomicU64, Ordering};

use sgv2_core::ring::Ring;
use sgv2_core::{HandOff, Health, Telemetry, HANDOFF_NODES, MAX_CHANNELS};

pub const MAGIC: u64 = u64::from_le_bytes(*b"SGV2ENG1");
pub const LAYOUT: u32 = 3;
pub const RING: usize = 256;
pub const HEADER_BYTES: usize = 4096;
pub const PAGE_BYTES: usize = HEADER_BYTES + core::mem::size_of::<Ring<Telemetry, RING>>();

pub const AMPS_HELD: u32 = 1;
pub const AMPS_PLAYING: u32 = 2;
pub const AMPS_STALE_NS: u64 = 500_000_000;
pub const SENSE_BIND_STALE_NS: u64 = 500_000_000;
pub const DRIVE_CAP_STALE_NS: u64 = 500_000_000;

const SLOT_HEADER: usize = 4;
const SLOT_WORDS: usize = SLOT_HEADER + MAX_CHANNELS * HANDOFF_NODES + MAX_CHANNELS;

/// Seqlocked atomic thermal hand-off slot, wire-compatible with `sgv2_lv2::handoff::Slot`.
#[repr(C)]
pub struct Slot {
    seq: AtomicU64,
    words: [AtomicU64; SLOT_WORDS],
}

impl Default for Slot {
    fn default() -> Self {
        Self::new()
    }
}

impl Slot {
    pub const fn new() -> Self {
        Slot { seq: AtomicU64::new(0), words: [const { AtomicU64::new(0) }; SLOT_WORDS] }
    }

    /// Real-time safe publish with an explicit monotonic timestamp (`t_ns`).
    pub fn publish_at(&self, s: &HandOff, t_ns: u64) {
        let seq = self.seq.load(Ordering::Relaxed);
        if seq & 1 == 1 {
            return;
        }
        if self.seq.compare_exchange(seq, seq.wrapping_add(1), Ordering::Acquire, Ordering::Relaxed).is_err() {
            return;
        }
        fence(Ordering::Release);
        let w = &self.words;
        w[0].store(s.kind as u64, Ordering::Relaxed);
        w[1].store(s.channels as u64, Ordering::Relaxed);
        w[2].store(s.sample_rate as u64, Ordering::Relaxed);
        w[3].store(t_ns, Ordering::Relaxed);
        let mut idx = SLOT_HEADER;
        for ch in 0..MAX_CHANNELS {
            for n in 0..HANDOFF_NODES {
                w[idx].store(s.node[ch][n].to_bits(), Ordering::Relaxed);
                idx += 1;
            }
        }
        for ch in 0..MAX_CHANNELS {
            w[idx].store(s.gain[ch].to_bits(), Ordering::Relaxed);
            idx += 1;
        }
        self.seq.store(seq.wrapping_add(2), Ordering::Release);
    }

    /// Read the latest consistent record and its publish timestamp (`t_ns`).
    pub fn read(&self) -> Option<(HandOff, u64)> {
        self.read_raw()
    }

    /// Read the latest consistent record and its publish timestamp (`t_ns`).
    pub fn read_raw(&self) -> Option<(HandOff, u64)> {
        for _ in 0..8 {
            let s1 = self.seq.load(Ordering::Acquire);
            if s1 == 0 || s1 & 1 == 1 {
                return None;
            }
            let w = &self.words;
            let mut rec = HandOff::EMPTY;
            rec.kind = w[0].load(Ordering::Relaxed) as u32;
            rec.channels = w[1].load(Ordering::Relaxed) as u32;
            rec.sample_rate = w[2].load(Ordering::Relaxed) as u32;
            let t_ns = w[3].load(Ordering::Relaxed);
            let mut idx = SLOT_HEADER;
            for ch in 0..MAX_CHANNELS {
                for n in 0..HANDOFF_NODES {
                    rec.node[ch][n] = f64::from_bits(w[idx].load(Ordering::Relaxed));
                    idx += 1;
                }
            }
            for ch in 0..MAX_CHANNELS {
                rec.gain[ch] = f64::from_bits(w[idx].load(Ordering::Relaxed));
                idx += 1;
            }
            fence(Ordering::Acquire);
            let s2 = self.seq.load(Ordering::Acquire);
            if s1 == s2 {
                return Some((rec, t_ns));
            }
        }
        None
    }

    /// Latest record and its age in seconds relative to `now_ns`.
    pub fn latest_at(&self, now_ns: u64) -> Option<(HandOff, f64)> {
        let (rec, t_ns) = self.read_raw()?;
        let age_ns = now_ns.saturating_sub(t_ns);
        Some((rec, age_ns as f64 * 1e-9))
    }
}

/// Shared-memory page header. Layout matches `sgv2_lv2::page::PageHeader`.
#[repr(C)]
pub struct PageHeader {
    pub magic: AtomicU64,
    pub layout: AtomicU32,
    pub params_crc: AtomicU32,
    pub latency: AtomicU32,
    pub channels: AtomicU32,
    pub sense: AtomicU32,
    pub pid: AtomicU32,
    pub seq: AtomicU64,
    pub frames: AtomicU64,
    pub mono_ns: AtomicU64,
    pub health: AtomicU32,
    pub sense_delay: AtomicI32,
    pub min_gain_bits: AtomicU32,
    pub saved: Slot,
    pub provided: Slot,
    pub provided_crc: AtomicU32,
    pub amps: AtomicU32,
    pub amps_ns: AtomicU64,
    pub wake_frames: AtomicU32,
    pub wakes: AtomicU32,
    pub wake_overflow: AtomicU64,
    pub sense_bind_crc: AtomicU32,
    pub sense_bind_ns: AtomicU64,
    pub sense_bound: AtomicU32,
    pub drive_cap: AtomicU64,
    pub drive_cap_ns: AtomicU64,
    pub drive_cap_ack: AtomicU64,
}

const _: () = assert!(core::mem::size_of::<PageHeader>() <= HEADER_BYTES);

/// Monotonic nanoseconds
pub fn mono_ns() -> u64 {
    use std::sync::OnceLock;
    use std::time::Instant;
    static EPOCH: OnceLock<Instant> = OnceLock::new();
    let start = EPOCH.get_or_init(Instant::now);
    u64::try_from(start.elapsed().as_nanos()).unwrap_or(u64::MAX)
}

/// Alias matching `sgv2_lv2::handoff::boottime_ns` for shared `thermal` logic.
pub fn boottime_ns() -> u64 {
    mono_ns()
}

fn min_gain(t: &Telemetry, channels: usize) -> f32 {
    if channels == 0 {
        return t.channels.iter().map(|c| c.gain).filter(|g| g.is_finite()).fold(1.0f32, f32::min);
    }
    let mut m = 1.0f32;
    for c in &t.channels[..channels.min(t.channels.len())] {
        if !c.gain.is_finite() {
            return f32::NAN;
        }
        m = m.min(c.gain);
    }
    m
}

/// The engine page
pub struct EnginePage {
    base: *mut u8,
    len: usize,
    _owned: Option<Box<[u8]>>,
}

// SAFETY: accessed only through atomics and the seqlocked ring.
unsafe impl Send for EnginePage {}
// SAFETY: all interior fields use atomic synchronization.
unsafe impl Sync for EnginePage {}

impl EnginePage {
    /// An empty page
    pub fn new_in_memory() -> Self {
        let mut buf = vec![0u8; PAGE_BYTES + 4096].into_boxed_slice();
        let raw = buf.as_mut_ptr() as usize;
        let aligned = (raw + 4095) & !4095;
        EnginePage { base: aligned as *mut u8, len: PAGE_BYTES, _owned: Some(buf) }
    }

    pub fn header(&self) -> &PageHeader {
        // SAFETY: base is page-aligned, >= HEADER_BYTES, and PageHeader is all atomics.
        unsafe { &*self.base.cast::<PageHeader>() }
    }

    pub fn ring(&self) -> &Ring<Telemetry, RING> {
        // SAFETY: ring follows HEADER_BYTES and has size <= len - HEADER_BYTES.
        unsafe { &*self.base.add(HEADER_BYTES).cast::<Ring<Telemetry, RING>>() }
    }

    pub fn start(&self, params_crc: u32, latency: u32, channels: u32, sense: u32) {
        let h = self.header();
        h.layout.store(LAYOUT, Ordering::Relaxed);
        h.params_crc.store(params_crc, Ordering::Relaxed);
        h.latency.store(latency, Ordering::Relaxed);
        h.channels.store(channels, Ordering::Relaxed);
        h.sense.store(sense, Ordering::Relaxed);
        h.pid.store(std::process::id(), Ordering::Relaxed);
        h.magic.store(MAGIC, Ordering::Release);
    }

    #[inline]
    pub fn beat(&self, frames: u64, health: Health) {
        let h = self.header();
        h.frames.fetch_add(frames, Ordering::Relaxed);
        h.health.store(health.0, Ordering::Relaxed);
        h.mono_ns.store(mono_ns(), Ordering::Relaxed);
        h.seq.fetch_add(1, Ordering::Release);
    }

    #[inline]
    pub fn push(&self, t: &Telemetry) {
        self.ring().push(t);
        let g = min_gain(t, self.header().channels.load(Ordering::Relaxed) as usize);
        self.header().min_gain_bits.store(g.to_bits(), Ordering::Relaxed);
    }

    #[inline]
    pub fn publish_saved(&self, h: &HandOff) {
        self.header().saved.publish_at(h, boottime_ns());
    }

    pub fn provided_for(&self, params_crc: u32) -> Option<(HandOff, f64)> {
        let h = self.header();
        let crc = h.provided_crc.load(Ordering::Acquire);
        if params_crc == 0 || crc != params_crc {
            return None;
        }
        h.provided.latest_at(boottime_ns())
    }

    pub fn provide(&self, rec: &HandOff, t_boottime_ns: u64, params_crc: u32) {
        let h = self.header();
        h.provided.publish_at(rec, t_boottime_ns);
        h.provided_crc.store(params_crc, Ordering::Release);
    }

    pub fn set_amps(&self, playing: bool) {
        let h = self.header();
        h.amps.store(if playing { AMPS_PLAYING } else { AMPS_HELD }, Ordering::Relaxed);
        h.amps_ns.store(mono_ns(), Ordering::Release);
    }

    pub fn len(&self) -> usize {
        self.len
    }

    pub fn is_empty(&self) -> bool {
        self.len == 0
    }
}
