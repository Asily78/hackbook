// SPDX-License-Identifier: GPL-3.0-or-later
//! AV1: the kernel gets the tiles of a frame, and everything the headers said

use anyhow::{anyhow, Context, Result};
use cros_codecs::codec::av1::parser::{StreamInfo, BitDepth, FrameHeaderObu, Profile, SequenceHeaderObu, TileGroupObu, NUM_REF_FRAMES};

use crate::chip::{Building, Chip, Codec, Control, Shown, View};
use crate::decoder::stateless::av1::StatelessAV1DecoderBackend;
use crate::decoder::stateless::{NewPictureResult, StatelessBackendResult};
use crate::h264::flags;
use crate::kernel::*;

fn sequence(s: &SequenceHeaderObu) -> v4l2_ctrl_av1_sequence {
    let c = &s.color_config;
    v4l2_ctrl_av1_sequence {
        flags: flags! {
            s.still_picture => V4L2_AV1_SEQUENCE_FLAG_STILL_PICTURE,
            s.use_128x128_superblock => V4L2_AV1_SEQUENCE_FLAG_USE_128X128_SUPERBLOCK,
            s.enable_filter_intra => V4L2_AV1_SEQUENCE_FLAG_ENABLE_FILTER_INTRA,
            s.enable_intra_edge_filter => V4L2_AV1_SEQUENCE_FLAG_ENABLE_INTRA_EDGE_FILTER,
            s.enable_interintra_compound => V4L2_AV1_SEQUENCE_FLAG_ENABLE_INTERINTRA_COMPOUND,
            s.enable_masked_compound => V4L2_AV1_SEQUENCE_FLAG_ENABLE_MASKED_COMPOUND,
            s.enable_warped_motion => V4L2_AV1_SEQUENCE_FLAG_ENABLE_WARPED_MOTION,
            s.enable_dual_filter => V4L2_AV1_SEQUENCE_FLAG_ENABLE_DUAL_FILTER,
            s.enable_order_hint => V4L2_AV1_SEQUENCE_FLAG_ENABLE_ORDER_HINT,
            s.enable_jnt_comp => V4L2_AV1_SEQUENCE_FLAG_ENABLE_JNT_COMP,
            s.enable_ref_frame_mvs => V4L2_AV1_SEQUENCE_FLAG_ENABLE_REF_FRAME_MVS,
            s.enable_superres => V4L2_AV1_SEQUENCE_FLAG_ENABLE_SUPERRES,
            s.enable_cdef => V4L2_AV1_SEQUENCE_FLAG_ENABLE_CDEF,
            s.enable_restoration => V4L2_AV1_SEQUENCE_FLAG_ENABLE_RESTORATION,
            c.mono_chrome => V4L2_AV1_SEQUENCE_FLAG_MONO_CHROME,
            c.color_range => V4L2_AV1_SEQUENCE_FLAG_COLOR_RANGE,
            c.subsampling_x => V4L2_AV1_SEQUENCE_FLAG_SUBSAMPLING_X,
            c.subsampling_y => V4L2_AV1_SEQUENCE_FLAG_SUBSAMPLING_Y,
            s.film_grain_params_present => V4L2_AV1_SEQUENCE_FLAG_FILM_GRAIN_PARAMS_PRESENT,
            c.separate_uv_delta_q => V4L2_AV1_SEQUENCE_FLAG_SEPARATE_UV_DELTA_Q,
        },
        seq_profile: s.seq_profile as u8,
        order_hint_bits: s.order_hint_bits as u8,
        bit_depth: match s.bit_depth {
            BitDepth::Depth8 => 8,
            BitDepth::Depth10 => 10,
            BitDepth::Depth12 => 12,
        },
        reserved: 0,
        max_frame_width_minus_1: s.max_frame_width_minus_1,
        max_frame_height_minus_1: s.max_frame_height_minus_1,
    }
}

fn bytes<const N: usize>(from: &[u32]) -> [u8; N] {
    std::array::from_fn(|i| from[i] as u8)
}
fn first<T: Copy, const N: usize>(from: &[T]) -> [T; N] {
    std::array::from_fn(|i| from[i])
}

fn frame(h: &FrameHeaderObu, references: &[Option<Shown>; NUM_REF_FRAMES]) -> v4l2_ctrl_av1_frame {
    let (t, q, s, l, c, r, g) =
        (&h.tile_info, &h.quantization_params, &h.segmentation_params, &h.loop_filter_params, &h.cdef_params, &h.loop_restoration_params, &h.global_motion_params);
    v4l2_ctrl_av1_frame {
        tile_info: v4l2_av1_tile_info {
            flags: flags! { t.uniform_tile_spacing_flag => V4L2_AV1_TILE_INFO_FLAG_UNIFORM_TILE_SPACING } as u8,
            context_update_tile_id: t.context_update_tile_id as u8,
            tile_cols: t.tile_cols as u8,
            tile_rows: t.tile_rows as u8,
            mi_col_starts: first(&t.mi_col_starts),
            mi_row_starts: first(&t.mi_row_starts),
            width_in_sbs_minus_1: first(&t.width_in_sbs_minus_1),
            height_in_sbs_minus_1: first(&t.height_in_sbs_minus_1),
            tile_size_bytes: t.tile_size_bytes as u8,
            ..Default::default()
        },
        quantization: v4l2_av1_quantization {
            flags: flags! {
                q.diff_uv_delta => V4L2_AV1_QUANTIZATION_FLAG_DIFF_UV_DELTA,
                q.using_qmatrix => V4L2_AV1_QUANTIZATION_FLAG_USING_QMATRIX,
                q.delta_q_present => V4L2_AV1_QUANTIZATION_FLAG_DELTA_Q_PRESENT,
            } as u8,
            base_q_idx: q.base_q_idx as u8,
            delta_q_y_dc: q.delta_q_y_dc as i8,
            delta_q_u_dc: q.delta_q_u_dc as i8,
            delta_q_u_ac: q.delta_q_u_ac as i8,
            delta_q_v_dc: q.delta_q_v_dc as i8,
            delta_q_v_ac: q.delta_q_v_ac as i8,
            qm_y: q.qm_y as u8,
            qm_u: q.qm_u as u8,
            qm_v: q.qm_v as u8,
            delta_q_res: q.delta_q_res as u8,
        },
        superres_denom: h.superres_denom as u8,
        segmentation: v4l2_av1_segmentation {
            flags: flags! {
                s.segmentation_enabled => V4L2_AV1_SEGMENTATION_FLAG_ENABLED,
                s.segmentation_update_map => V4L2_AV1_SEGMENTATION_FLAG_UPDATE_MAP,
                s.segmentation_temporal_update => V4L2_AV1_SEGMENTATION_FLAG_TEMPORAL_UPDATE,
                s.segmentation_update_data => V4L2_AV1_SEGMENTATION_FLAG_UPDATE_DATA,
                s.seg_id_pre_skip => V4L2_AV1_SEGMENTATION_FLAG_SEG_ID_PRE_SKIP,
            } as u8,
            last_active_seg_id: s.last_active_seg_id,
            feature_enabled: std::array::from_fn(|i| s.feature_enabled[i].iter().enumerate().fold(0, |bits, (j, on)| bits | (*on as u8) << j)),
            feature_data: std::array::from_fn(|i| first(&s.feature_data[i])),
        },
        loop_filter: v4l2_av1_loop_filter {
            flags: flags! {
                l.loop_filter_delta_enabled => V4L2_AV1_LOOP_FILTER_FLAG_DELTA_ENABLED,
                l.loop_filter_delta_update => V4L2_AV1_LOOP_FILTER_FLAG_DELTA_UPDATE,
                l.delta_lf_present => V4L2_AV1_LOOP_FILTER_FLAG_DELTA_LF_PRESENT,
                l.delta_lf_multi => V4L2_AV1_LOOP_FILTER_FLAG_DELTA_LF_MULTI,
            } as u8,
            level: first(&l.loop_filter_level),
            sharpness: l.loop_filter_sharpness,
            ref_deltas: first(&l.loop_filter_ref_deltas),
            mode_deltas: first(&l.loop_filter_mode_deltas),
            delta_lf_res: l.delta_lf_res,
        },
        cdef: v4l2_av1_cdef {
            damping_minus_3: (c.cdef_damping as u8).saturating_sub(3),
            bits: c.cdef_bits as u8,
            y_pri_strength: bytes(&c.cdef_y_pri_strength),
            y_sec_strength: bytes(&c.cdef_y_sec_strength),
            uv_pri_strength: bytes(&c.cdef_uv_pri_strength),
            uv_sec_strength: bytes(&c.cdef_uv_sec_strength),
        },
        skip_mode_frame: bytes(&h.skip_mode_frame),
        primary_ref_frame: h.primary_ref_frame as u8,
        loop_restoration: v4l2_av1_loop_restoration {
            flags: flags! {
                r.uses_lr => V4L2_AV1_LOOP_RESTORATION_FLAG_USES_LR,
                r.uses_chroma_lr => V4L2_AV1_LOOP_RESTORATION_FLAG_USES_CHROMA_LR,
            } as u8,
            lr_unit_shift: r.lr_unit_shift,
            lr_uv_shift: r.lr_uv_shift,
            reserved: 0,
            frame_restoration_type: std::array::from_fn(|i| r.frame_restoration_type[i] as _),
            loop_restoration_size: std::array::from_fn(|i| r.loop_restoration_size[i] as u32),
        },
        global_motion: v4l2_av1_global_motion {
            flags: std::array::from_fn(|i| {
                let flags = flags! {
                    g.is_global[i] => V4L2_AV1_GLOBAL_MOTION_FLAG_IS_GLOBAL,
                    g.is_rot_zoom[i] => V4L2_AV1_GLOBAL_MOTION_FLAG_IS_ROT_ZOOM,
                    g.is_translation[i] => V4L2_AV1_GLOBAL_MOTION_FLAG_IS_TRANSLATION,
                };
                flags as u8
            }),
            type_: std::array::from_fn(|i| g.gm_type[i] as _),
            params: std::array::from_fn(|i| first(&g.gm_params[i])),
            invalid: (0..8).fold(0, |bits, i| bits | (!g.warp_valid[i] as u8) << i),
            ..Default::default()
        },
        flags: flags! {
            h.show_frame => V4L2_AV1_FRAME_FLAG_SHOW_FRAME,
            h.showable_frame => V4L2_AV1_FRAME_FLAG_SHOWABLE_FRAME,
            h.error_resilient_mode => V4L2_AV1_FRAME_FLAG_ERROR_RESILIENT_MODE,
            h.disable_cdf_update => V4L2_AV1_FRAME_FLAG_DISABLE_CDF_UPDATE,
            h.allow_screen_content_tools != 0 => V4L2_AV1_FRAME_FLAG_ALLOW_SCREEN_CONTENT_TOOLS,
            h.force_integer_mv != 0 => V4L2_AV1_FRAME_FLAG_FORCE_INTEGER_MV,
            h.allow_intrabc => V4L2_AV1_FRAME_FLAG_ALLOW_INTRABC,
            h.use_superres => V4L2_AV1_FRAME_FLAG_USE_SUPERRES,
            h.allow_high_precision_mv => V4L2_AV1_FRAME_FLAG_ALLOW_HIGH_PRECISION_MV,
            h.is_motion_mode_switchable => V4L2_AV1_FRAME_FLAG_IS_MOTION_MODE_SWITCHABLE,
            h.use_ref_frame_mvs => V4L2_AV1_FRAME_FLAG_USE_REF_FRAME_MVS,
            h.disable_frame_end_update_cdf => V4L2_AV1_FRAME_FLAG_DISABLE_FRAME_END_UPDATE_CDF,
            h.allow_warped_motion => V4L2_AV1_FRAME_FLAG_ALLOW_WARPED_MOTION,
            h.reference_select => V4L2_AV1_FRAME_FLAG_REFERENCE_SELECT,
            h.reduced_tx_set => V4L2_AV1_FRAME_FLAG_REDUCED_TX_SET,
            h.skip_mode_frame[0] != 0 => V4L2_AV1_FRAME_FLAG_SKIP_MODE_ALLOWED,
            h.skip_mode_present => V4L2_AV1_FRAME_FLAG_SKIP_MODE_PRESENT,
            h.frame_size_override_flag => V4L2_AV1_FRAME_FLAG_FRAME_SIZE_OVERRIDE,
            h.buffer_removal_time_present_flag => V4L2_AV1_FRAME_FLAG_BUFFER_REMOVAL_TIME_PRESENT,
            h.frame_refs_short_signaling => V4L2_AV1_FRAME_FLAG_FRAME_REFS_SHORT_SIGNALING,
        },
        frame_type: h.frame_type as _,
        order_hint: h.order_hint,
        upscaled_width: h.upscaled_width,
        interpolation_filter: h.interpolation_filter as _,
        tx_mode: h.tx_mode as _,
        frame_width_minus_1: h.frame_width - 1,
        frame_height_minus_1: h.frame_height - 1,
        render_width_minus_1: (h.render_width - 1) as u16,
        render_height_minus_1: (h.render_height - 1) as u16,
        current_frame_id: h.current_frame_id,
        buffer_removal_time: std::array::from_fn(|i| h.buffer_removal_time.get(i).copied().unwrap_or(0)),
        order_hints: h.order_hints,
        reference_frame_ts: std::array::from_fn(|i| references[i].as_ref().map_or(0, |r| r.reference())),
        ref_frame_idx: h.ref_frame_idx.map(|i| i as i8),
        refresh_frame_flags: h.refresh_frame_flags as u8,
        ..Default::default()
    }
}

fn grain(h: &FrameHeaderObu) -> v4l2_ctrl_av1_film_grain {
    let f = &h.film_grain_params;
    v4l2_ctrl_av1_film_grain {
        flags: flags! {
            f.apply_grain => V4L2_AV1_FILM_GRAIN_FLAG_APPLY_GRAIN,
            f.update_grain => V4L2_AV1_FILM_GRAIN_FLAG_UPDATE_GRAIN,
            f.chroma_scaling_from_luma => V4L2_AV1_FILM_GRAIN_FLAG_CHROMA_SCALING_FROM_LUMA,
            f.overlap_flag => V4L2_AV1_FILM_GRAIN_FLAG_OVERLAP,
            f.clip_to_restricted_range => V4L2_AV1_FILM_GRAIN_FLAG_CLIP_TO_RESTRICTED_RANGE,
        } as u8,
        cr_mult: f.cr_mult,
        grain_seed: f.grain_seed,
        film_grain_params_ref_idx: f.film_grain_params_ref_idx,
        num_y_points: f.num_y_points,
        point_y_value: first(&f.point_y_value),
        point_y_scaling: first(&f.point_y_scaling),
        num_cb_points: f.num_cb_points,
        point_cb_value: first(&f.point_cb_value),
        point_cb_scaling: first(&f.point_cb_scaling),
        num_cr_points: f.num_cr_points,
        point_cr_value: first(&f.point_cr_value),
        point_cr_scaling: first(&f.point_cr_scaling),
        grain_scaling_minus_8: f.grain_scaling_minus_8,
        ar_coeff_lag: f.ar_coeff_lag as u8,
        ar_coeffs_y_plus_128: first(&f.ar_coeffs_y_plus_128),
        ar_coeffs_cb_plus_128: first(&f.ar_coeffs_cb_plus_128),
        ar_coeffs_cr_plus_128: first(&f.ar_coeffs_cr_plus_128),
        ar_coeff_shift_minus_6: f.ar_coeff_shift_minus_6,
        grain_scale_shift: f.grain_scale_shift,
        cb_mult: f.cb_mult,
        cb_luma_mult: f.cb_luma_mult,
        cr_luma_mult: f.cr_luma_mult,
        cb_offset: f.cb_offset,
        cr_offset: f.cr_offset,
        ..Default::default()
    }
}

fn check(s: &SequenceHeaderObu) -> Result<()> {
    let c = &s.color_config;
    if s.seq_profile != Profile::Profile0 || s.bit_depth == BitDepth::Depth12 || c.mono_chrome || !c.subsampling_x || !c.subsampling_y {
        return Err(anyhow!("AV1 with other colors"));
    }
    Ok(())
}

fn color(s: &SequenceHeaderObu) -> [u8; 4] {
    let c = &s.color_config;
    let range = if c.color_range { 1 } else { 2 };
    [range, c.color_primaries as u8, c.transfer_characteristics as u8, c.matrix_coefficients as u8]
}

impl StatelessAV1DecoderBackend for Chip {
    fn change_stream_info(&mut self, info: &StreamInfo) -> StatelessBackendResult<()> {
        let s = &info.seq_header;
        self.answer(check(s))?;
        let (width, height) = (s.max_frame_width_minus_1 as u32 + 1, s.max_frame_height_minus_1 as u32 + 1);
        let first = [Control::of(V4L2_CID_STATELESS_AV1_SEQUENCE, &[sequence(s)])];
        let view = View { color: color(s), width, height, ..Default::default() };
        Ok(self.stream(Codec::Av1, width, height, s.bit_depth != BitDepth::Depth8, NUM_REF_FRAMES, view, &first)?)
    }

    fn new_picture(&mut self, _: &FrameHeaderObu, timestamp: u64, _: &mut dyn FnMut() -> Option<()>) -> NewPictureResult<Building> {
        Ok(Building::new(timestamp))
    }

    fn begin_picture(&mut self, b: &mut Building, info: &StreamInfo, h: &FrameHeaderObu, references: &[Option<Shown>; NUM_REF_FRAMES]) -> StatelessBackendResult<()> {
        if !h.frame_is_intra && h.ref_frame_idx.iter().any(|i| references[*i as usize].is_none()) {
            return Err(anyhow!("the picture it builds on is missing").into());
        }
        let s = &info.seq_header;
        if h.upscaled_width > s.max_frame_width_minus_1 as u32 + 1 || h.frame_height > s.max_frame_height_minus_1 as u32 + 1 {
            return Err(anyhow!("larger than announced").into());
        }
        b.view = View { color: color(s), width: h.upscaled_width, height: h.frame_height, ..Default::default() };
        b.tiles = h.tile_info.tile_cols * h.tile_info.tile_rows;
        b.with = vec![
            Control::of(V4L2_CID_STATELESS_AV1_SEQUENCE, &[sequence(s)]),
            Control::of(V4L2_CID_STATELESS_AV1_FRAME, &[frame(h, references)]),
            Control::of(V4L2_CID_STATELESS_AV1_FILM_GRAIN, &[grain(h)]),
        ];
        Ok(())
    }

    fn decode_tile_group(&mut self, b: &mut Building, group: TileGroupObu) -> StatelessBackendResult<()> {
        let base = b.data.len() as u32;
        let data = group.obu.as_ref();
        for t in &group.tiles {
            data.get(t.tile_offset as usize..).and_then(|d| d.get(..t.tile_size as usize)).context("a tile is cut off")?;
            b.entries.push(v4l2_ctrl_av1_tile_group_entry {
                tile_offset: base + t.tile_offset,
                tile_size: t.tile_size,
                tile_row: t.tile_row,
                tile_col: t.tile_col,
            });
        }
        b.data.extend_from_slice(data);
        Ok(())
    }

    fn submit_picture(&mut self, mut b: Building) -> StatelessBackendResult<Shown> {
        if b.entries.len() != b.tiles as usize {
            return Err(anyhow!("{} of {} tiles", b.entries.len(), b.tiles).into());
        }
        b.with.push(Control::of(V4L2_CID_STATELESS_AV1_TILE_GROUP_ENTRY, &b.entries));
        Ok(self.decode(b)?)
    }
}
