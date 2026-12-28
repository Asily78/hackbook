// SPDX-License-Identifier: GPL-3.0-or-later
//! The pictures of one stream on the chip, for all three codecs

use std::cell::RefCell;
use std::rc::Rc;
use std::sync::Arc;

use anyhow::{Context, Result};
use cros_codecs::{DecodedFormat, Resolution};

use crate::decoder::stateless::{StatelessDecoderBackend, StatelessDecoderBackendPicture};
use crate::decoder::{DecodedHandle, StreamInfo};
use crate::device::Device;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Codec {
    H264,
    Vp9,
    Av1,
}

/// How a picture lies in memory: the luma rows, then half as many rows with both chroma values side by side
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Layout {
    pub row: usize,
    pub rows: usize,
    pub ten: bool,
}

/// One control of the kernel
#[derive(Clone)]
pub struct Control {
    pub id: u32,
    pub value: i32,
    pub data: Option<Vec<u8>>,
}
impl Control {
    pub fn number(id: u32, value: u32) -> Self {
        Self { id, value: value as i32, data: None }
    }
    /// `T` is one of the kernel's own structures: numbers only, and made from zeroes, so every byte of it is set
    pub fn of<T: Copy>(id: u32, all: &[T]) -> Self {
        let data = unsafe { std::slice::from_raw_parts(all.as_ptr() as *const u8, std::mem::size_of_val(all)) };
        Self { id, value: 0, data: Some(data.to_vec()) }
    }
}

struct Store {
    device: RefCell<Device>,
    free: RefCell<Vec<usize>>,
}

/// A decoded picture. The buffer goes back when nobody shows it or refers to it any more
#[derive(Clone)]
pub struct Shown(Rc<Slot>);
struct Slot {
    store: Rc<Store>,
    index: usize,
    /// What the caller called the data it came from
    input: u64,
    /// The kernel's name for it, in microseconds
    time: u64,
    pub view: View,
}
impl Drop for Slot {
    fn drop(&mut self) {
        self.store.free.borrow_mut().push(self.index);
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Default)]
pub struct View {
    /// Range (1 full, 2 limited), primaries, transfer and matrix with the numbers of the standard (ISO 23001-8). 0 is not said
    pub color: [u8; 4],
    pub x: u32,
    pub y: u32,
    pub width: u32,
    pub height: u32,
}
impl Shown {
    /// What a later picture calls it, in nanoseconds
    pub fn reference(&self) -> u64 {
        self.0.time * 1000
    }
    pub fn view(&self) -> View {
        self.0.view
    }
    pub fn read<R>(&self, with: impl FnOnce(&[u8], Layout) -> R) -> R {
        let device = self.0.store.device.borrow();
        with(device.picture(self.0.index), device.layout)
    }
}
impl DecodedHandle for Shown {
    type Frame = ();
    fn video_frame(&self) -> Arc<()> {
        Arc::new(())
    }
    fn timestamp(&self) -> u64 {
        self.0.input
    }
    fn coded_resolution(&self) -> Resolution {
        self.display_resolution()
    }
    fn display_resolution(&self) -> Resolution {
        Resolution { width: self.0.view.width, height: self.0.view.height }
    }
    fn is_ready(&self) -> bool {
        true
    }
    fn sync(&self) -> Result<()> {
        Ok(())
    }
}

#[derive(Default)]
pub struct Chip {
    store: Option<Rc<Store>>,
    size: (u32, u32, bool, usize),
    info: Option<StreamInfo>,
    clock: u64,
    /// Why this stream can not be decoded at all
    pub refused: Option<String>,
    /// Pictures decoded so far
    pub decoded: u64,
    /// The stream shows its pictures in the order in which they come (H.264): then they are taken from here, without waiting for others
    pub at_once: bool,
    pub fresh: Vec<Shown>,
    /// How many pictures may come in before the first one goes out
    pub delay: u32,
}

/// A picture that is being put together
pub struct Building {
    pub input: u64,
    pub data: Vec<u8>,
    pub with: Vec<Control>,
    pub view: View,
    /// AV1 only: how many tiles there have to be, and those that came so far
    pub tiles: u32,
    pub entries: Vec<crate::kernel::v4l2_ctrl_av1_tile_group_entry>,
}
impl Building {
    pub fn new(input: u64) -> Self {
        Self { input, data: Vec::new(), with: Vec::new(), view: View::default(), tiles: 0, entries: Vec::new() }
    }
}

impl Chip {
    /// Gets the memory for a stream. `keep` is how many pictures the stream itself holds on to
    #[allow(clippy::too_many_arguments)]
    pub fn stream(&mut self, codec: Codec, width: u32, height: u32, ten: bool, keep: usize, view: View, first: &[Control]) -> Result<()> {
        let result = self.setup(codec, width, height, ten, keep, view, first);
        self.answer(result)
    }
    /// Remembers whether the chip takes this stream
    pub fn answer(&mut self, result: Result<()>) -> Result<()> {
        self.refused = result.as_ref().err().map(|e| format!("{e:#}"));
        result
    }
    #[allow(clippy::too_many_arguments)]
    fn setup(&mut self, codec: Codec, width: u32, height: u32, ten: bool, keep: usize, view: View, first: &[Control]) -> Result<()> {
        if !(16..=4096).contains(&width) || !(16..=4096).contains(&height) {
            anyhow::bail!("pictures of {width}x{height}");
        }
        let size = (width, height, ten, keep);
        if self.store.is_none() || self.size != size {
            self.store = None;
            // Room for the one being decoded and those that wait to be shown
            let count = keep + 4;
            let device = Device::new(codec, width, height, ten, first, count as u32)?;
            self.store = Some(Rc::new(Store { device: RefCell::new(device), free: RefCell::new((0..count).rev().collect()) }));
            self.size = size;
        }
        self.info = Some(StreamInfo {
            format: if ten { DecodedFormat::I010 } else { DecodedFormat::NV12 },
            coded_resolution: Resolution { width, height },
            display_resolution: Resolution { width: view.width, height: view.height },
            min_num_frames: keep,
        });
        Ok(())
    }

    pub fn decode(&mut self, picture: Building) -> Result<Shown> {
        let store = self.store.clone().context("no stream yet")?;
        let index = store.free.borrow_mut().pop().context("no free picture")?;
        self.clock += 1;
        let time = self.clock;
        // From here on the buffer goes back by itself
        let slot = Slot { store: store.clone(), index, input: picture.input, time, view: picture.view };
        let result = store.device.borrow_mut().decode(index, time, &picture.data, &picture.with);
        self.decoded += result.is_ok() as u64;
        let shown = result.map(|_| Shown(Rc::new(slot)))?;
        if self.at_once {
            self.fresh.push(shown.clone());
        }
        Ok(shown)
    }
}

impl StatelessDecoderBackend for Chip {
    type Handle = Shown;
    fn stream_info(&self) -> Option<&StreamInfo> {
        self.info.as_ref()
    }
    fn reset_backend(&mut self) -> Result<()> {
        Ok(())
    }
}
impl<C: crate::decoder::stateless::StatelessCodec> StatelessDecoderBackendPicture<C> for Chip {
    type Picture = Building;
}
