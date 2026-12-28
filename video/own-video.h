// SPDX-License-Identifier: GPL-3.0-or-later
// The decoder in core/, for the service
#pragma once
#include <stddef.h>
#include <stdint.h>
extern "C" {
struct OwnVideo;
struct OwnPicture {
	uint64_t index;	// Of the data it came from
	const uint8_t *data;	// Brightness, then color in pairs (NV12, or P010 with ten). Valid until the next call
	size_t row, rows;	// Bytes in a row; rows until the color starts
	uint32_t x, y, width, height;	// The part to show
	bool ten;
	uint8_t color[4];	// Range (1 full, 2 limited), primaries, transfer, matrix (ISO 23001-8)
};
bool own_video_present();
bool own_video_share(uint32_t group);
OwnVideo *own_video_open(uint32_t codec);	// 0 H.264, 1 VP9, 2 AV1
bool own_video_decode(OwnVideo *, const uint8_t *data, size_t size, uint64_t index);	// False: beyond the chip
void own_video_drain(OwnVideo *);
void own_video_flush(OwnVideo *);
bool own_video_next(OwnVideo *, OwnPicture *);
uint32_t own_video_delay(OwnVideo *);
size_t own_video_error(OwnVideo *, char *, size_t);
void own_video_close(OwnVideo *);
}
