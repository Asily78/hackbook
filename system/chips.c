// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Do the video decoder and the Neural Engine work? Each does something whose right answer macOS has already given, once to compare
 * and many times for the speed.	own-chips video CLIP | own-chips neural PROGRAMS
 */
#include <linux/videodev2.h>
#include <linux/media.h>
#include <sys/mman.h>
#include <drm/drm.h>
#include <drm/ane_accel.h>

#ifdef FAKE
#define DECODER "visl"	/* Takes everything and decodes nothing */
#else
#define DECODER "avd"
#endif

static const char *part;
static void say(const char *a, long n)
{
	char line[200];
	int len = snprintf(line, sizeof line, "<4>hackbook: %s: %s %ld\n", part, a, n), k = open("/dev/kmsg", O_WRONLY);
	write(k, line, len);
	write(1, line + 3, len - 3);
	close(k);
}
static int bad(const char *a) { say(a, errno); return 1; }
static long now(void)	/* Microseconds */
{
	struct __kernel_timespec t;
	syscall(__NR_clock_gettime, 1, &t);
	return t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
static void *room(size_t n)
{
	void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	return p == MAP_FAILED ? NULL : p;
}
static unsigned char *slurp(const char *path, size_t *n)
{
	int fd = open(path, O_RDONLY);
	long size = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
	unsigned char *b = size > 0 ? room(size) : NULL;
	lseek(fd, 0, SEEK_SET);
	for (*n = 0; b && *n < (size_t)size;) {
		ssize_t r = read(fd, b + *n, size - *n);
		if (r <= 0)
			return NULL;
		*n += r;
	}
	return b;
}
#define SEED 0xcbf29ce484222325ull
static uint64_t sum(uint64_t h, const void *p, size_t n)
{
	for (const uint64_t *w = p; n >= 8; n -= 8)
		h = (h ^ *w++) * 0x100000001b3ull;
	return h;
}
/* The node of a device, whatever Android calls it: /sys tells its numbers */
static int node(const char *kind, const char *name)
{
	char path[80], b[32] = "";
	snprintf(path, sizeof path, "/sys/%s/%s/dev", kind, name);
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;
	read(fd, b, sizeof b - 1);
	close(fd);
	char *c = strchr(b, ':');
	if (!c)
		return -1;
	snprintf(path, sizeof path, "/dev/.own-%s", name);
	unlink(path);
	if (mknod(path, S_IFCHR | 0600, makedev(atoi(b), atoi(c + 1))))
		return -1;
	fd = open(path, O_RDWR | O_CLOEXEC);
	unlink(path);
	return fd;
}
static int numbered(const char *bus, const char *kind, int i)
{
	char name[24];
	snprintf(name, sizeof name, "%s%d", kind, i);
	return node(bus, name);
}

/* ---- Video: one H.264 picture, see tests/clip ---- */

struct clip {
	char magic[8];
	uint32_t w, h, size, pad;
	uint64_t right;
	int32_t profile, limits, level, sid, frame_bits, order, order_bits, refs, wide, high, sps_flags, pid, l0, l1, bipred, qp, qs, cqp, cqp2,
		pps_flags, ref_idc, idr, lsb, order_size;
	unsigned char data[];
};
#define IN V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE
#define OUT V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE

static int controls(int v, int request, struct v4l2_ext_control *c, int n)
{
	struct v4l2_ext_controls all = {.which = request < 0 ? V4L2_CTRL_WHICH_CUR_VAL : V4L2_CTRL_WHICH_REQUEST_VAL, .count = n, .request_fd = request < 0 ? 0 : request, .controls = c};
	return ioctl(v, VIDIOC_S_EXT_CTRLS, &all);
}
static unsigned char *buffer(int v, int type, size_t *n)
{
	struct v4l2_requestbuffers r = {.count = 1, .type = type, .memory = V4L2_MEMORY_MMAP};
	struct v4l2_plane p[VIDEO_MAX_PLANES] = {};
	struct v4l2_buffer b = {.type = type, .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = p};
	if (ioctl(v, VIDIOC_REQBUFS, &r) || ioctl(v, VIDIOC_QUERYBUF, &b))
		return NULL;
	*n = p[0].length;
	void *m = mmap(NULL, *n, PROT_READ | PROT_WRITE, MAP_SHARED, v, p[0].m.mem_offset);
	return m == MAP_FAILED ? NULL : m;
}
static int video(const struct clip *c, size_t size)
{
	static struct v4l2_ctrl_h264_sps sps;
	static struct v4l2_ctrl_h264_pps pps;
	static struct v4l2_ctrl_h264_scaling_matrix flat;
	static struct v4l2_ctrl_h264_decode_params now_;
	int v = -1, m = -1;
	if (size < sizeof *c || memcmp(c->magic, "OWNCLIP1", 8) || size != sizeof *c + c->size)
		return bad("no clip");
	for (int i = 0; i < 16 && v < 0; i++) {
		struct v4l2_capability q = {};
		v = numbered("class/video4linux", "video", i);
		if (v >= 0 && (ioctl(v, VIDIOC_QUERYCAP, &q) || strcmp((char *)q.driver, DECODER)))
			close(v), v = -1;
	}
	for (int i = 0; i < 16 && m < 0; i++) {
		struct media_device_info q = {};
		m = numbered("bus/media/devices", "media", i);
		if (m >= 0 && (ioctl(m, MEDIA_IOC_DEVICE_INFO, &q) || strcmp(q.driver, DECODER)))
			close(m), m = -1;
	}
	if (v < 0 || m < 0)
		return bad(v < 0 ? "no decoder" : "no media device");

	struct v4l2_format f = {.type = IN};
	f.fmt.pix_mp.width = c->w, f.fmt.pix_mp.height = (c->h + 15) & ~15, f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264_SLICE, f.fmt.pix_mp.num_planes = 1;
	f.fmt.pix_mp.plane_fmt[0].sizeimage = 1 << 20;
	if (ioctl(v, VIDIOC_S_FMT, &f))
		return bad("the format was refused");
	sps = (struct v4l2_ctrl_h264_sps){.profile_idc = c->profile, .constraint_set_flags = (c->limits >> 7 & 1) | (c->limits >> 5 & 2) | (c->limits >> 3 & 4) | (c->limits >> 1 & 8), .level_idc = c->level,
		.seq_parameter_set_id = c->sid, .chroma_format_idc = 1, .log2_max_frame_num_minus4 = c->frame_bits, .pic_order_cnt_type = c->order, .log2_max_pic_order_cnt_lsb_minus4 = c->order_bits,
		.max_num_ref_frames = c->refs, .pic_width_in_mbs_minus1 = c->wide, .pic_height_in_map_units_minus1 = c->high, .flags = c->sps_flags};
	pps = (struct v4l2_ctrl_h264_pps){.pic_parameter_set_id = c->pid, .seq_parameter_set_id = c->sid, .num_ref_idx_l0_default_active_minus1 = c->l0, .num_ref_idx_l1_default_active_minus1 = c->l1,
		.weighted_bipred_idc = c->bipred, .pic_init_qp_minus26 = c->qp, .pic_init_qs_minus26 = c->qs, .chroma_qp_index_offset = c->cqp, .second_chroma_qp_index_offset = c->cqp2, .flags = c->pps_flags};
	memset(&flat, 16, sizeof flat);
	now_.nal_ref_idc = c->ref_idc, now_.idr_pic_id = c->idr, now_.pic_order_cnt_lsb = c->lsb, now_.top_field_order_cnt = now_.bottom_field_order_cnt = c->lsb;
	now_.dec_ref_pic_marking_bit_size = 2, now_.pic_order_cnt_bit_size = c->order_size, now_.flags = V4L2_H264_DECODE_PARAM_FLAG_IDR_PIC;
	struct v4l2_ext_control first[] = {{.id = V4L2_CID_STATELESS_H264_DECODE_MODE, .value = V4L2_STATELESS_H264_DECODE_MODE_FRAME_BASED}, {.id = V4L2_CID_STATELESS_H264_START_CODE, .value = V4L2_STATELESS_H264_START_CODE_ANNEX_B},
		{.id = V4L2_CID_STATELESS_H264_SPS, .size = sizeof sps, .ptr = &sps}};
	struct v4l2_ext_control each[] = {{.id = V4L2_CID_STATELESS_H264_SPS, .size = sizeof sps, .ptr = &sps}, {.id = V4L2_CID_STATELESS_H264_PPS, .size = sizeof pps, .ptr = &pps},
		{.id = V4L2_CID_STATELESS_H264_SCALING_MATRIX, .size = sizeof flat, .ptr = &flat}, {.id = V4L2_CID_STATELESS_H264_DECODE_PARAMS, .size = sizeof now_, .ptr = &now_}};
	if (controls(v, -1, first, 3))
		return bad("the headers were refused");
	struct v4l2_format g = {.type = OUT};
	if (ioctl(v, VIDIOC_G_FMT, &g))
		return bad("no picture format");
	g.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
	if (ioctl(v, VIDIOC_S_FMT, &g) || g.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12)
		return bad("no NV12");
	const uint32_t row = g.fmt.pix_mp.plane_fmt[0].bytesperline, rows = g.fmt.pix_mp.height;
	size_t in_size, out_size;
	unsigned char *in = buffer(v, IN, &in_size), *out = buffer(v, OUT, &out_size);
	int in_type = IN, out_type = OUT, request;
	if (!in || !out || in_size < c->size || out_size < (size_t)row * rows * 3 / 2 || rows < c->h || row < c->w)
		return bad("no memory");
	if (ioctl(m, MEDIA_IOC_REQUEST_ALLOC, &request) || ioctl(v, VIDIOC_STREAMON, &in_type) || ioctl(v, VIDIOC_STREAMON, &out_type))
		return bad("it does not start");
	memcpy(in, c->data, c->size);
	const int runs = 200;
	long t = 0;
	for (int i = 0; i <= runs; i++) {
		struct v4l2_plane pi = {.bytesused = c->size}, po = {};
		struct v4l2_buffer bi = {.type = IN, .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = &pi, .flags = V4L2_BUF_FLAG_REQUEST_FD, .request_fd = request, .timestamp.tv_usec = i + 1};
		struct v4l2_buffer bo = {.type = OUT, .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = &po};
		struct pollfd p = {.fd = request, .events = POLLPRI};
		if (i == 1)
			t = now();
		if (controls(v, request, each, 4) || ioctl(v, VIDIOC_QBUF, &bo) || ioctl(v, VIDIOC_QBUF, &bi) || ioctl(request, MEDIA_REQUEST_IOC_QUEUE, 0))
			return bad("the picture was refused");
		if (poll(&p, 1, 2000) != 1)
			return bad("no answer, picture");
		if (ioctl(v, VIDIOC_DQBUF, &bi) || ioctl(v, VIDIOC_DQBUF, &bo) || (bi.flags | bo.flags) & V4L2_BUF_FLAG_ERROR)
			return bad("the decoder reports a mistake");
		if (ioctl(request, MEDIA_REQUEST_IOC_REINIT, 0))
			return bad("no second picture");
		if (i)
			continue;
		uint64_t h = SEED;
		for (uint32_t y = 0; y < c->h; y++)
			h = sum(h, out + (size_t)y * row, c->w);
		for (uint32_t y = 0; y < c->h / 2; y++)
			h = sum(h, out + (size_t)(rows + y) * row, c->w);
		if (h != c->right) {
			say("the picture is not the one of macOS, first bytes", out[0] << 16 | out[1] << 8 | out[2]);
#ifndef FAKE
			return 1;
#endif
		}
	}
	t = now() - t;
	say("works. 1080p pictures in a second:", t ? runs * 1000000l / t : 0);
	return 0;
}

/* ---- Neural Engine: our own networks, compiled by the macOS of this Mac ---- */

struct model { uint32_t program, table[4], in, out, millions; uint64_t right; };	/* Then the program and the four tables, each padded to 8 */

static uint16_t half(int k)	/* k / 256 */
{
	unsigned int a = k < 0 ? -k : k, e = 17;	/* 1024 / 256 is 4, and that is 2 to the 17 - 15 */
	if (!a)
		return 0;
	while (a < 1024)
		a <<= 1, e--;
	return (k < 0) << 15 | e << 10 | (a & 1023);
}
static int neural(const unsigned char *b, size_t size)
{
	const uint32_t count = size > 16 && !memcmp(b, "OWNNEUR1", 8) ? *(uint32_t *)(b + 8) : 0;
	size_t at = 16;
	if (!count)
		return bad("no programs");
#ifdef FAKE
	say("programs", count);
#endif
	for (uint32_t k = 0; k < count; k++) {
		const struct model *m = (void *)(b + at);
		struct drm_ane_h16_section s[4];
		at += sizeof *m;
		const unsigned char *program = b + at;
		at += (m->program + 7) & ~7u;
		for (int i = 0; i < 4; i++) {
			s[i] = (struct drm_ane_h16_section){.kind = i + 1, .size = m->table[i], .data_ptr = (uintptr_t)(b + at)};
			at += (m->table[i] + 7) & ~7u;
		}
		if (at > size)
			return bad("the programs are damaged");
		int fd = node("class/accel", "accel0");	/* One program for each time it is open */
		struct drm_ane_get_caps q = {};
		if (fd < 0)
			return bad("no engine");
		if (ioctl(fd, DRM_IOCTL_ANE_GET_CAPS, &q))
			return bad("no answer from the driver");
		if (!k)
			say("engine of family", q.chip_family);
		struct drm_ane_h16_load l = {.hwx_ptr = (uintptr_t)program, .hwx_size = m->program, .sections_ptr = (uintptr_t)s, .section_count = 4, .flags = DRM_ANE_H16_LOAD_SURFACES};
		long t = now();
		if (ioctl(fd, DRM_IOCTL_ANE_H16_LOAD, &l))
			return bad("the program was refused");
		say("loaded, microseconds:", now() - t);
		struct drm_ane_h16_buffer io[DRM_ANE_H16_SURFACES_MAX] = {};
		void *answer = NULL;
		for (uint32_t i = 0; i < l.surface_count && i < DRM_ANE_H16_SURFACES_MAX; i++) {
			const uint64_t n = i < 4 ? l.surface_size[i] : l.ext_surface_size[i - 4];
			const uint32_t way = i < 4 ? l.surface_direction[i] : l.ext_surface_direction[i - 4];
			uint16_t *p = room(n);
			if (!p || n < (way == 1 ? m->in : m->out))
				return bad("another size than expected");
			io[i] = (struct drm_ane_h16_buffer){(uintptr_t)p, n};
			if (way != 1) {
				answer = p;
				continue;
			}
			uint32_t r = 5;
			for (uint32_t j = 0; j < m->in / 2; j++)
				r = r * 1103515245u + 12345, p[j] = half((int)(r >> 16 & 2047) - 1024);
		}
		struct drm_ane_h16_exec e = {.buffers_ptr = (uintptr_t)io, .count = l.surface_count};
		if (!answer || ioctl(fd, DRM_IOCTL_ANE_H16_EXEC, &e))
			return bad("it did not finish");
		if (sum(SEED, answer, m->out) != m->right)
			return bad("another answer than macOS, network");
		say("the same answer as macOS, network", k + 1);
		if (m->millions) {
			const int runs = 100;
			e = (struct drm_ane_h16_exec){.count = l.surface_count, .flags = DRM_ANE_H16_EXEC_IN_PLACE};
			t = now();
			for (int i = 0; i < runs; i++)
				if (ioctl(fd, DRM_IOCTL_ANE_H16_EXEC, &e))
					return bad("it stopped in between");
			t = (now() - t) / runs;
			say("one run, microseconds:", t);
			say("works. Billion operations in a second:", t ? (long)m->millions * 1000 / t : 0);
		}
		close(fd);
	}
	return 0;
}

int main(int c, char **v)
{
	size_t n = 0;
	if (c != 3)
		return 2;
	part = v[1];
	const unsigned char *b = slurp(v[2], &n);
	if (!b)
		return bad("no file");
	return !strcmp(part, "video") ? video((const void *)b, n) : neural(b, n);
}
