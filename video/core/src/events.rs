// SPDX-License-Identifier: GPL-3.0-or-later
//! What the decoders ask of a picture. Ours stay in the memory of the chip, so there is nothing to hand in

pub trait VideoFrame {}
impl VideoFrame for () {}
