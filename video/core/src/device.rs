// SPDX-License-Identifier: GPL-3.0-or-later
//! One open decoder of the kernel: buffers, controls and requests

use std::fs::{File, OpenOptions};
use std::mem::{size_of, zeroed};
use std::os::fd::{AsRawFd, FromRawFd, RawFd};
use std::ptr::null_mut;

use anyhow::{bail, Context, Result};

use crate::chip::{Codec, Control, Layout};
use crate::kernel::*;

const IN: u32 = 10; // V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, what goes in
const OUT: u32 = 9; // V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, what comes out
const MMAP: u32 = 1;
const DRIVER: &str = match option_env!("OWN_DECODER") {
    Some(name) => name,
    None => "avd",
};

const fn code(way: u64, kind: u8, number: u64, size: usize) -> u64 {
    way << 30 | (size as u64) << 16 | (kind as u64) << 8 | number
}
fn call<T>(fd: RawFd, code: u64, data: *mut T) -> std::io::Result<()> {
    loop {
        if unsafe { libc::ioctl(fd, code as _, data) } >= 0 {
            return Ok(());
        }
        let e = std::io::Error::last_os_error();
        if e.kind() != std::io::ErrorKind::Interrupted {
            return Err(e);
        }
    }
}
fn both<T>(fd: RawFd, number: u64, data: &mut T) -> std::io::Result<()> {
    call(fd, code(3, b'V', number, size_of::<T>()), data)
}

fn text(name: &[u8]) -> &[u8] {
    name.split(|c| *c == 0).next().unwrap_or(&[])
}
fn find<T>(node: &str, code: u64, is: impl Fn(&T) -> bool) -> Option<File> {
    (0..32).find_map(|i| {
        let file = OpenOptions::new().read(true).write(true).open(format!("/dev/{node}{i}")).ok()?;
        let mut info: T = unsafe { zeroed() };
        call(file.as_raw_fd(), code, &mut info).ok()?;
        is(&info).then_some(file)
    })
}
fn open() -> Option<(File, File)> {
    let video = find::<v4l2_capability>("video", code(2, b'V', 0, size_of::<v4l2_capability>()), |i| text(&i.driver) == DRIVER.as_bytes())?;
    let media = find::<media_device_info>("media", code(3, b'|', 0, size_of::<media_device_info>()), |i| {
        i.driver.iter().map(|c| *c as u8).take_while(|c| *c != 0).eq(DRIVER.bytes())
    })?;
    Some((video, media))
}
/// Whether the decoder is there and may be used
pub fn present() -> bool {
    open().is_some()
}

pub fn share(group: u32) -> bool {
    let Some((video, media)) = open() else { return false };
    [video, media].iter().all(|f| unsafe { libc::fchown(f.as_raw_fd(), 0, group) == 0 && libc::fchmod(f.as_raw_fd(), 0o660) == 0 })
}

struct Map(*mut u8, usize);
impl Drop for Map {
    fn drop(&mut self) {
        unsafe { libc::munmap(self.0 as _, self.1) };
    }
}

pub struct Device {
    video: File,
    request: File,
    input: Map,
    output: Vec<Map>,
    pub layout: Layout,
}

impl Device {
    /// Opens the decoder for pictures of this size. `first` tells it the kind of the stream, `count` is how many pictures it has to keep
    pub fn new(codec: Codec, width: u32, height: u32, ten: bool, first: &[Control], count: u32) -> Result<Self> {
        let (video, media) = open().context("no decoder")?;
        let v = video.as_raw_fd();
        let fourcc = |n: &[u8; 4]| u32::from_le_bytes(*n);
        let mut f: v4l2_format = unsafe { zeroed() };
        f.type_ = IN;
        unsafe {
            let p = &mut f.fmt.pix_mp;
            p.width = width;
            p.height = height;
            p.pixelformat = fourcc(match codec {
                Codec::H264 => b"S264",
                Codec::Vp9 => b"VP9F",
                Codec::Av1 => b"AV1F",
            });
            p.num_planes = 1;
            p.plane_fmt[0].sizeimage = (width * height).max(1 << 20);
        }
        both(v, 5, &mut f).context("the format was refused")?;
        controls(v, None, first).context("the headers were refused")?;
        let mut f: v4l2_format = unsafe { zeroed() };
        f.type_ = OUT;
        both(v, 4, &mut f).context("no picture format")?;
        let kind = fourcc(if ten { b"P010" } else { b"NV12" });
        f.fmt.pix_mp.pixelformat = kind;
        both(v, 5, &mut f).context("the picture format was refused")?;
        let p = unsafe { f.fmt.pix_mp };
        let layout = Layout { row: p.plane_fmt[0].bytesperline as usize, rows: p.height as usize, ten };
        let (kind_now, wide) = (p.pixelformat, p.width);
        if kind_now != kind || wide < width || layout.rows < height as usize || layout.row < (width as usize) << ten as u32 {
            bail!("the picture format does not fit");
        }
        let input = buffers(v, IN, 1)?.pop().context("no memory")?;
        let output = buffers(v, OUT, count)?;
        if output.len() < count as usize || output.iter().any(|m| m.1 < layout.row * layout.rows / 2 * 3) {
            bail!("too little memory");
        }
        let mut fd = 0i32;
        call(media.as_raw_fd(), code(2, b'|', 5, 4), &mut fd).context("no request")?;
        let request = unsafe { File::from_raw_fd(fd) };
        for kind in [IN, OUT] {
            let mut kind = kind;
            call(v, code(1, b'V', 18, 4), &mut kind).context("it does not start")?;
        }
        Ok(Self { video, request, input, output, layout })
    }

    /// Decodes one picture into buffer `index` and waits for it. `time` is the name under which later pictures refer to it
    pub fn decode(&mut self, index: usize, time: u64, data: &[u8], with: &[Control]) -> Result<()> {
        if data.len() > self.input.1 {
            bail!("a picture of {} bytes", data.len());
        }
        unsafe { std::ptr::copy_nonoverlapping(data.as_ptr(), self.input.0, data.len()) };
        let (v, r) = (self.video.as_raw_fd(), self.request.as_raw_fd());
        let result = (|| {
            controls(v, Some(r), with).context("the controls were refused")?;
            buffer(v, 15, OUT, index as u32, 0, None, 0).context("no room for the picture")?;
            if let Err(e) = buffer(v, 15, IN, 0, data.len() as u32, Some(r), time) {
                return Err(e).context("the data was refused");
            }
            call(r, code(0, b'|', 0x80, 0), null_mut::<u8>()).context("the request was refused")?;
            let mut p = libc::pollfd { fd: r, events: libc::POLLPRI, revents: 0 };
            let end = std::time::Instant::now() + std::time::Duration::from_secs(2);
            loop {
                let left = end.saturating_duration_since(std::time::Instant::now()).as_millis() as i32;
                match unsafe { libc::poll(&mut p, 1, left) } {
                    1 => break,
                    -1 if std::io::Error::last_os_error().kind() == std::io::ErrorKind::Interrupted => (),
                    _ => bail!("no answer"),
                }
            }
            let a = buffer(v, 17, IN, 0, 0, None, 0)?;
            let b = buffer(v, 17, OUT, 0, 0, None, 0)?;
            if (a | b) & V4L2_BUF_FLAG_ERROR != 0 {
                bail!("the decoder reports a mistake");
            }
            Ok(())
        })();
        if result.is_err() {
            // Takes back whatever is still queued; the pictures stay where they are
            for number in [19, 18] {
                for kind in [IN, OUT] {
                    let mut kind = kind;
                    let _ = call(v, code(1, b'V', number, 4), &mut kind);
                }
            }
        }
        let clean = call(r, code(0, b'|', 0x81, 0), null_mut::<u8>()).context("the request is stuck");
        result.and(clean)
    }

    pub fn picture(&self, index: usize) -> &[u8] {
        let map = &self.output[index];
        unsafe { std::slice::from_raw_parts(map.0, map.1) }
    }
}

fn controls(video: RawFd, request: Option<RawFd>, list: &[Control]) -> std::io::Result<()> {
    let mut all: Vec<v4l2_ext_control> = list
        .iter()
        .map(|c| {
            let mut e: v4l2_ext_control = unsafe { zeroed() };
            e.id = c.id;
            match &c.data {
                Some(data) => {
                    e.size = data.len() as u32;
                    e.__bindgen_anon_1.p_u8 = data.as_ptr() as *mut u8;
                }
                None => e.__bindgen_anon_1.value = c.value,
            }
            e
        })
        .collect();
    let mut set: v4l2_ext_controls = unsafe { zeroed() };
    set.__bindgen_anon_1.which = if request.is_some() { V4L2_CTRL_WHICH_REQUEST_VAL } else { V4L2_CTRL_WHICH_CUR_VAL };
    set.count = all.len() as u32;
    set.request_fd = request.unwrap_or(0);
    set.controls = all.as_mut_ptr();
    both(video, 72, &mut set)
}

/// QBUF (15) or DQBUF (17). Returns the flags
fn buffer(video: RawFd, number: u64, kind: u32, index: u32, bytes: u32, request: Option<RawFd>, time: u64) -> std::io::Result<u32> {
    let mut plane: v4l2_plane = unsafe { zeroed() };
    plane.bytesused = bytes;
    let mut b: v4l2_buffer = unsafe { zeroed() };
    b.type_ = kind;
    b.index = index;
    b.memory = MMAP;
    b.length = 1;
    b.m.planes = &mut plane;
    b.timestamp.tv_sec = (time / 1_000_000) as _;
    b.timestamp.tv_usec = (time % 1_000_000) as _;
    if let Some(fd) = request {
        b.flags = V4L2_BUF_FLAG_REQUEST_FD;
        b.__bindgen_anon_1.request_fd = fd;
    }
    both(video, number, &mut b)?;
    Ok(b.flags)
}

fn buffers(video: RawFd, kind: u32, count: u32) -> Result<Vec<Map>> {
    let mut r: v4l2_requestbuffers = unsafe { zeroed() };
    r.count = count;
    r.type_ = kind;
    r.memory = MMAP;
    both(video, 8, &mut r).context("no buffers")?;
    (0..r.count.min(count))
        .map(|index| {
            let mut plane: v4l2_plane = unsafe { zeroed() };
            let mut b: v4l2_buffer = unsafe { zeroed() };
            b.type_ = kind;
            b.index = index;
            b.memory = MMAP;
            b.length = 1;
            b.m.planes = &mut plane;
            both(video, 9, &mut b).context("no buffer")?;
            let size = plane.length as usize;
            let way = libc::PROT_READ | if kind == IN { libc::PROT_WRITE } else { 0 };
            let at = unsafe { libc::mmap(null_mut(), size, way, libc::MAP_SHARED, video, plane.m.mem_offset as _) };
            if at == libc::MAP_FAILED {
                bail!("no memory");
            }
            Ok(Map(at as *mut u8, size))
        })
        .collect()
}
