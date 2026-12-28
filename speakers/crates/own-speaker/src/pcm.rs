// SPDX-License-Identifier: GPL-3.0-or-later
//! The kernel's sound devices, without a library.
use std::fs::{File, OpenOptions};
use std::io::{Error, Result};
use std::os::fd::AsRawFd;
use std::os::unix::fs::OpenOptionsExt;

#[repr(C)]
#[derive(Clone, Copy)]
struct Range { min: u32, max: u32, flags: u32 }
#[repr(C)]
struct Hw { flags: u32, masks: [[u32; 8]; 8], ranges: [Range; 21], rmask: u32, cmask: u32, info: u32, msbits: u32, num: u32, den: u32, fifo: u64, rest: [u8; 64] }
#[repr(C)]
struct Sw { tstamp: i32, step: u32, sleep: u32, avail_min: u64, align: u64, start: u64, stop: u64, sil: u64, sil_size: u64, boundary: u64, proto: u32, kind: u32, rest: [u8; 56] }
#[repr(C)]
struct Xfer { result: i64, buf: *mut i32, frames: u64 }
const _: () = assert!(size_of::<Hw>() == 608 && size_of::<Sw>() == 136 && size_of::<Xfer>() == 24);

const S24_LE: u32 = 6;
const fn io(dir: u32, nr: u32, size: usize) -> u32 { dir << 30 | (size as u32) << 16 | (b'A' as u32) << 8 | nr }

pub struct Pcm { f: File, pub channels: usize, pub period: usize, pub buffer: usize, out: bool }

impl Pcm {
    fn call(&self, req: u32, arg: *mut libc::c_void) -> Result<()> {
        // SAFETY: every request is given the structure its size names, alive for the call.
        if unsafe { libc::ioctl(self.f.as_raw_fd(), req as _, arg) } < 0 { Err(Error::last_os_error()) } else { Ok(()) }
    }
    /// 48 kHz, 24 bits in 32. Plays only once it was started.
    pub fn open(card: u32, dev: u32, out: bool, channels: usize, period: usize, periods: usize) -> Result<Pcm> {
        let path = format!("/dev/snd/pcmC{card}D{dev}{}", if out { 'p' } else { 'c' });
        let f = OpenOptions::new().read(true).write(true).custom_flags(libc::O_CLOEXEC | libc::O_NONBLOCK).open(path)?;
        // SAFETY: a valid descriptor; opened without waiting, used with waiting.
        unsafe { libc::fcntl(f.as_raw_fd(), libc::F_SETFL, 0) };
        let mut p = Pcm { f, channels, period, buffer: period * periods, out };
        let any = Range { min: 0, max: u32::MAX, flags: 0 };
        let new = |exact: bool| {
            let mut h = Hw { flags: 0, masks: [[u32::MAX; 8]; 8], ranges: [any; 21], rmask: u32::MAX, cmask: 0, info: 0, msbits: 0, num: 0, den: 0, fifo: 0, rest: [0; 64] };
            h.masks[0] = [0; 8]; h.masks[0][0] = 1 << 3;            // read and write
            h.masks[1] = [0; 8]; h.masks[1][0] = 1 << S24_LE;
            h.masks[2] = [0; 8]; h.masks[2][0] = 1;
            let mut set = |i: usize, lo: usize, hi: usize| h.ranges[i] = Range { min: lo as u32, max: hi as u32, flags: 4 };
            set(2, channels, channels); set(3, 48000, 48000);
            if exact { set(5, period, period); set(9, period * periods, period * periods) } else { set(5, period / 2, period * 2); set(9, period * 3, period * 8) }
            h
        };
        let mut h = new(true);
        if p.call(io(3, 0x11, 608), (&raw mut h).cast()).is_err() { h = new(false); p.call(io(3, 0x11, 608), (&raw mut h).cast())?; }
        (p.period, p.buffer) = (h.ranges[5].min as usize, h.ranges[9].min as usize);
        let mut s = Sw { tstamp: 0, step: 1, sleep: 0, avail_min: p.period as u64, align: 1, start: if out { p.buffer as u64 * 2 } else { 1 }, stop: p.buffer as u64, sil: 0, sil_size: 0, boundary: 0, proto: 0, kind: 0, rest: [0; 56] };
        p.call(io(3, 0x13, 136), (&raw mut s).cast())?;
        p.prepare()?;
        Ok(p)
    }
    pub fn prepare(&self) -> Result<()> { self.call(io(0, 0x40, 0), std::ptr::null_mut()) }
    pub fn start(&self) -> Result<()> { self.call(io(0, 0x42, 0), std::ptr::null_mut()) }
    pub fn stop(&self) { let _ = self.call(io(0, 0x43, 0), std::ptr::null_mut()); }
    /// Frames between here and the speaker
    pub fn delay(&self) -> Result<i64> { let mut d = 0i64; self.call(io(2, 0x21, 8), (&raw mut d).cast())?; Ok(d) }
    pub fn read(&self, b: &mut [i32]) -> Result<usize> {
        assert!(!self.out);
        let mut x = Xfer { result: 0, buf: b.as_mut_ptr(), frames: (b.len() / self.channels) as u64 };
        self.call(io(2, 0x51, 24), (&raw mut x).cast())?; Ok(x.result as usize)
    }
    pub fn write(&self, b: &[i32]) -> Result<()> {
        assert!(self.out);
        let mut done = 0;
        while done < b.len() {
            let mut x = Xfer { result: 0, buf: b[done..].as_ptr().cast_mut(), frames: ((b.len() - done) / self.channels) as u64 };
            self.call(io(1, 0x50, 24), (&raw mut x).cast())?;
            if x.result <= 0 { return Err(Error::from_raw_os_error(libc::EIO)); }
            done += x.result as usize * self.channels;
        }
        Ok(())
    }
}

#[repr(C)]
struct Id { numid: u32, iface: i32, device: u32, subdevice: u32, name: [u8; 44], index: u32 }
#[repr(C)]
struct Value { id: Id, indirect: u32, value: [i64; 128], rest: [u8; 128] }
const _: () = assert!(size_of::<Value>() == 1224);
/// How fast the loop runs, in parts of 100000: the two clocks never agree exactly
pub struct Pace { f: File, now: i64 }
impl Pace {
    pub fn open(card: u32) -> Option<Pace> { Some(Pace { f: OpenOptions::new().read(true).write(true).open(format!("/dev/snd/controlC{card}")).ok()?, now: 0 }) }
    pub fn set(&mut self, v: i64) {
        if v == self.now { return; }
        self.now = v;
        // SAFETY: plain numbers, all zero is valid.
        let mut e: Box<Value> = Box::new(unsafe { std::mem::zeroed() });
        let n = b"PCM Rate Shift 100000";
        e.id.name[..n.len()].copy_from_slice(n); e.id.iface = 3; e.id.device = 1; e.value[0] = v;
        // SAFETY: a live structure of the size the request names.
        unsafe { libc::ioctl(self.f.as_raw_fd(), io3(0x13) as _, &raw mut *e) };
    }
}
const fn io3(nr: u32) -> u32 { 3 << 30 | 1224 << 16 | (b'U' as u32) << 8 | nr }
