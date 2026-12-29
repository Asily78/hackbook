// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Google's camera service only knows USB cameras, and the camera of a Mac hangs on Apple's image processor. This program is a
 * USB camera on the kernel's virtual host controller (vhci_hcd): it answers what the kernel's USB camera driver asks, and hands
 * on the pictures of the image processor. The camera and its light are on only while an app takes pictures.
 */
#include <linux/videodev2.h>
#include <linux/usb/ch9.h>
#include <linux/usb/video.h>
#include <sys/mman.h>

#ifdef FAKE
#define SENSOR "vivid"	/* The virtual machine has no camera */
#else
#define SENSOR "apple-isp"
#endif
#define BUFFERS 4
#define URBS 64
#define HEAD 2	/* Bytes before each picture */
#define SECOND 10000000	/* In the units of USB cameras */

static struct { uint16_t w, h; } size[12];
static int sizes, fd = -1, usb, streaming;
static char node[32];
#define OWN "/dev/own-camera"
static struct { unsigned char *at; size_t len; } buffer[BUFFERS];
static uint32_t stride, width, height;	/* Of the picture that comes from the image processor */
static int hd;	/* Its colours follow the rules for HD video. Otherwise those for SD */
static int zoom = 100;	/* In percent, from the app My Mac */
static unsigned char *out;	/* The picture on its way: HEAD bytes, then YUYV */
static size_t out_size, out_len, out_at;
static unsigned char toggle;
static struct { uint32_t seq, len; } urb[URBS];
static unsigned int urbs;
static struct uvc_streaming_control now;
static unsigned int frames;

static void say(const char *a, const char *b, int n)
{
	char line[200];
	int len = snprintf(line, sizeof line, "<4>hackbook: camera: %s%s %d\n", a, b, n), k = open("/dev/kmsg", O_WRONLY);
	write(k, line, len);
	close(k);
}

/* ---- The image processor ---- */

static int sensor(void)
{
	for (int i = -1; i < 16; i++) {
		struct v4l2_capability c = {};
		if (i < 0)
			strcpy(node, OWN);	/* From an earlier run */
		else
			snprintf(node, sizeof node, "/dev/video%d", i);
		int k = open(node, O_RDWR | O_NONBLOCK);
		if (k < 0)
			continue;
		if (!ioctl(k, VIDIOC_QUERYCAP, &c) && !strcmp((char *)c.driver, SENSOR) && c.device_caps & V4L2_CAP_VIDEO_CAPTURE)
			return k;
		close(k);
	}
	return -1;
}

/* Google's camera service would show the image processor as a second camera that nobody can use */
static void hide(int k)
{
	struct stat st;
	if (!strcmp(node, OWN) || fstat(k, &st))
		return;
	unlink(OWN);
	if (!mknod(OWN, S_IFCHR | 0600, st.st_rdev)) {
		unlink(node);
		strcpy(node, OWN);
	}
}

static void add(int w, int h)
{
	if (w < h || w > 1920 || sizes == sizeof size / sizeof *size)
		return;
	for (int i = 0; i < sizes; i++)
		if (size[i].w == w && size[i].h == h)
			return;
	size[sizes].w = w;
	size[sizes++].h = h;
}

static struct v4l2_format format(int w, int h)
{
	struct v4l2_format f = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
	f.fmt.pix.width = w;
	f.fmt.pix.height = h;
	f.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
	return f;
}

static void list(int k)
{
	static const uint16_t want[][2] = { {1280, 720}, {1920, 1080}, {640, 480}, {1440, 1080} };	/* The first is the usual one */
	for (unsigned int i = 0; i < sizeof want / sizeof *want; i++) {
		struct v4l2_format f = format(want[i][0], want[i][1]);
		if (!ioctl(k, VIDIOC_TRY_FMT, &f) && f.fmt.pix.pixelformat == V4L2_PIX_FMT_NV12 &&
		    f.fmt.pix.width == want[i][0] && f.fmt.pix.height == want[i][1])
			add(want[i][0], want[i][1]);
	}
	for (int i = 0; i < 16; i++) {
		struct v4l2_frmsizeenum s = { .index = i, .pixel_format = V4L2_PIX_FMT_NV12 };
		if (ioctl(k, VIDIOC_ENUM_FRAMESIZES, &s) || s.type != V4L2_FRMSIZE_TYPE_DISCRETE)
			break;
		add(s.discrete.width, s.discrete.height);
	}
}

static void stop(void)
{
	int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (fd < 0)
		return;
	ioctl(fd, VIDIOC_STREAMOFF, &type);
	for (int i = 0; i < BUFFERS; i++) {
		if (buffer[i].at)
			munmap(buffer[i].at, buffer[i].len);
		buffer[i].at = NULL;
	}
	close(fd);
	fd = -1;
	out_len = out_at = 0;
	say("off, pictures:", "", frames);
}

static void look(void)
{
	char b[8] = "";
	int k = open("/data/vendor/own-mac/zoom", O_RDONLY), z = 0;
	if (k >= 0) {
		read(k, b, sizeof b - 1);
		close(k);
	}
	for (char *c = b; *c >= '0' && *c <= '9'; c++)
		z = z * 10 + *c - '0';
	zoom = z >= 100 && z <= 400 ? z : 100;
}

static int start(void)
{
	int w = size[now.bFrameIndex - 1].w, h = size[now.bFrameIndex - 1].h, type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	look();
	for (int i = 0; zoom > 100 && i < sizes; i++)	/* What is cut out of a larger picture keeps its detail */
		if (size[i].w > w && size[i].w * h == size[i].h * w)
			w = size[i].w, h = size[i].h;
	struct v4l2_format f = format(w, h);
	struct v4l2_streamparm p = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
	struct v4l2_requestbuffers r = { .count = BUFFERS, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
	const char *what = "open";

	frames = 0;
	fd = open(node, O_RDWR | O_NONBLOCK);
	if (fd < 0)
		goto bad;
	what = "format";
	if (ioctl(fd, VIDIOC_S_FMT, &f) || f.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12 || (int)f.fmt.pix.width != w || (int)f.fmt.pix.height != h)
		goto bad;
	stride = f.fmt.pix.bytesperline;
	hd = f.fmt.pix.ycbcr_enc == V4L2_YCBCR_ENC_709;
	width = w;
	height = h;
	p.parm.capture.timeperframe.numerator = 1;
	p.parm.capture.timeperframe.denominator = 30;
	ioctl(fd, VIDIOC_S_PARM, &p);
	what = "buffers";
	if (ioctl(fd, VIDIOC_REQBUFS, &r) || r.count < 2)
		goto bad;
	for (unsigned int i = 0; i < r.count && i < BUFFERS; i++) {
		struct v4l2_buffer b = { .index = i, .type = r.type, .memory = r.memory };
		if (ioctl(fd, VIDIOC_QUERYBUF, &b) || b.length < stride * h * 3 / 2)
			goto bad;
		void *at = mmap(NULL, b.length, PROT_READ, MAP_SHARED, fd, b.m.offset);
		if (at == MAP_FAILED)
			goto bad;
		buffer[i].at = at;
		buffer[i].len = b.length;
		if (ioctl(fd, VIDIOC_QBUF, &b))
			goto bad;
	}
	what = "start";
	if (ioctl(fd, VIDIOC_STREAMON, &type))
		goto bad;
	say("on, ", w == 1920 ? "1920 x" : w == 1280 ? "1280 x" : "height", h);
	return 0;
bad:
	say("did not start: ", what, errno);
	stop();
	return -1;
}

/* One line of a plane between two of its lines, then between two points. n is 1 for light and 2 for the colours */
static void between(unsigned char *restrict to, const unsigned char *in, uint32_t y, uint32_t rows, uint32_t from, uint32_t step, int count, int columns, int n)
{
	static unsigned char line[4096];
	uint32_t row = y >> 16, part = y >> 8 & 255;
	const unsigned char *restrict a = in + row * stride, *restrict b = in + (row + 1 < rows ? row + 1 : row) * stride;
	for (int x = 0; x < columns * n; x++)
		line[x] = (a[x] * (256 - part) + b[x] * part + 128) >> 8;
	for (int k = 0; k < n; k++)
		line[columns * n + k] = line[(columns - 1) * n + k];
	for (int x = 0; x < count; x++, from += step) {
		uint32_t at = (from >> 16) * n, f = from >> 8 & 255;
		for (int k = 0; k < n; k++)
			to[(x * n + k) * 2] = (line[at + k] * (256 - f) + line[at + n + k] * f + 128) >> 8;
	}
}

/* The middle of the picture, as large as the whole one */
static void closer(const unsigned char *in, int w, int h)
{
	uint32_t dx = ((uint64_t)width << 16) * 100 / zoom / w, dy = ((uint64_t)height << 16) * 100 / zoom / h;
	uint32_t x0 = ((width << 16) - dx * w) / 2, y0 = ((height << 16) - dy * h) / 2;
	for (int y = 0; y < h; y++) {
		unsigned char *o = out + HEAD + y * w * 2;
		between(o, in, y0 + dy * y, height, x0, dx, w, width, 1);
		between(o + 1, in + stride * height, (y0 + dy * y) / 2, height / 2, x0 / 2, dx, w / 2, width / 2, 2);
	}
}

/*
 * The image processor makes video: black is 16, white is 235, and the colours are those of HD (BT.709). Android reads every USB
 * camera like a photo: 0 to 255, with the colours of a JPEG (BT.601). Without this the picture looks pale. In parts of 8192.
 */
static void colors(unsigned char *restrict o, int pairs)
{
	const int yu = hd ? 947 : 0, yv = hd ? 1829 : 0, uu = hd ? 9231 : 9326, uv = hd ? -1032 : 0, vu = hd ? -676 : 0, vv = hd ? 9171 : 9326, half = 4096;
#define BYTE(v) ({ int r = (v) >> 13; r < 0 ? 0 : r > 255 ? 255 : r; })
#pragma clang loop vectorize(enable) interleave(enable)
	for (int i = 0; i < pairs; i++) {
		int u = o[4 * i + 1] - 128, v = o[4 * i + 3] - 128, more = yu * u + yv * v + half;
		int a = (o[4 * i] - 16) * 9539 + more, b = (o[4 * i + 2] - 16) * 9539 + more;
		int cu = uu * u + uv * v + half + (128 << 13), cv = vu * u + vv * v + half + (128 << 13);
		o[4 * i] = BYTE(a);
		o[4 * i + 1] = BYTE(cu);
		o[4 * i + 2] = BYTE(b);
		o[4 * i + 3] = BYTE(cv);
	}
}

/* NV12 to YUYV: both lines of a pair share their colours */
static void picture(const unsigned char *in)
{
	int w = size[now.bFrameIndex - 1].w, h = size[now.bFrameIndex - 1].h;
	const unsigned char *color = in + stride * height;

	out[0] = HEAD;
	out[1] = UVC_STREAM_EOH | UVC_STREAM_EOF | toggle;
	toggle ^= UVC_STREAM_FID;
	if (frames % 15 == 0)	/* It may change while the camera is on */
		look();
	if (zoom > 100 || w != (int)width)
		closer(in, w, h);
	else for (int y = 0; y < h; y++) {
		const unsigned char *restrict l = in + y * stride, *restrict c = color + y / 2 * stride;
		unsigned char *restrict o = out + HEAD + y * w * 2;
		for (int x = 0; x < w; x++) {
			o[2 * x] = l[x];
			o[2 * x + 1] = c[x];
		}
	}
	for (int y = 0; y < h; y++)
		colors(out + HEAD + y * w * 2, w / 2);
	out_len = HEAD + w * h * 2;
	out_at = 0;
	frames++;
}

static void take(void)
{
	struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
	while (!ioctl(fd, VIDIOC_DQBUF, &b)) {
		if (!out_len && !(b.flags & V4L2_BUF_FLAG_ERROR) && b.index < BUFFERS)
			picture(buffer[b.index].at);
		ioctl(fd, VIDIOC_QBUF, &b);
	}
}

/* ---- What the camera says about itself ---- */

static unsigned char config[1024];
static int config_len;
static const unsigned char device[18] = { 18, USB_DT_DEVICE, 0x00, 0x02, 0xef, 2, 1, 64, 0x6b, 0x1d, 0x02, 0x01, 0x00, 0x01, 1, 2, 0, 1 };

static void put(int n, const unsigned char *b)
{
	memcpy(config + config_len, b, n);
	config_len += n;
}
#define PUT(...) put(sizeof (unsigned char[]){ __VA_ARGS__ }, (const unsigned char[]){ __VA_ARGS__ })
#define W(x) (x) & 255, (x) >> 8 & 255
#define D(x) W(x), (x) >> 16 & 255, (x) >> 24 & 255

static uint32_t bytes(int i)
{
	return size[i].w * size[i].h * 2;
}

static void describe(void)
{
	static const unsigned char yuy2[16] = { 0x59, 0x55, 0x59, 0x32, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 };
	int control, video;

	PUT(9, USB_DT_CONFIG, 0, 0, 2, 1, 0, 0xc0, 0);
	PUT(8, USB_DT_INTERFACE_ASSOCIATION, 0, 2, USB_CLASS_VIDEO, UVC_SC_VIDEO_INTERFACE_COLLECTION, 0, 2);
	PUT(9, USB_DT_INTERFACE, 0, 0, 0, USB_CLASS_VIDEO, UVC_SC_VIDEOCONTROL, 0, 2);
	control = config_len;
	PUT(13, USB_DT_CS_INTERFACE, UVC_VC_HEADER, W(0x0110), 0, 0, D(48000000), 1, 1);
	PUT(18, USB_DT_CS_INTERFACE, UVC_VC_INPUT_TERMINAL, 1, W(UVC_ITT_CAMERA), 0, 0, W(0), W(0), W(0), 3, 0, 0, 0);
	PUT(9, USB_DT_CS_INTERFACE, UVC_VC_OUTPUT_TERMINAL, 2, W(UVC_TT_STREAMING), 0, 1, 0);
	config[control + 5] = config_len - control;
	PUT(9, USB_DT_INTERFACE, 1, 0, 1, USB_CLASS_VIDEO, UVC_SC_VIDEOSTREAMING, 0, 0);
	video = config_len;
	PUT(14, USB_DT_CS_INTERFACE, UVC_VS_INPUT_HEADER, 1, 0, 0, 0x81, 0, 2, 0, 0, 0, 1, 0);
	PUT(27, USB_DT_CS_INTERFACE, UVC_VS_FORMAT_UNCOMPRESSED, 1, sizes);
	put(16, yuy2);
	PUT(16, 1, 0, 0, 0, 0);
	for (int i = 0; i < sizes; i++)
		PUT(30, USB_DT_CS_INTERFACE, UVC_VS_FRAME_UNCOMPRESSED, i + 1, 0, W(size[i].w), W(size[i].h), D(bytes(i) * 240), D(bytes(i) * 240),
		    D(bytes(i)), D(SECOND / 30), 1, D(SECOND / 30));
	PUT(6, USB_DT_CS_INTERFACE, UVC_VS_COLORFORMAT, 1, 1, 4);
	config[video + 4] = config_len - video;
	config[video + 5] = (config_len - video) >> 8;
	PUT(7, USB_DT_ENDPOINT, 0x81, USB_ENDPOINT_XFER_BULK, W(512), 0);
	config[2] = config_len;
	config[3] = config_len >> 8;
}

/* ---- USB ---- */

static uint32_t be(uint32_t v) { return __builtin_bswap32(v); }

static void gone(void)
{
	say("the virtual USB port is gone", "", 0);
	stop();
	exit(0);
}

static void all(int fd, const void *b, size_t n)
{
	for (ssize_t k; n; b = (const char *)b + k, n -= k)
		if ((k = write(fd, b, n)) <= 0)
			gone();
}

static void reply(uint32_t seq, int status, int len, const void *data, int in)
{
	static unsigned char b[48 + 65536];
	uint32_t *h = (uint32_t *)b;
	memset(b, 0, 48);
	h[0] = be(3);	/* USBIP_RET_SUBMIT */
	h[1] = be(seq);
	h[5] = be(status);
	h[6] = be(len);
	if (in && len)
		memcpy(b + 48, data, len);
	all(usb, b, 48 + (in ? len : 0));
}

static void settle(struct uvc_streaming_control *c)
{
	if (!c->bFrameIndex || c->bFrameIndex > sizes)
		c->bFrameIndex = 1;
	c->bmHint = 1;
	c->bFormatIndex = 1;
	c->dwFrameInterval = SECOND / 30;
	c->dwMaxVideoFrameSize = bytes(c->bFrameIndex - 1);
	c->dwMaxPayloadTransferSize = c->dwMaxVideoFrameSize + HEAD;
	c->dwClockFrequency = 48000000;
	c->bPreferedVersion = c->bMinVersion = c->bMaxVersion = 1;
}

static int text(int i, unsigned char *b)
{
	const char *s = i == 1 ? "hackbook" : "Built-in Camera";
	int n = 2;
	b[1] = USB_DT_STRING;
	if (!i)
		b[2] = 9, b[3] = 4, n = 4;
	for (; i && *s; s++)
		b[n++] = *s, b[n++] = 0;
	return b[0] = n;
}

/* A control request. The answer's length, or less than 0 to refuse */
static int ask(const struct usb_ctrlrequest *r, unsigned char *b, int len)
{
	static struct uvc_streaming_control probe;
	struct uvc_streaming_control c = {};
	int value = r->wValue, n = 0;

	switch (r->bRequestType << 8 | r->bRequest) {
	case 0x8000 | USB_REQ_GET_DESCRIPTOR:
		if (value >> 8 == USB_DT_DEVICE)
			memcpy(b, device, n = sizeof device);
		else if (value >> 8 == USB_DT_CONFIG)
			memcpy(b, config, n = config_len);
		else if (value >> 8 == USB_DT_STRING && (value & 255) < 3)
			n = text(value & 255, b);
		else
			return -1;
		return n < r->wLength ? n : r->wLength;
	case 0x8000 | USB_REQ_GET_CONFIGURATION:
		return b[0] = 1, 1;
	case 0x8000 | USB_REQ_GET_STATUS:
		return b[0] = 1, b[1] = 0, 2;
	case 0x8100 | USB_REQ_GET_STATUS:
	case 0x8200 | USB_REQ_GET_STATUS:
		return b[0] = b[1] = 0, 2;
	case 0x8100 | USB_REQ_GET_INTERFACE:
		return b[0] = 0, 1;
	case 0x0100 | USB_REQ_SET_INTERFACE:
		return value ? -1 : 0;
	case 0x0000 | USB_REQ_SET_CONFIGURATION:
	case 0x0000 | USB_REQ_CLEAR_FEATURE:
	case 0x0000 | USB_REQ_SET_FEATURE:
	case 0x0200 | USB_REQ_CLEAR_FEATURE:
		return 0;
	}
	/* The camera's own requests: only to try and to choose a size */
	if ((r->bRequestType & 0x7f) != 0x21 || r->wIndex != 1 || (value >> 8 != UVC_VS_PROBE_CONTROL && value >> 8 != UVC_VS_COMMIT_CONTROL))
		return -1;
	n = r->wLength < 34 ? r->wLength : 34;
	switch (r->bRequest) {
	case UVC_SET_CUR:
		if (len < 26)
			return -1;
		memcpy(&c, b, len < 34 ? len : 34);
		settle(&c);
		probe = c;
		if (value >> 8 == UVC_VS_COMMIT_CONTROL)
			now = c;
		return 0;
	case UVC_GET_CUR:
		c = probe;
		break;
	case UVC_GET_MIN:
	case UVC_GET_MAX:
	case UVC_GET_DEF:
		c.bFrameIndex = r->bRequest == UVC_GET_DEF ? 1 : probe.bFrameIndex;
		break;
	case UVC_GET_LEN:
		return b[0] = 34, b[1] = 0, 2;
	case UVC_GET_INFO:
		return b[0] = 3, 1;
	default:
		return -1;
	}
	settle(&c);
	memcpy(b, &c, n);
	return n;
}

static void feed(void)
{
	unsigned int done = 0;
	for (; done < urbs && out_len; done++) {
		size_t n = out_len - out_at < urb[done].len ? out_len - out_at : urb[done].len;
		reply(urb[done].seq, 0, n, out + out_at, 1);
		out_at += n;
		if (out_at == out_len)
			out_len = out_at = 0;
	}
	urbs -= done;
	memmove(urb, urb + done, urbs * sizeof *urb);
}

static void request(void)
{
	static unsigned char b[4096];
	uint32_t h[12];
	size_t have = 0;

	for (ssize_t k; have < sizeof h; have += k)
		if ((k = read(usb, (char *)h + have, sizeof h - have)) <= 0)
			gone();
	uint32_t seq = be(h[1]), in = be(h[3]), ep = be(h[4]), len = be(h[6]);

	if (be(h[0]) == 2) {	/* USBIP_CMD_UNLINK */
		uint32_t back[12] = { be(4), h[1] }, which = be(h[5]);
		for (unsigned int i = 0; i < urbs; i++)
			if (urb[i].seq == which) {
				memmove(urb + i, urb + i + 1, (--urbs - i) * sizeof *urb);
				back[5] = be(-104);	/* ECONNRESET: it was still here */
				break;
			}
		all(usb, back, sizeof back);
		if (!urbs) {	/* The app is done with the camera */
			streaming = 0;
			stop();
		}
		return;
	}
	if (!in && len > sizeof b)
		gone();
	for (size_t k = 0; !in && k < len;) {
		ssize_t n = read(usb, b + k, len - k);
		if (n <= 0)
			gone();
		k += n;
	}
	if (ep == 1 && in && len <= 65536 && urbs < URBS) {
		if (!streaming) {
			streaming = 1;
			start();
		}
		urb[urbs].seq = seq;
		urb[urbs++].len = len;
		return;
	}
	int n = ep ? -1 : ask((struct usb_ctrlrequest *)&h[10], b, len);
	reply(seq, n < 0 ? -32 : 0, n < 0 ? 0 : in ? n : (int)len, b, in);	/* -32: refused */
}

int main(void)
{
	char line[64];
	int pair[2], big = 1 << 20, k;

	for (int i = 0; (k = sensor()) < 0; i++) {	/* The driver may come later. A Mac without one needs no program */
		if (i == 150)
			poll(NULL, 0, -1);
		sleep(2);
	}
	list(k);
	hide(k);
	close(k);
	if (!sizes)
		return say("no size that Android can use", "", 0), 0;
	describe();
	now.bFrameIndex = 1;
	settle(&now);
	for (int i = 0; i < sizes; i++)
		out_size = bytes(i) + HEAD > out_size ? bytes(i) + HEAD : out_size;
	out = mmap(NULL, out_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (out == MAP_FAILED || syscall(__NR_socketpair, 1, 1, 0, pair) < 0)
		return 1;
	syscall(__NR_setsockopt, pair[0], 1, 7, &big, sizeof big);	/* SO_SNDBUF */
	usb = pair[0];
	snprintf(line, sizeof line, "0 %d 1 %d", pair[1], USB_SPEED_HIGH);
	k = open("/sys/devices/platform/vhci_hcd.0/attach", O_WRONLY);
	if (k < 0 || write(k, line, strlen(line)) < 0)
		return say("no virtual USB port", "", errno), 1;
	close(k);
	close(pair[1]);
	say("ready, sizes:", "", sizes);

	for (int bad = 0;;) {
		struct pollfd p[2] = { { .fd = usb, .events = POLLIN }, { .fd = out_len ? -1 : fd, .events = POLLIN } };
		if (poll(p, 2, streaming && fd < 0 && bad < 5 ? 1000 : -1) == 0) {	/* It did not start, or stopped by itself */
			bad++;
			start();
			continue;
		}
		if (p[1].revents & POLLERR)
			stop();
		else if (p[1].revents) {
			take();
			bad = 0;
		}
		if (p[0].revents)
			request();
		if (!streaming)
			bad = 0;
		feed();
	}
}
