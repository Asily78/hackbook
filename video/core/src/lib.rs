// SPDX-License-Identifier: GPL-3.0-or-later
//! Decodes H.264, VP9 and AV1 with the video decoder of the chip, through the stateless interface of the kernel.
//!
//! `decoder` is from cros-codecs (The ChromiumOS Authors, BSD-3-Clause), without its other devices, its encoders and its event descriptors.
//! It keeps track of what a stream refers to. What we wrote around it: `h264`, `vp9`, `av1` turn the headers into the kernel's controls,
//! `prob` reads VP9's compressed header, `device` talks to the kernel, `api` is what the Android service calls.

#[allow(clippy::all, dead_code)]
mod decoder;
mod events;
#[allow(non_camel_case_types, non_upper_case_globals, dead_code, clippy::all)]
mod kernel;

mod api;
mod av1;
mod chip;
#[cfg(any(target_os = "android", target_os = "linux"))]
mod device;
#[cfg(not(any(target_os = "android", target_os = "linux")))]
#[path = "pretend.rs"]
mod device;
mod h264;
mod prob;
#[cfg(test)]
mod tests;
mod vp9;
