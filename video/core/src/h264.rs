// SPDX-License-Identifier: GPL-3.0-or-later
//! H.264: the kernel gets the whole picture with start codes, and finds the slices itself

use std::rc::Rc;

use anyhow::{anyhow, Result};
use cros_codecs::codec::h264::dpb::{Dpb, DpbEntry};
use cros_codecs::codec::h264::parser::{Pps, Slice, SliceHeader, Sps};
use cros_codecs::codec::h264::picture::{IsIdr, PictureData, Reference};

use crate::chip::{Building, Chip, Codec, Control, Shown, View};
use crate::decoder::stateless::h264::{get_raster_from_zigzag_4x4, get_raster_from_zigzag_8x8, StatelessH264DecoderBackend};
use crate::decoder::stateless::{NewPictureResult, StatelessBackendResult};
use crate::kernel::*;

/// The flags whose condition holds
macro_rules! flags {
    ($($is:expr => $flag:ident),* $(,)?) => { 0u32 $(+ if $is { $flag } else { 0 })* };
}
pub(crate) use flags;

fn sequence(s: &Sps) -> v4l2_ctrl_h264_sps {
    v4l2_ctrl_h264_sps {
        profile_idc: s.profile_idc,
        constraint_set_flags: flags! {
            s.constraint_set0_flag => V4L2_H264_SPS_CONSTRAINT_SET0_FLAG,
            s.constraint_set1_flag => V4L2_H264_SPS_CONSTRAINT_SET1_FLAG,
            s.constraint_set2_flag => V4L2_H264_SPS_CONSTRAINT_SET2_FLAG,
            s.constraint_set3_flag => V4L2_H264_SPS_CONSTRAINT_SET3_FLAG,
            s.constraint_set4_flag => V4L2_H264_SPS_CONSTRAINT_SET4_FLAG,
            s.constraint_set5_flag => V4L2_H264_SPS_CONSTRAINT_SET5_FLAG,
        } as u8,
        level_idc: s.level_idc as u8,
        seq_parameter_set_id: s.seq_parameter_set_id,
        chroma_format_idc: s.chroma_format_idc,
        bit_depth_luma_minus8: s.bit_depth_luma_minus8,
        bit_depth_chroma_minus8: s.bit_depth_chroma_minus8,
        log2_max_frame_num_minus4: s.log2_max_frame_num_minus4,
        pic_order_cnt_type: s.pic_order_cnt_type,
        log2_max_pic_order_cnt_lsb_minus4: s.log2_max_pic_order_cnt_lsb_minus4,
        max_num_ref_frames: s.max_num_ref_frames as u8,
        num_ref_frames_in_pic_order_cnt_cycle: s.num_ref_frames_in_pic_order_cnt_cycle,
        offset_for_ref_frame: s.offset_for_ref_frame,
        offset_for_non_ref_pic: s.offset_for_non_ref_pic,
        offset_for_top_to_bottom_field: s.offset_for_top_to_bottom_field,
        pic_width_in_mbs_minus1: s.pic_width_in_mbs_minus1 as u16,
        pic_height_in_map_units_minus1: s.pic_height_in_map_units_minus1 as u16,
        flags: flags! {
            s.separate_colour_plane_flag => V4L2_H264_SPS_FLAG_SEPARATE_COLOUR_PLANE,
            s.qpprime_y_zero_transform_bypass_flag => V4L2_H264_SPS_FLAG_QPPRIME_Y_ZERO_TRANSFORM_BYPASS,
            s.delta_pic_order_always_zero_flag => V4L2_H264_SPS_FLAG_DELTA_PIC_ORDER_ALWAYS_ZERO,
            s.gaps_in_frame_num_value_allowed_flag => V4L2_H264_SPS_FLAG_GAPS_IN_FRAME_NUM_VALUE_ALLOWED,
            s.frame_mbs_only_flag => V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY,
            s.mb_adaptive_frame_field_flag => V4L2_H264_SPS_FLAG_MB_ADAPTIVE_FRAME_FIELD,
            s.direct_8x8_inference_flag => V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE,
        },
    }
}

fn picture(p: &Pps) -> v4l2_ctrl_h264_pps {
    v4l2_ctrl_h264_pps {
        pic_parameter_set_id: p.pic_parameter_set_id,
        seq_parameter_set_id: p.seq_parameter_set_id,
        num_slice_groups_minus1: p.num_slice_groups_minus1 as u8,
        num_ref_idx_l0_default_active_minus1: p.num_ref_idx_l0_default_active_minus1,
        num_ref_idx_l1_default_active_minus1: p.num_ref_idx_l1_default_active_minus1,
        weighted_bipred_idc: p.weighted_bipred_idc,
        pic_init_qp_minus26: p.pic_init_qp_minus26,
        pic_init_qs_minus26: p.pic_init_qs_minus26,
        chroma_qp_index_offset: p.chroma_qp_index_offset,
        second_chroma_qp_index_offset: p.second_chroma_qp_index_offset,
        // The lists below always hold what counts, also when they come from the sequence or are flat
        flags: flags! {
            p.entropy_coding_mode_flag => V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE,
            p.bottom_field_pic_order_in_frame_present_flag => V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT,
            p.weighted_pred_flag => V4L2_H264_PPS_FLAG_WEIGHTED_PRED,
            p.deblocking_filter_control_present_flag => V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT,
            p.constrained_intra_pred_flag => V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED,
            p.redundant_pic_cnt_present_flag => V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT,
            p.transform_8x8_mode_flag => V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE,
            p.pic_scaling_matrix_present_flag || p.sps.seq_scaling_matrix_present_flag => V4L2_H264_PPS_FLAG_SCALING_MATRIX_PRESENT,
        } as u16,
    }
}

fn scaling(p: &Pps) -> v4l2_ctrl_h264_scaling_matrix {
    let mut m = v4l2_ctrl_h264_scaling_matrix { scaling_list_4x4: [[16; 16]; 6], scaling_list_8x8: [[16; 64]; 6] };
    for i in 0..6 {
        get_raster_from_zigzag_4x4(p.scaling_lists_4x4[i], &mut m.scaling_list_4x4[i]);
        get_raster_from_zigzag_8x8(p.scaling_lists_8x8[i], &mut m.scaling_list_8x8[i]);
    }
    m
}

fn entry(pic: &PictureData, handle: &Shown) -> v4l2_h264_dpb_entry {
    let long = matches!(pic.reference(), Reference::LongTerm);
    v4l2_h264_dpb_entry {
        reference_ts: handle.reference(),
        pic_num: if long { pic.long_term_pic_num } else { pic.pic_num as u32 },
        frame_num: if long { pic.long_term_frame_idx } else { pic.frame_num } as u16,
        fields: V4L2_H264_FRAME_REF as u8,
        top_field_order_cnt: pic.top_field_order_cnt,
        bottom_field_order_cnt: pic.bottom_field_order_cnt,
        flags: flags! {
            true => V4L2_H264_DPB_ENTRY_FLAG_VALID,
            pic.is_ref() => V4L2_H264_DPB_ENTRY_FLAG_ACTIVE,
            long => V4L2_H264_DPB_ENTRY_FLAG_LONG_TERM,
        },
        ..Default::default()
    }
}

fn check(s: &Sps) -> Result<()> {
    if !s.frame_mbs_only_flag {
        return Err(anyhow!("interlaced H.264"));
    }
    if s.chroma_format_idc != 1 || s.bit_depth_luma_minus8 != s.bit_depth_chroma_minus8 || ![0, 2].contains(&s.bit_depth_luma_minus8) {
        return Err(anyhow!("H.264 with other colors"));
    }
    Ok(())
}

/// The part of the picture to show. The numbers come from the video, so they are checked: `visible_rectangle` of the parser is not
pub(crate) fn view(s: &Sps) -> Result<View> {
    let (width, height) = (s.width(), s.height());
    let cut = |all: u32, a: u32, b: u32| -> Option<(u32, u32)> {
        // Colors have half the size, so everything counts in steps of two
        let (a, b) = (a.checked_mul(2)?, b.checked_mul(2)?);
        let size = all.checked_sub(a)?.checked_sub(b)?;
        (size > 0).then_some((a, size))
    };
    let (mut across, mut down) = ((0, width), (0, height));
    if s.frame_cropping_flag {
        let bad = || anyhow!("H.264 that shows nothing of its picture");
        across = cut(width, s.frame_crop_left_offset, s.frame_crop_right_offset).ok_or_else(bad)?;
        down = cut(height, s.frame_crop_top_offset, s.frame_crop_bottom_offset).ok_or_else(bad)?;
    }
    Ok(View { color: color(s), x: across.0, y: down.0, width: across.1, height: down.1 })
}

fn color(s: &Sps) -> [u8; 4] {
    let v = &s.vui_parameters;
    if !s.vui_parameters_present_flag || !v.video_signal_type_present_flag {
        return [0; 4];
    }
    let range = if v.video_full_range_flag { 1 } else { 2 };
    if v.colour_description_present_flag {
        [range, v.colour_primaries, v.transfer_characteristics, v.matrix_coefficients]
    } else {
        [range, 0, 0, 0]
    }
}

impl StatelessH264DecoderBackend for Chip {
    fn new_sequence(&mut self, s: &Rc<Sps>) -> StatelessBackendResult<()> {
        self.answer(check(s))?;
        self.at_once = s.profile_idc == 66
            || s.pic_order_cnt_type == 2
            || (s.vui_parameters_present_flag && s.vui_parameters.bitstream_restriction_flag && s.vui_parameters.max_num_reorder_frames == 0);
        let view = view(s);
        self.answer(view.as_ref().map(|_| ()).map_err(|e| anyhow!("{e}")))?;
        let view = view?;
        let first = [
            Control::number(V4L2_CID_STATELESS_H264_DECODE_MODE, 1), // Whole pictures
            Control::number(V4L2_CID_STATELESS_H264_START_CODE, 1),  // With start codes
            Control::of(V4L2_CID_STATELESS_H264_SPS, &[sequence(s)]),
        ];
        let keep = s.max_dpb_frames().max(s.max_num_ref_frames as usize).clamp(1, 16);
        self.delay = if self.at_once { 0 } else { s.max_dpb_frames().min(16) as u32 };
        Ok(self.stream(Codec::H264, s.width(), s.height(), s.bit_depth_luma_minus8 != 0, keep, view, &first)?)
    }

    fn new_picture(&mut self, timestamp: u64, _: &mut dyn FnMut() -> Option<()>) -> NewPictureResult<Building> {
        Ok(Building::new(timestamp))
    }

    fn new_field_picture(&mut self, _: u64, _: &Shown) -> NewPictureResult<Building> {
        Err(anyhow!("interlaced H.264").into())
    }

    fn start_picture(&mut self, b: &mut Building, pic: &PictureData, s: &Sps, p: &Pps, dpb: &Dpb<Shown>, h: &SliceHeader) -> StatelessBackendResult<()> {
        check(s)?;
        b.view = view(s)?;
        let mut d = v4l2_ctrl_h264_decode_params {
            nal_ref_idc: pic.nal_ref_idc as u16,
            frame_num: h.frame_num,
            top_field_order_cnt: pic.top_field_order_cnt,
            bottom_field_order_cnt: pic.bottom_field_order_cnt,
            idr_pic_id: h.idr_pic_id,
            pic_order_cnt_lsb: h.pic_order_cnt_lsb,
            delta_pic_order_cnt_bottom: h.delta_pic_order_cnt_bottom,
            delta_pic_order_cnt0: h.delta_pic_order_cnt[0],
            delta_pic_order_cnt1: h.delta_pic_order_cnt[1],
            dec_ref_pic_marking_bit_size: h.dec_ref_pic_marking_bit_size as u32,
            pic_order_cnt_bit_size: h.pic_order_cnt_bit_size as u32,
            flags: if matches!(pic.is_idr, IsIdr::Yes { .. }) { V4L2_H264_DECODE_PARAM_FLAG_IDR_PIC } else { 0 },
            ..Default::default()
        };
        // Pictures that only fill a gap in the numbers were never decoded and have no memory
        let there = dpb.entries().iter().filter_map(|e| Some((e.pic.borrow(), e.reference.as_ref()?)));
        for (to, (pic, handle)) in d.dpb.iter_mut().zip(there) {
            *to = entry(&pic, handle);
        }
        b.with = vec![
            Control::of(V4L2_CID_STATELESS_H264_SPS, &[sequence(s)]),
            Control::of(V4L2_CID_STATELESS_H264_PPS, &[picture(p)]),
            Control::of(V4L2_CID_STATELESS_H264_SCALING_MATRIX, &[scaling(p)]),
            Control::of(V4L2_CID_STATELESS_H264_DECODE_PARAMS, &[d]),
        ];
        Ok(())
    }

    fn decode_slice(&mut self, b: &mut Building, slice: &Slice, _: &Sps, _: &Pps, _: &[&DpbEntry<Shown>], _: &[&DpbEntry<Shown>]) -> StatelessBackendResult<()> {
        b.data.extend_from_slice(&[0, 0, 1]);
        b.data.extend_from_slice(slice.nalu.as_ref());
        Ok(())
    }

    fn submit_picture(&mut self, b: Building) -> StatelessBackendResult<Shown> {
        Ok(self.decode(b)?)
    }
}
