// SPDX-License-Identifier: GPL-3.0-or-later
//! VP9: the kernel gets one frame at a time, with both of its headers taken apart

use anyhow::{anyhow, Context, Result};

use crate::chip::{Building, Chip, Codec, Control, Shown, View};
use crate::decoder::stateless::vp9::StatelessVp9DecoderBackend;
use crate::decoder::stateless::{NewPictureResult, StatelessBackendResult};
use crate::decoder::vp9_parser::{BitDepth, ColorRange, ColorSpace, FrameType, Header, Profile, Segmentation, MAX_SEGMENTS, NUM_REF_FRAMES};
use crate::h264::flags;
use crate::kernel::*;
use crate::prob;

fn frame(h: &Header, references: &[Option<Shown>; NUM_REF_FRAMES], reference_mode: u8) -> Result<v4l2_ctrl_vp9_frame> {
    let key = h.frame_type == FrameType::KeyFrame;
    let intra = key || h.intra_only;
    let reference = |i: usize| match intra {
        true => Ok(0),
        false => Ok::<_, anyhow::Error>(references[h.ref_frame_idx[i] as usize].as_ref().context("the picture it builds on is missing")?.reference()),
    };
    let mut seg = v4l2_vp9_segmentation::default();
    if h.seg.enabled {
        seg.feature_data = h.seg.feature_data;
        for (to, from) in seg.feature_enabled.iter_mut().zip(&h.seg.feature_enabled) {
            *to = from.iter().enumerate().fold(0, |bits, (i, on)| bits | (*on as u8) << i);
        }
        seg.tree_probs = h.seg.tree_probs;
        seg.pred_probs = h.seg.pred_probs;
        seg.flags = flags! {
            true => V4L2_VP9_SEGMENTATION_FLAG_ENABLED,
            h.seg.update_map => V4L2_VP9_SEGMENTATION_FLAG_UPDATE_MAP,
            h.seg.temporal_update => V4L2_VP9_SEGMENTATION_FLAG_TEMPORAL_UPDATE,
            h.seg.update_data => V4L2_VP9_SEGMENTATION_FLAG_UPDATE_DATA,
            h.seg.abs_or_delta_update => V4L2_VP9_SEGMENTATION_FLAG_ABS_OR_DELTA_UPDATE,
        } as u8;
    }
    Ok(v4l2_ctrl_vp9_frame {
        lf: v4l2_vp9_loop_filter {
            ref_deltas: h.lf.ref_deltas,
            mode_deltas: h.lf.mode_deltas,
            level: h.lf.level,
            sharpness: h.lf.sharpness,
            flags: flags! {
                h.lf.delta_enabled => V4L2_VP9_LOOP_FILTER_FLAG_DELTA_ENABLED,
                h.lf.delta_update => V4L2_VP9_LOOP_FILTER_FLAG_DELTA_UPDATE,
            } as u8,
            ..Default::default()
        },
        quant: v4l2_vp9_quantization {
            base_q_idx: h.quant.base_q_idx,
            delta_q_y_dc: h.quant.delta_q_y_dc,
            delta_q_uv_dc: h.quant.delta_q_uv_dc,
            delta_q_uv_ac: h.quant.delta_q_uv_ac,
            ..Default::default()
        },
        seg,
        flags: flags! {
            key => V4L2_VP9_FRAME_FLAG_KEY_FRAME,
            h.show_frame => V4L2_VP9_FRAME_FLAG_SHOW_FRAME,
            h.error_resilient_mode => V4L2_VP9_FRAME_FLAG_ERROR_RESILIENT,
            h.intra_only => V4L2_VP9_FRAME_FLAG_INTRA_ONLY,
            h.allow_high_precision_mv => V4L2_VP9_FRAME_FLAG_ALLOW_HIGH_PREC_MV,
            h.refresh_frame_context => V4L2_VP9_FRAME_FLAG_REFRESH_FRAME_CTX,
            h.frame_parallel_decoding_mode => V4L2_VP9_FRAME_FLAG_PARALLEL_DEC_MODE,
            h.subsampling_x => V4L2_VP9_FRAME_FLAG_X_SUBSAMPLING,
            h.subsampling_y => V4L2_VP9_FRAME_FLAG_Y_SUBSAMPLING,
            h.color_range == ColorRange::FullSwing => V4L2_VP9_FRAME_FLAG_COLOR_RANGE_FULL_SWING,
        },
        compressed_header_size: h.header_size_in_bytes,
        uncompressed_header_size: h.uncompressed_header_size_in_bytes,
        frame_width_minus_1: (h.width - 1) as u16,
        frame_height_minus_1: (h.height - 1) as u16,
        render_width_minus_1: (h.render_width - 1) as u16,
        render_height_minus_1: (h.render_height - 1) as u16,
        last_frame_ts: reference(0)?,
        golden_frame_ts: reference(1)?,
        alt_frame_ts: reference(2)?,
        ref_frame_sign_bias: flags! {
            h.ref_frame_sign_bias[1] != 0 => V4L2_VP9_SIGN_BIAS_LAST,
            h.ref_frame_sign_bias[2] != 0 => V4L2_VP9_SIGN_BIAS_GOLDEN,
            h.ref_frame_sign_bias[3] != 0 => V4L2_VP9_SIGN_BIAS_ALT,
        } as u8,
        // 0 and 1 both leave the contexts alone
        reset_frame_context: h.reset_frame_context.saturating_sub(1),
        frame_context_idx: h.frame_context_idx,
        profile: h.profile as u8,
        bit_depth: h.bit_depth as u8,
        interpolation_filter: h.interpolation_filter as u8,
        tile_cols_log2: h.tile_cols_log2,
        tile_rows_log2: h.tile_rows_log2,
        reference_mode,
        ..Default::default()
    })
}

fn check(h: &Header) -> Result<()> {
    match (h.profile, h.bit_depth, h.subsampling_x && h.subsampling_y) {
        (Profile::Profile0, BitDepth::Depth8, true) | (Profile::Profile2, BitDepth::Depth10, true) => Ok(()),
        _ => Err(anyhow!("VP9 with other colors")),
    }
}

fn color(h: &Header) -> [u8; 4] {
    let range = if h.color_range == ColorRange::FullSwing { 1 } else { 2 };
    let [primaries, transfer, matrix] = match h.color_space {
        ColorSpace::Bt601 => [5, 6, 5],
        ColorSpace::Bt709 => [1, 1, 1],
        ColorSpace::Smpte170 => [6, 6, 6],
        ColorSpace::Smpte240 => [7, 7, 7],
        ColorSpace::Bt2020 => [9, 14, 9],
        _ => [0; 3],
    };
    [range, primaries, transfer, matrix]
}

impl StatelessVp9DecoderBackend for Chip {
    fn new_sequence(&mut self, h: &Header) -> StatelessBackendResult<()> {
        self.answer(check(h))?;
        let first = v4l2_ctrl_vp9_frame { compressed_header_size: h.header_size_in_bytes.max(1), ..frame(h, &Default::default(), 0).unwrap_or_default() };
        let first: &[Control] = if first.bit_depth != 0 { &[Control::of(V4L2_CID_STATELESS_VP9_FRAME, &[first])] } else { &[] };
        let view = View { color: color(h), width: h.width, height: h.height, ..Default::default() };
        Ok(self.stream(Codec::Vp9, h.width, h.height, h.bit_depth != BitDepth::Depth8, NUM_REF_FRAMES, view, first)?)
    }

    fn new_picture(&mut self, timestamp: u64, _: &mut dyn FnMut() -> Option<()>) -> NewPictureResult<Building> {
        Ok(Building::new(timestamp))
    }

    fn submit_picture(
        &mut self,
        mut b: Building,
        h: &Header,
        references: &[Option<Shown>; NUM_REF_FRAMES],
        data: &[u8],
        _: &[Segmentation; MAX_SEGMENTS],
    ) -> StatelessBackendResult<Shown> {
        check(h)?;
        let start = h.uncompressed_header_size_in_bytes as usize;
        let compressed = data.get(start..start + h.header_size_in_bytes as usize).context("the compressed header is cut off")?;
        let changes = prob::read(h, h.frame_type == FrameType::KeyFrame || h.intra_only, compressed)?;
        b.view = View { color: color(h), width: h.width, height: h.height, ..Default::default() };
        b.with = vec![
            Control::of(V4L2_CID_STATELESS_VP9_FRAME, &[frame(h, references, changes.reference_mode)?]),
            Control::of(V4L2_CID_STATELESS_VP9_COMPRESSED_HDR, &[changes.control]),
        ];
        b.data = data.to_vec();
        Ok(self.decode(b)?)
    }
}
