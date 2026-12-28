// SPDX-License-Identifier: GPL-3.0-or-later
//! Stands in for the kernel where there is none: keeps what would have been sent, for the tests

use std::cell::RefCell;

use anyhow::Result;

use crate::chip::{Codec, Control, Layout};

pub struct Sent {
    pub time: u64,
    pub data: Vec<u8>,
    pub with: Vec<Control>,
}
thread_local!(pub static SENT: RefCell<Vec<Sent>> = const { RefCell::new(Vec::new()) });

pub fn present() -> bool {
    false
}
pub fn share(_: u32) -> bool {
    false
}
pub struct Device {
    output: Vec<Vec<u8>>,
    pub layout: Layout,
}
impl Device {
    pub fn new(_: Codec, width: u32, height: u32, ten: bool, _: &[Control], count: u32) -> Result<Self> {
        let layout = Layout { row: ((width as usize + 63) & !63) << ten as u32, rows: (height as usize + 15) & !15, ten };
        Ok(Self { output: vec![vec![0; layout.row * layout.rows / 2 * 3]; count as usize], layout })
    }
    pub fn decode(&mut self, index: usize, time: u64, data: &[u8], with: &[Control]) -> Result<()> {
        self.output[index][..8].copy_from_slice(&time.to_le_bytes());
        SENT.with_borrow_mut(|s| s.push(Sent { time, data: data.to_vec(), with: with.to_vec() }));
        Ok(())
    }
    pub fn picture(&self, index: usize) -> &[u8] {
        &self.output[index]
    }
}
