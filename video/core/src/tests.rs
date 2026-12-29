// SPDX-License-Identifier: GPL-3.0-or-later
//! Runs whole streams through the decoders with a pretended chip. OWN_VIDEO_STREAMS names the codec directory of cros-codecs, which brings the streams

use std::collections::{HashMap, HashSet};
use std::path::PathBuf;

use cros_codecs::bitstream_utils::IvfIterator;

use crate::api::Decoder;
use crate::chip::{Codec, Control};
use crate::device::SENT;
use crate::kernel::*;

fn stream(name: &str) -> Option<Vec<u8>> {
    let dir = std::env::var_os("OWN_VIDEO_STREAMS")?;
    Some(std::fs::read(PathBuf::from(dir).join(name)).expect(name))
}

/// Splits H.264 with start codes into one piece for each picture, as players do
fn pictures(data: &[u8]) -> Vec<&[u8]> {
    let mut starts: Vec<usize> = (0..data.len() - 4).filter(|i| data[*i..*i + 3] == [0, 0, 1]).collect();
    starts.push(data.len());
    let mut out = vec![];
    let (mut from, mut full) = (0, false);
    for w in starts.windows(2) {
        let kind = data[w[0] + 3] & 31;
        let slice = kind == 1 || kind == 5;
        let new = if slice { data[w[0] + 4] & 0x80 != 0 } else { (6..=9).contains(&kind) };
        if full && new {
            out.push(&data[from..w[0]]);
            (from, full) = (w[0], false);
        }
        full |= slice;
    }
    out.push(&data[from..]);
    out
}

fn get<T: Copy>(with: &[Control], id: u32) -> Option<T> {
    let data = with.iter().find(|c| c.id == id)?.data.as_ref()?;
    assert_eq!(data.len() % size_of::<T>(), 0);
    Some(unsafe { std::ptr::read_unaligned(data.as_ptr() as *const T) })
}

struct Run {
    shown: Vec<u64>,
    mistakes: Vec<String>,
    good: bool,
}
fn run<'a>(d: &mut Decoder, pieces: impl Iterator<Item = &'a [u8]>, from: u64) -> Run {
    let mut r = Run { shown: vec![], mistakes: vec![], good: true };
    for (i, piece) in pieces.enumerate() {
        r.good &= d.decode(piece, from + i as u64);
        if !d.last.is_empty() {
            r.mistakes.push(std::mem::take(&mut d.last));
        }
        while let Some((index, shown)) = d.next() {
            assert!(shown.view().width > 0);
            r.shown.push(index);
        }
    }
    d.drain();
    while let Some((index, _)) = d.next() {
        r.shown.push(index);
    }
    r
}

/// Every picture that is referred to was decoded before
fn references(is: impl Fn(&[Control]) -> Vec<u64>) -> usize {
    SENT.with_borrow_mut(|s| {
        let mut known = HashSet::new();
        for p in s.iter() {
            for r in is(&p.with) {
                assert!(known.contains(&r), "{r} is not known");
            }
            assert!(!p.data.is_empty());
            known.insert(p.time * 1000);
        }
        std::mem::take(s).len()
    })
}

fn h264(name: &str, count: usize) {
    let Some(data) = stream(name) else { return };
    let mut d = Decoder::new(Codec::H264);
    let r = run(&mut d, pictures(&data).into_iter(), 0);
    assert!(r.good && r.mistakes.is_empty(), "{name}: {:?}", r.mistakes);
    // What comes out follows the order in which it is shown, and nothing is lost
    SENT.with_borrow(|s| {
        let order: HashMap<u64, (u32, i32)> = s
            .iter()
            .scan(0, |group, p| {
                let c: v4l2_ctrl_h264_decode_params = get(&p.with, V4L2_CID_STATELESS_H264_DECODE_PARAMS).unwrap();
                *group += c.flags & 1;
                Some((p.time - 1, (*group, c.top_field_order_cnt.min(c.bottom_field_order_cnt))))
            })
            .collect();
        assert_eq!(order.len(), r.shown.len(), "{name} {:?} {:?} {:?}", r.shown, order, pictures(&data).iter().map(|p| p.len()).collect::<Vec<_>>());
        assert!(r.shown.windows(2).all(|w| order[&w[0]] < order[&w[1]]), "{name}: {:?}", r.shown);
        assert!(s.iter().all(|p| p.data[..3] == [0, 0, 1]));
    });
    let n = references(|w| {
        let c: v4l2_ctrl_h264_decode_params = get(w, V4L2_CID_STATELESS_H264_DECODE_PARAMS).unwrap();
        c.dpb.iter().filter(|e| e.flags & 1 != 0).map(|e| e.reference_ts).collect()
    });
    assert_eq!(n, count, "{name}");
}
#[test]
fn h264_streams() {
    h264("h264/test_data/test-25fps.h264", 250);
    h264("h264/test_data/64x64-I.h264", 1);
    h264("h264/test_data/64x64-I-P.h264", 2);
    h264("h264/test_data/64x64-I-P-B-P.h264", 3);
    h264("h264/test_data/64x64-I-P-B-P-high.h264", 3);
}
#[test]
fn h264_interlaced_is_refused() {
    let Some(data) = stream("h264/test_data/test-25fps-interlaced.h264") else { return };
    let mut d = Decoder::new(Codec::H264);
    assert!(!run(&mut d, pictures(&data).into_iter(), 0).good);
}
#[test]
fn h264_seek() {
    let Some(data) = stream("h264/test_data/test-25fps.h264") else { return };
    let all = pictures(&data);
    let mut d = Decoder::new(Codec::H264);
    run(&mut d, all[..40].iter().copied(), 0);
    d.flush();
    SENT.take();
    let r = run(&mut d, all.iter().copied(), 1000);
    assert!(r.good && r.mistakes.is_empty() && r.shown.len() == 250 && r.shown[0] >= 1000);
    references(|w| {
        let c: v4l2_ctrl_h264_decode_params = get(w, V4L2_CID_STATELESS_H264_DECODE_PARAMS).unwrap();
        c.dpb.iter().filter(|e| e.flags & 1 != 0).map(|e| e.reference_ts).collect()
    });
}

fn vp9(name: &str, lost: usize) {
    let Some(data) = stream(name) else { return };
    let pieces: Vec<_> = IvfIterator::new(&data).collect();
    let mut d = Decoder::new(Codec::Vp9);
    let r = run(&mut d, pieces.iter().copied(), 0);
    assert!(r.good && r.mistakes.len() == lost, "{name}: {} {:?}", r.mistakes.len(), r.mistakes.first());
    assert!(r.shown.windows(2).all(|w| w[0] < w[1]));
    assert_eq!(crate::prob::MISREAD.get(), 0, "{name}");
    assert_eq!(r.shown.len() + lost, pieces.len(), "{name}");
    references(|w| {
        let f: v4l2_ctrl_vp9_frame = get(w, V4L2_CID_STATELESS_VP9_FRAME).unwrap();
        assert!(f.compressed_header_size > 0 && f.uncompressed_header_size > 0);
        [f.last_frame_ts, f.golden_frame_ts, f.alt_frame_ts].into_iter().filter(|t| *t != 0).collect()
    });
}
#[test]
fn vp9_streams() {
    vp9("vp9/test_data/test-25fps.vp9", 0);
    vp9("vp9/test_data/vp90-2-10-show-existing-frame.vp9.ivf", 0);
    vp9("vp9/test_data/vp90-2-10-show-existing-frame2.vp9.ivf", 0);
}

fn av1(name: &str) {
    let Some(data) = stream(name) else { return };
    let pieces: Vec<_> = IvfIterator::new(&data).collect();
    let mut d = Decoder::new(Codec::Av1);
    let r = run(&mut d, pieces.iter().copied(), 0);
    assert!(r.good && r.mistakes.is_empty(), "{name}: {} {:?}", r.mistakes.len(), r.mistakes.first());
    assert_eq!(r.shown, (0..pieces.len() as u64).collect::<Vec<_>>(), "{name}");
    SENT.with_borrow(|s| {
        for p in s {
            let f: v4l2_ctrl_av1_frame = get(&p.with, V4L2_CID_STATELESS_AV1_FRAME).unwrap();
            let t = p.with.iter().find(|c| c.id == V4L2_CID_STATELESS_AV1_TILE_GROUP_ENTRY).unwrap().data.as_ref().unwrap();
            assert_eq!(t.len(), 16 * f.tile_info.tile_cols as usize * f.tile_info.tile_rows as usize);
            for t in t.chunks(16) {
                let n: [u32; 4] = std::array::from_fn(|i| u32::from_le_bytes(t[i * 4..][..4].try_into().unwrap()));
                assert!((n[0] + n[1]) as usize <= p.data.len() && n[1] > 0);
            }
        }
    });
    references(|w| {
        let f: v4l2_ctrl_av1_frame = get(w, V4L2_CID_STATELESS_AV1_FRAME).unwrap();
        let intra = f.frame_type == 0 || f.frame_type == 2;
        f.ref_frame_idx.iter().filter(|_| !intra).map(|i| f.reference_frame_ts[*i as usize]).collect()
    });
}
#[test]
fn av1_streams() {
    av1("av1/test_data/test-25fps.av1.ivf");
    av1("av1/test_data/test-25fps.ivf.av1");
}

/// Damaged data may give mistakes, never a fall
#[test]
fn damaged() {
    let mut seed = 1u32;
    let mut random = || {
        seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
        seed >> 8
    };
    std::panic::set_hook(Box::new(|_| ()));
    for (codec, name) in [(Codec::H264, "h264/test_data/test-25fps.h264"), (Codec::Vp9, "vp9/test_data/test-25fps.vp9"), (Codec::Av1, "av1/test_data/test-25fps.av1.ivf")] {
        let Some(data) = stream(name) else { return };
        let pieces: Vec<Vec<u8>> = match codec {
            Codec::H264 => pictures(&data).into_iter().map(Vec::from).collect(),
            _ => IvfIterator::new(&data).map(Vec::from).collect(),
        };
        for _ in 0..if cfg!(debug_assertions) { 10 } else { 2000 } {
            let mut d = Decoder::new(codec);
            for piece in pieces.iter().take(30) {
                let mut p = piece.clone();
                if random() % 3 == 0 {
                    for _ in 0..1 + random() % 4 {
                        let at = random() as usize % p.len().min(200);
                        p[at] = random() as u8;
                    }
                    if random() % 4 == 0 {
                        p.truncate(random() as usize % p.len());
                    }
                }
                d.decode(&p, 0);
                while d.next().is_some() {}
            }
            SENT.take();
        }
    }
}

#[test]
fn a_crop_beyond_the_picture() {
    use cros_codecs::codec::h264::parser::Sps;
    let mut s = Sps { frame_mbs_only_flag: true, chroma_format_idc: 1, pic_width_in_mbs_minus1: 119, pic_height_in_map_units_minus1: 67, ..Default::default() };
    let v = crate::h264::view(&s).unwrap();
    assert_eq!((v.x, v.y, v.width, v.height), (0, 0, 1920, 1088));
    (s.frame_cropping_flag, s.frame_crop_bottom_offset, s.frame_crop_left_offset) = (true, 4, 8);
    let v = crate::h264::view(&s).unwrap();
    assert_eq!((v.x, v.y, v.width, v.height), (16, 0, 1904, 1080));
    for (left, right, top, bottom) in [(480, 480, 0, 0), (u32::MAX, 0, 0, 0), (0, u32::MAX, 0, 0), (1 << 31, 0, 0, 0), (0, 0, 500, 100), (0, 0, 0, 544), (600, 500, 0, 0)] {
        (s.frame_crop_left_offset, s.frame_crop_right_offset, s.frame_crop_top_offset, s.frame_crop_bottom_offset) = (left, right, top, bottom);
        assert!(crate::h264::view(&s).is_err(), "{left} {right} {top} {bottom}");
    }
}

#[test]
fn vp9_too_short_for_its_index() {
    use crate::decoder::vp9_parser::Parser;
    for data in [&[][..], &[0xc0], &[0xdf], &[0xc9, 0xc9], &[0xff; 8]] {
        let _ = Parser::default().parse_chunk(data);
    }
}
