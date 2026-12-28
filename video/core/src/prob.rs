// SPDX-License-Identifier: GPL-3.0-or-later
//! VP9's compressed header (section 6.3 of the specification): how the probabilities change with this picture.
//! The chip does not read it, the kernel wants the changes one by one

use anyhow::{bail, Result};
use crate::decoder::vp9_parser::{Header, InterpolationFilter};

use crate::kernel::*;

/// Section 9.2, the arithmetic decoder
struct Bool<'a> {
    data: &'a [u8],
    at: usize,
    value: u32,
    range: u32,
    /// Bits of the current byte that are still to come
    left: u32,
}
impl<'a> Bool<'a> {
    fn new(data: &'a [u8]) -> Result<Self> {
        let Some(first) = data.first() else { bail!("no compressed header") };
        let mut b = Self { data, at: 1, value: *first as u32, range: 255, left: 0 };
        if b.bit(128) {
            bail!("the compressed header has no marker");
        }
        Ok(b)
    }
    fn next(&mut self) -> u32 {
        if self.left == 0 {
            self.at += 1;
            self.left = 8;
        }
        self.left -= 1;
        (self.data.get(self.at - 1).copied().unwrap_or(0) as u32) >> self.left & 1
    }
    fn bit(&mut self, probability: u32) -> bool {
        let split = 1 + (((self.range - 1) * probability) >> 8);
        let one = self.value >= split;
        if one {
            self.range -= split;
            self.value -= split;
        } else {
            self.range = split;
        }
        while self.range < 128 {
            self.range *= 2;
            self.value = self.value * 2 + self.next();
        }
        one
    }
    fn number(&mut self, bits: u32) -> u32 {
        (0..bits).fold(0, |n, _| n * 2 + self.bit(128) as u32)
    }
    /// Section 9.2.3: nothing may follow but zeroes
    #[cfg(test)]
    fn ends(&mut self) -> bool {
        let mut rest = 0;
        while self.left > 0 {
            rest |= self.next();
        }
        rest == 0 && self.data[self.at.min(self.data.len())..].iter().all(|b| *b == 0) && self.at <= self.data.len()
    }

    /// Section 6.3.5: 0 stands for no change
    fn change(&mut self, to: &mut u8) {
        if !self.bit(252) {
            return;
        }
        let n = if !self.bit(128) {
            self.number(4)
        } else if !self.bit(128) {
            self.number(4) + 16
        } else if !self.bit(128) {
            self.number(5) + 32
        } else {
            match self.number(7) {
                v if v < 65 => v + 64,
                v => v * 2 - 1 + self.bit(128) as u32,
            }
        };
        // inv_map_table: first 20 coarse steps, then everything that lies between them
        *to = match n {
            0..20 => 7 + 13 * n,
            _ => (n - 19 + (n - 14) / 12).min(253),
        } as u8;
    }
    fn changes(&mut self, to: &mut [u8]) {
        to.iter_mut().for_each(|p| self.change(p));
    }
    /// Section 6.3.17
    fn vector(&mut self, to: &mut [u8]) {
        for p in to {
            if self.bit(252) {
                *p = (self.number(7) * 2 + 1) as u8;
            }
        }
    }
}

#[cfg(test)]
thread_local!(pub static MISREAD: std::cell::Cell<u32> = const { std::cell::Cell::new(0) });

pub struct Changes {
    pub control: v4l2_ctrl_vp9_compressed_hdr,
    pub reference_mode: u8,
}

pub fn read(h: &Header, intra: bool, data: &[u8]) -> Result<Changes> {
    let mut b = Bool::new(data)?;
    let mut c = v4l2_ctrl_vp9_compressed_hdr::default();
    let mut mode = V4L2_VP9_REFERENCE_MODE_SINGLE_REFERENCE;
    let mut tx = 0;
    if !h.lossless {
        tx = b.number(2);
        if tx == V4L2_VP9_TX_MODE_ALLOW_32X32 {
            tx += b.number(1);
        }
    }
    c.tx_mode = tx as u8;
    if tx == V4L2_VP9_TX_MODE_SELECT {
        c.tx8.iter_mut().for_each(|p| b.changes(p));
        c.tx16.iter_mut().for_each(|p| b.changes(p));
        c.tx32.iter_mut().for_each(|p| b.changes(p));
    }
    for size in &mut c.coef[..=tx.min(3) as usize] {
        if b.number(1) == 0 {
            continue;
        }
        for bands in size.iter_mut().flatten() {
            for (band, contexts) in bands.iter_mut().enumerate() {
                let count = if band == 0 { 3 } else { 6 };
                contexts[..count].iter_mut().for_each(|p| b.changes(p));
            }
        }
    }
    b.changes(&mut c.skip);
    if !intra {
        c.inter_mode.iter_mut().for_each(|p| b.changes(p));
        if h.interpolation_filter == InterpolationFilter::Switchable {
            c.interp_filter.iter_mut().for_each(|p| b.changes(p));
        }
        b.changes(&mut c.is_inter);
        let bias = &h.ref_frame_sign_bias;
        if (bias[2] != bias[1] || bias[3] != bias[1]) && b.number(1) == 1 {
            mode = if b.number(1) == 1 { V4L2_VP9_REFERENCE_MODE_SELECT } else { V4L2_VP9_REFERENCE_MODE_COMPOUND_REFERENCE };
        }
        if mode == V4L2_VP9_REFERENCE_MODE_SELECT {
            b.changes(&mut c.comp_mode);
        }
        if mode != V4L2_VP9_REFERENCE_MODE_COMPOUND_REFERENCE {
            c.single_ref.iter_mut().for_each(|p| b.changes(p));
        }
        if mode != V4L2_VP9_REFERENCE_MODE_SINGLE_REFERENCE {
            b.changes(&mut c.comp_ref);
        }
        c.y_mode.iter_mut().for_each(|p| b.changes(p));
        c.partition.iter_mut().for_each(|p| b.changes(p));
        let m = &mut c.mv;
        b.vector(&mut m.joint);
        for i in 0..2 {
            b.vector(&mut m.sign[i..=i]);
            b.vector(&mut m.classes[i]);
            b.vector(&mut m.class0_bit[i..=i]);
            b.vector(&mut m.bits[i]);
        }
        for i in 0..2 {
            m.class0_fr[i].iter_mut().for_each(|p| b.vector(p));
            b.vector(&mut m.fr[i]);
        }
        if h.allow_high_precision_mv {
            for i in 0..2 {
                b.vector(&mut m.class0_hp[i..=i]);
                b.vector(&mut m.hp[i..=i]);
            }
        }
    }
    #[cfg(test)]
    MISREAD.set(MISREAD.get() + !b.ends() as u32);
    Ok(Changes { control: c, reference_mode: mode as u8 })
}

#[cfg(test)]
mod tests {
    /// Our short form of the table against the rule it follows: 20 coarse steps, then the numbers from 1 on that are not among them
    #[test]
    fn table() {
        let coarse: Vec<u32> = (0..20).map(|n| 7 + 13 * n).collect();
        let all: Vec<u32> = coarse.iter().copied().chain((1..=253).filter(|n| !coarse.contains(n))).chain([253]).collect();
        assert_eq!(all.len(), 255);
        for n in 20..255u32 {
            assert_eq!((n - 19 + (n - 14) / 12).min(253), all[n as usize], "{n}");
        }
    }
}
