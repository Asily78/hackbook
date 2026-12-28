// SPDX-License-Identifier: GPL-3.0-or-later
//! What the Android service calls, see own-video.h

use std::collections::VecDeque;

use anyhow::Result;
use cros_codecs::BlockingMode;

use crate::chip::{Chip, Codec, Shown};
use crate::decoder::stateless::av1::Av1;
use crate::decoder::stateless::h264::H264;
use crate::decoder::stateless::vp9::Vp9;
use crate::decoder::stateless::{DecodeError, StatelessDecoder, StatelessVideoDecoder};
use crate::decoder::{DecodedHandle, DecoderEvent};

enum Kind {
    H264(Box<StatelessDecoder<H264, Chip>>),
    Vp9(Box<StatelessDecoder<Vp9, Chip>>),
    Av1(Box<StatelessDecoder<Av1, Chip>>),
}
/// The same call for each codec
macro_rules! each {
    ($kind:expr, $d:ident => $do:expr) => {
        match $kind {
            Kind::H264($d) => $do,
            Kind::Vp9($d) => $do,
            Kind::Av1($d) => $do,
        }
    };
}

pub struct Decoder {
    kind: Kind,
    ready: VecDeque<(u64, Shown)>,
    current: Option<Shown>,
    /// Pieces of data in a row that gave nothing but mistakes
    bad: u32,
    pub last: String,
    dead: bool,
}

impl Decoder {
    pub fn new(codec: Codec) -> Self {
        let wait = BlockingMode::Blocking;
        let kind = match codec {
            Codec::H264 => Kind::H264(Box::new(StatelessDecoder::new(Chip::default(), wait))),
            Codec::Vp9 => Kind::Vp9(Box::new(StatelessDecoder::new(Chip::default(), wait))),
            Codec::Av1 => Kind::Av1(Box::new(StatelessDecoder::new(Chip::default(), wait))),
        };
        Self { kind, ready: VecDeque::new(), current: None, bad: 0, last: String::new(), dead: false }
    }
    pub fn chip(&mut self) -> &mut Chip {
        each!(&mut self.kind, d => &mut d.backend)
    }

    /// Takes what is finished. Says whether anything happened
    fn collect(&mut self, index: Option<u64>) -> bool {
        let before = self.ready.len();
        let mut any = false;
        while let Some(event) = each!(&mut self.kind, d => d.next_event()) {
            any = true;
            if let DecoderEvent::FrameReady(shown) = event {
                if self.chip().at_once {
                    continue;
                }
                // VP9 and AV1 come out in the order they went in, one for each piece of data, also when an old picture is shown again
                let name = match (&self.kind, index) {
                    (Kind::H264(_), _) | (_, None) => shown.timestamp(),
                    (_, Some(index)) => index,
                };
                if self.ready.len() > before && self.ready.back().is_some_and(|r| r.0 == name) {
                    self.ready.pop_back();
                }
                self.ready.push_back((name, shown));
            }
        }
        for shown in std::mem::take(&mut self.chip().fresh) {
            self.ready.push_back((shown.timestamp(), shown));
        }
        any
    }

    fn feed(&mut self, data: &[u8], index: u64) -> Result<()> {
        let mut at = 0;
        let mut waited = 0;
        while at < data.len() {
            if matches!(self.kind, Kind::H264(_)) && !data[at..].windows(3).any(|w| w == [0, 0, 1]) {
                break; // Nothing but filling
            }
            match each!(&mut self.kind, d => d.decode(index, &data[at..], &mut || Some(()))) {
                Ok(0) => break,
                Ok(n) => {
                    at += n;
                    waited = 0;
                }
                Err(DecodeError::CheckEvents) => {
                    // A new size: first out with the old pictures, then on with the new ones
                    self.collect(Some(index));
                    waited += 1;
                    anyhow::ensure!(waited < 8, "the stream does not start");
                }
                Err(e) => return Err(e.into()),
            }
        }
        if let Kind::H264(d) = &mut self.kind {
            d.finish()?;
        }
        Ok(())
    }

    /// The parsers stop at data that makes no sense at all by giving up. That ends this stream, but not the service
    fn guarded(&mut self, what: impl FnOnce(&mut Self)) {
        if self.dead {
            return;
        }
        if std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| what(self))).is_err() {
            self.dead = true;
            self.current = None;
            self.ready.clear();
            self.last = "the data makes no sense".into();
        }
    }

    /// One piece of data from the player: a picture, or headers. False when this stream is beyond the chip
    pub fn decode(&mut self, data: &[u8], index: u64) -> bool {
        let mut good = false;
        self.guarded(|d| good = d.piece(data, index));
        good
    }
    fn piece(&mut self, data: &[u8], index: u64) -> bool {
        self.current = None;
        let before = self.chip().decoded;
        let result = self.feed(data, index);
        self.collect(Some(index));
        if let Err(e) = result {
            self.last = format!("{e:#}");
            self.bad += 1;
        }
        if self.chip().decoded != before {
            self.bad = 0;
        }
        if let Some(why) = self.chip().refused.clone() {
            self.last = why;
            return false;
        }
        self.bad < 60
    }

    /// Out with everything that still waits for its turn
    pub fn drain(&mut self) {
        self.guarded(|d| {
            d.current = None;
            if let Err(e) = each!(&mut d.kind, d => d.flush()) {
                d.last = format!("{e:#}");
            }
            d.collect(None);
        });
    }
    /// Forgets everything; goes on at the next picture that needs no other
    pub fn flush(&mut self) {
        self.drain();
        self.ready.clear();
        self.bad = 0;
    }
    pub fn next(&mut self) -> Option<(u64, &Shown)> {
        self.current = None;
        let (index, shown) = self.ready.pop_front()?;
        Some((index, self.current.insert(shown)))
    }
}

#[repr(C)]
pub struct Picture {
    index: u64,
    data: *const u8,
    row: usize,
    rows: usize,
    x: u32,
    y: u32,
    width: u32,
    height: u32,
    ten: bool,
    /// Range (1 full, 2 limited), primaries, transfer, matrix (ISO 23001-8)
    color: [u8; 4],
}

#[no_mangle]
pub extern "C" fn own_video_present() -> bool {
    crate::device::present()
}
/// Gives the files of the chip to this group, for a service that is not root
#[no_mangle]
pub extern "C" fn own_video_share(group: u32) -> bool {
    crate::device::share(group)
}
#[no_mangle]
pub extern "C" fn own_video_open(codec: u32) -> *mut Decoder {
    let codec = match codec {
        0 => Codec::H264,
        1 => Codec::Vp9,
        _ => Codec::Av1,
    };
    Box::into_raw(Box::new(Decoder::new(codec)))
}
/// # Safety
/// `decoder` is from `own_video_open`, `data` has `size` bytes
#[no_mangle]
pub unsafe extern "C" fn own_video_decode(decoder: &mut Decoder, data: *const u8, size: usize, index: u64) -> bool {
    size == 0 || decoder.decode(std::slice::from_raw_parts(data, size), index)
}
#[no_mangle]
pub extern "C" fn own_video_drain(decoder: &mut Decoder) {
    decoder.drain();
}
#[no_mangle]
pub extern "C" fn own_video_flush(decoder: &mut Decoder) {
    decoder.flush();
}
#[no_mangle]
pub extern "C" fn own_video_next(decoder: &mut Decoder, to: &mut Picture) -> bool {
    let Some((index, shown)) = decoder.next() else { return false };
    let v = shown.view();
    shown.read(|data, l| {
        *to = Picture { index, data: data.as_ptr(), row: l.row, rows: l.rows, x: v.x, y: v.y, width: v.width, height: v.height, ten: l.ten, color: v.color };
    });
    true
}
/// How many pictures may come in before the first one goes out
#[no_mangle]
pub extern "C" fn own_video_delay(decoder: &mut Decoder) -> u32 {
    decoder.chip().delay
}
/// The last mistake, for the log. Returns its length
/// # Safety
/// `to` has room for `size` bytes
#[no_mangle]
pub unsafe extern "C" fn own_video_error(decoder: &mut Decoder, to: *mut u8, size: usize) -> usize {
    let n = decoder.last.len().min(size);
    std::ptr::copy_nonoverlapping(decoder.last.as_ptr(), to, n);
    decoder.last.clear();
    n
}
/// # Safety
/// `decoder` is from `own_video_open` and not used again
#[no_mangle]
pub unsafe extern "C" fn own_video_close(decoder: *mut Decoder) {
    drop(Box::from_raw(decoder));
}
