// SPDX-License-Identifier: GPL-3.0-or-later
// Test only: plays a file from pieces.py with one of Android's decoders, as an app does. play NAME TYPE WIDTH HEIGHT FILE [flush|stop|view]
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>
typedef struct AMediaCodec AMediaCodec; typedef struct AMediaFormat AMediaFormat;
typedef struct { int32_t offset, size; int64_t time; uint32_t flags; } Info;
AMediaCodec *AMediaCodec_createCodecByName(const char *); AMediaCodec *AMediaCodec_createDecoderByType(const char *);
int AMediaCodec_getName(AMediaCodec *, char **);
int AMediaCodec_configure(AMediaCodec *, const AMediaFormat *, void *, void *, uint32_t);
int AMediaCodec_start(AMediaCodec *), AMediaCodec_stop(AMediaCodec *), AMediaCodec_flush(AMediaCodec *), AMediaCodec_delete(AMediaCodec *);
uint8_t *AMediaCodec_getInputBuffer(AMediaCodec *, size_t, size_t *), *AMediaCodec_getOutputBuffer(AMediaCodec *, size_t, size_t *);
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec *, int64_t), AMediaCodec_dequeueOutputBuffer(AMediaCodec *, Info *, int64_t);
int AMediaCodec_queueInputBuffer(AMediaCodec *, size_t, off_t, size_t, uint64_t, uint32_t), AMediaCodec_releaseOutputBuffer(AMediaCodec *, size_t, _Bool);
AMediaFormat *AMediaFormat_new(void), *AMediaCodec_getOutputFormat(AMediaCodec *);
void AMediaFormat_setString(AMediaFormat *, const char *, const char *), AMediaFormat_setInt32(AMediaFormat *, const char *, int32_t);
const char *AMediaFormat_toString(AMediaFormat *);
int ABinderProcess_startThreadPool(void);
// Pictures that go to a surface, the way a player shows them
typedef struct { uint32_t width, height, layers, format; uint64_t usage; uint32_t stride, a; uint64_t b; } Desc;
int AImageReader_newWithUsage(int32_t, int32_t, int32_t, uint64_t, int32_t, void **), AImageReader_getWindow(void *, void **), AImageReader_acquireNextImage(void *, void **);
void AImage_delete(void *); int AImage_getHardwareBuffer(void *, void **), AImage_getTimestamp(void *, int64_t *), AImage_getCropRect(void *, int32_t *);
void AHardwareBuffer_describe(void *, Desc *);
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(int n, char **a) {
	if (n < 6) return 2;
	ABinderProcess_startThreadPool();
	FILE *f = fopen(a[5], "rb"); if (!f) return 2;
	AMediaCodec *c = *a[1] == '?' ? AMediaCodec_createDecoderByType(a[2]) : AMediaCodec_createCodecByName(a[1]);
	if (!c) { printf("no such decoder\n"); return 1; }
	char *name = "?"; AMediaCodec_getName(c, &name);
	AMediaFormat *m = AMediaFormat_new();
	AMediaFormat_setString(m, "mime", a[2]); AMediaFormat_setInt32(m, "width", atoi(a[3])); AMediaFormat_setInt32(m, "height", atoi(a[4]));
	AMediaFormat_setInt32(m, "color-format", 0x7f420888);
	void *reader = 0, *window = 0; int shown = 0;
	if (n > 6 && *a[6] == 'v') {
		if (AImageReader_newWithUsage(atoi(a[3]), atoi(a[4]), 0x22, 0x100, 4, &reader) || AImageReader_getWindow(reader, &window)) { printf("no surface\n"); return 1; }
	}
	int e = AMediaCodec_configure(c, m, window, 0, 0); if (!e) e = AMediaCodec_start(c);
	if (e) { printf("%s does not start: %d\n", name, e); return 1; }
	const char *way = n > 6 && !window ? a[6] : "";
	int in = 0, out = 0, end = 0, quiet = 0, wrong = 0, turned = 0; int64_t last = -1; double from = now(); unsigned long sum = 0, order = 5381;
	while (quiet < 400) {
		if (!end) {
			ssize_t i = AMediaCodec_dequeueInputBuffer(c, 0);
			if (i >= 0) {
				size_t room; uint8_t *b = AMediaCodec_getInputBuffer(c, i, &room); uint32_t size;
				if (fread(&size, 4, 1, f) == 1 && size <= room && fread(b, 1, size, f) == size) AMediaCodec_queueInputBuffer(c, i, 0, size, in++ * 40000ull, 0);
				else { AMediaCodec_queueInputBuffer(c, i, 0, 0, in * 40000ull, 4); end = 1; }
			} else if (i < -1) { printf("%s: input %zd\n", name, i); return 1; }
		}
		Info o; ssize_t i = AMediaCodec_dequeueOutputBuffer(c, &o, 10000);
		if (i >= 0) {
			quiet = 0;
			if (o.size || (window && !(o.flags & 4))) {
				out++; if (o.time <= last) wrong++; last = o.time; order = order * 33 + o.time / 40000;
				size_t room; uint8_t *b = AMediaCodec_getOutputBuffer(c, i, &room); if (b && !window) for (int k = 0; k < o.size; k += 997) sum += b[o.offset + k];
			}
			AMediaCodec_releaseOutputBuffer(c, i, window != 0);
			for (int k = 0; window && k < 300; k++) {	// Every picture has to arrive before the next one is sent
				void *g, *h; if (AImageReader_acquireNextImage(reader, &g)) { if (o.flags & 4 && !o.size) break; usleep(1000); continue; }
				Desc d; int32_t r[4]; AImage_getHardwareBuffer(g, &h); AHardwareBuffer_describe(h, &d); AImage_getCropRect(g, r);
				if (!shown++) printf("  shown as %ux%u, format %x, stride %u, usage %llx, crop %d %d %d %d\n", d.width, d.height, d.format, d.stride, (unsigned long long)d.usage, r[0], r[1], r[2], r[3]);
				AImage_delete(g); break;
			}
			if (o.flags & 4) { quiet = -1; break; }
			if (out == 5 && !turned && *way) {
				turned = 1; rewind(f); in = end = 0; last = -1;
				if (*way == 'f') e = AMediaCodec_flush(c); else { e = AMediaCodec_stop(c); if (!e) e = AMediaCodec_configure(c, m, 0, 0, 0); if (!e) e = AMediaCodec_start(c); }
				if (e) { printf("%s: %s %d\n", name, way, e); return 1; }
				out = 0;
			}
		} else if (i == -2) { AMediaFormat *g = AMediaCodec_getOutputFormat(c); if (!*way) printf("  %s\n", AMediaFormat_toString(g)); }
		else if (i == -1) quiet++; else if (i != -3) { printf("%s: output %zd\n", name, i); return 1; }
	}
	printf("%s %s: %d pieces, %d pictures, %d out of order, %s, %.1f a second, sum %lu, order %lx\n", name, way, in, out, wrong, quiet < 0 ? "ended" : "STUCK", out / (now() - from), sum, order);
	if (window) { printf("  %d pictures shown\n", shown); if (shown < out - 1) wrong++; }
	AMediaCodec_stop(c); AMediaCodec_delete(c);
	return quiet >= 0 || wrong;
}
