// SPDX-License-Identifier: GPL-3.0-or-later
// See program.h. The rules for the pieces (tiles) that a layer is cut into, the registers and the file follow vane
// (MIT, Copyright 2026 Bartosz Nitka); the four tables follow libane of omarchy-ane (MIT, Copyright 2026 Joshua Warren).
#include "program.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace engine {
using u32 = uint32_t;
using u64 = uint64_t;

uint16_t half(float f)
{
	_Float16 h = f;
	uint16_t b;
	memcpy(&b, &h, 2);
	return b == 0x8000 ? 0 : b;
}
float whole(uint16_t b)
{
	_Float16 h;
	memcpy(&h, &b, 2);
	return h;
}

namespace {
constexpr u64 ROOM = 0x200000, CHUNK = 0x10000;	// The memory inside the engine, and the weights that one unit takes
u64 up(u64 v, u64 a) { return (v + a - 1) / a * a; }
u64 parts(u64 a, u64 b) { return (a + b - 1) / b; }
u32 log(u64 n) { u32 l = 0; while ((1ull << l) < n) l++; return l; }
u32 bits(float f) { u32 b; memcpy(&b, &f, 4); return b; }

enum : u32 {
	WIN = 0x04, HIN = 0x08, CIN = 0x0c, DIN = 0x10, WOUT = 0x14, HOUT = 0x18, COUT = 0x1c, DOUT = 0x20, BATCH = 0x24, KERNEL = 0x28,
	GROUPS = 0x30, HEIGHT = 0x34, COMMON = 0x3c, TILE = 0x40, PLANE_TILE = 0x44, SPREAD = 0x48, TARGET = 0x4c, SHIFT = 0x50,
	COMPARE = 0x4100, SRC1 = 0x4104, SRC2 = 0x4108, SRC1_BASE = 0x4110, SRC2_BASE = 0x4124, RES = 0x4148, RES_BASE = 0x414c,
	PLANE_OP = 0x4500, PLANE_BIAS = 0x4504, PLANE_SCALE = 0x4508, PLANE_EPS = 0x450c, PLANE_IN = 0x4510, PLANE_MEAN = 0x4514,
	NE_CFG = 0x4900, NE_OP = 0x4904, NE_BIAS = 0x490c, NE_SCALE = 0x4910,
	DEP1 = 0x4d00, DEP2 = 0x4d04, DMA1 = 0x4d08, DMA2 = 0x4d0c, FROM1 = 0x4d10, FROM2 = 0x4d28, FMT1 = 0x4d68, FMT2 = 0x4d6c,
	RES_DEP = 0x5100, TO = 0x5108, RES_FMT = 0x5138,
	STAGE = 0x5500, WEIGHTS = 0x5510, SLOT = 0x5520, OFFSET = 0x5560, SIZE = 0x55a0, LUT = 0x5610, LUT_SIZE = 0x5614, LUT_BASE = 0x5618,
};

// The shape of a convolution, in the words of the registers
struct Shape {
	u32 h, w, cin, cout, kh, kw, sy, sx, top, left, ho, wo;
	bool depth;
	bool one() const { return kh == 1 && kw == 1 && sy == 1 && sx == 1; }
	bool sparse() const { return kh == 3 && kw == 3 && sx == 2 && sy == 2; }
	u32 lines() const { return depth ? 1 : cin; }
	u32 win() const { return sx == 1 ? w : std::min<u32>(w, (wo - 1) * sx + up(kw, sx) - left); }
	u32 hin() const { return sy == 1 ? h : std::min<u32>(h, (ho - 1) * sy + up(kh, sy) - top); }
};
struct Block { u32 first, count; };

std::vector<Block> blocks(const Shape &s, const Tiling &t, u32 g)
{
	std::vector<Block> b;
	if (s.depth && t.f == 4) {
		for (u32 o = g; o < s.cout; o += 16)
			b.push_back({o, 1});
		return b;
	}
	const u32 groups = 1u << t.f, size = 1u << (s.depth ? 0 : t.ocg), round = groups * size, full = s.cout / round, rest = s.cout % round;
	for (u32 r = 0; r < full; r++)
		b.push_back({r * round + g * size, size});
	const u32 base = rest / groups, more = rest % groups;
	if (base + (g < more))
		b.push_back({full * round + g * base + std::min(g, more), base + (g < more)});
	return b;
}

u32 strip(const Tiling &t) { return (128u << t.fat) >> t.pref; }
u32 wu(const Tiling &t) { return t.ne - t.f - t.fat; }
bool direct(const Tiling &t, u32 w) { return (128u << t.fat) >> t.max >= std::min(32u, w); }

u64 pixels(const Shape &s, const Tiling &t)	// How wide a piece of the source is
{
	const int64_t T = strip(t);
	if (s.one())
		return std::min<u64>(up(s.w, 8), std::max<int64_t>(T, 32));
	const int64_t ti = s.sx * T, r = up(s.win(), 8), edge = s.left ? up(s.left + s.kw, 8) : 0, least = ti > 8 ? std::min<int64_t>(ti, 32) : 24;
	const int64_t look = edge + std::min<int64_t>(r - 2 * std::max<int64_t>(ti, 16), 32);
	return std::min<int64_t>(r, ti + std::max<int64_t>(std::max(least, look), up(s.kw, 8)));
}
u32 rows(const Shape &s, u32 height)		// Rows of the source for that many rows of the result
{
	if (s.one())
		return std::min(height, s.h);
	int64_t best = 0;
	for (u32 y = 0; y < s.ho; y += height) {
		const int64_t end = std::min<int64_t>(s.ho, y + height);
		best = std::max(best, std::min<int64_t>(s.h, (end - 1) * s.sy + int64_t(up(s.kh, s.sy)) - s.top) - std::max<int64_t>(0, int64_t(y) * s.sy - s.top));
	}
	return best;
}
struct Inside { u64 source, base, use, line, out; bool direct; };	// Where things lie in the memory inside the engine
Inside inside(const Shape &s, const Tiling &t)
{
	Inside i;
	i.line = 2 * pixels(s, t);
	i.source = rows(s, t.height) * s.cin * i.line;
	i.base = up(i.source, 64);
	i.direct = direct(t, s.wo);
	i.out = 2 * std::min<u64>(up(s.wo, 8), std::max(strip(t), 32u));
	i.use = i.base + (i.direct ? (512ull << (t.f + t.fat + wu(t) + (s.depth ? 0 : t.ocg))) : std::min(t.height, s.ho) * s.cout * i.out);
	return i;
}

u32 first(u32 width, u32 base)
{
	for (u32 i = 0; i < 6; i++)
		if (base >> i && width % (base >> i) == 0)
			return i;
	return 6;
}
u32 cover(u32 w, u32 strip, u32 base)
{
	if (w <= strip)
		return std::min(4u, first(w, base));
	const u32 a = first(strip, base), rest = w % strip;
	return std::min(4u, rest ? std::max(a, first(rest, base)) : a);
}
u32 cover_least(u32 w, u32 strip, u32 fat)
{
	u32 best = 6;
	for (u32 a : {8, 16, 32, 64})
		best = std::min(best, cover(up(w, a), strip, 128u << fat));
	return best;
}

// The weights of one group. Returns false if they do not fit
bool pack(const Shape &s, const Tiling &t, const Conv &c, u32 offset, const std::vector<uint8_t> &lut, bool bias, u32 g, std::vector<uint8_t> *to, u64 &size)
{
	const auto b = blocks(s, t, g);
	const u32 taps = s.kh * s.kw, ry = up(s.kh, s.sy), rx = up(s.kw, s.sx);
	size = 0;
	if (b.empty())
		return true;
	if (!s.sparse()) {	// The size is known without the work
		u32 n = 0;
		for (auto &x : b)
			n += x.count;
		size = up(lut.size() + 2ull * n * (u64(s.lines()) * ry * rx + bias), 64);
		if (!to || size > CHUNK)
			return size <= CHUNK;
	}
	std::vector<int> order;	// One for each place in the kernel; -1 is a gap
	for (u32 p = 0; p < s.sy; p++)
		for (u32 q = 0; q < s.sx; q++)
			for (u32 r = 0; r < ry / s.sy; r++)
				for (u32 k = 0; k < rx / s.sx; k++) {
					const u32 y = r * s.sy + p, x = k * s.sx + q;
					order.push_back(y < s.kh && x < s.kw ? int(y * s.kw + x) : -1);
				}
	auto weight = [&](u32 o, u32 i, int tap) { return half(c.weights[((u64(o) + offset) * s.lines() + i) * taps + tap]); };
	std::vector<uint8_t> out(lut);
	auto put = [&](uint16_t v) { out.push_back(v); out.push_back(v >> 8); };
	for (auto &x : b) {
		if (bias)
			for (u32 k = 0; k < x.count; k++)
				put(half(c.bias.empty() ? 0 : c.bias[offset + x.first + k]));
		if (!s.sparse()) {
			for (u32 i = 0; i < s.lines(); i++)
				for (int tap : order)
					for (u32 k = 0; k < x.count; k++)
						put(tap < 0 ? 0 : weight(x.first + k, i, tap));
			continue;
		}
		std::vector<uint16_t> all, body;
		const u32 even = up(x.count, 2);
		for (u32 i = 0; i < s.lines(); i++)
			for (int tap : order)
				for (u32 k = 0; k < even; k++)
					all.push_back(tap < 0 || k >= x.count ? 0 : weight(x.first + k, i, tap));
		all.resize(up(all.size(), 16));
		for (size_t v = 0; v < all.size(); v += 16) {
			const size_t mask = body.size();
			body.push_back(0);
			for (int i = 0; i < 16; i++)
				if (all[v + i] & 0x7fff) {
					body[mask] |= 1u << i;
					body.push_back(all[v + i]);
				}
		}
		const u32 n = 2 * body.size();
		out.push_back(n), out.push_back(n >> 8), out.push_back(n >> 16);
		for (uint16_t v : body)
			put(v);
		if (out.size() > CHUNK)
			return false;
	}
	out.resize(up(out.size(), 64));
	size = out.size();
	if (to && size <= CHUNK)
		*to = std::move(out);
	return size <= CHUNK;
}

bool legal(const Shape &s, const Tiling &t, const Conv &c, u32 offset, const std::vector<uint8_t> &lut, bool bias)
{
	if (t.height < 1 || inside(s, t).use > ROOM)
		return false;
	u64 n;
	for (u32 g = 0; g < 1u << t.f; g++)
		if (!pack(s, t, c, offset, lut, bias, g, nullptr, n))
			return false;
	return true;
}

bool choose(const Shape &s, const Conv &c, u32 offset, const std::vector<uint8_t> &lut, bool bias, Tiling &best)
{
	const bool one = s.one(), slow = s.sx > 1 || s.sy > 1;
	const u32 most = std::min(4u, log(s.cout));
	for (int ne = 4; ne >= 0; ne--)
		for (u32 fat = 0; fat < 2; fat++)
			for (int f = most; f >= (s.depth && s.cout >= 16 ? 4 : 0); f--) {
				if (f + int(fat) > ne || ne - f - int(fat) > 3)
					continue;
				Tiling t{u32(ne), u32(f), fat};
				if (!s.depth) {
					t.ocg = log(parts(s.cout, 1u << f));
					const u32 cap = one || slow ? 4 : 3;
					if (t.ocg > cap) {	// More than one round
						if (!(one && s.cout <= 1u << (f + cap + 1)) && !(!one && !slow && s.kh == 3 && s.kw == 3 && f == 4))
							continue;
						t.ocg = cap;
					}
				}
				for (t.pref = 0; t.pref < 5; t.pref++) {
					if (strip(t) < 8)
						continue;
					bool stuck = false;
					for (t.max = std::max(t.pref, cover_least(s.wo, strip(t), fat)); t.max < 5 && !stuck; t.max++) {
						u32 low = 0, high = s.ho;	// The highest tile that fits; more rows never need less room
						t.height = high;
						if (inside(s, t).use <= ROOM)
							low = high;
						while (high - low > 1) {
							t.height = (low + high) / 2;
							(inside(s, t).use <= ROOM ? low : high) = t.height;
						}
						t.height = low;
						if (!low)
							continue;
						if (legal(s, t, c, offset, lut, bias)) {
							best = t;
							return true;
						}
						stuck = true;	// The weights: another width does not help
					}
					if (stuck)
						break;
				}
			}
	return false;
}

std::vector<uint8_t> table(const After &a)	// 128 bytes: limits, 33 samples, a line on each side
{
	if (a.table == Table::none || a.table == Table::relu)
		return {};
	uint16_t t[64] = {};
	const uint16_t one = 0x3c00, inf = 0x7c00;
	auto sides = [&](uint16_t ls, uint16_t li, uint16_t rs, uint16_t ri, uint16_t k, uint16_t mode) {
		t[37] = ls, t[38] = li, t[39] = rs, t[40] = ri, t[41] = k, t[42] = mode;
	};
	auto ends = [&](uint16_t lo, uint16_t hi, uint16_t out_lo, uint16_t out_hi) { t[0] = lo, t[1] = hi, t[2] = out_lo, t[3] = out_hi; };
	switch (a.table) {
	case Table::relu6:
	case Table::clip: {
		const float lo = a.table == Table::relu6 ? 0 : a.low, hi = a.table == Table::relu6 ? 6 : a.high;
		ends(half(lo), half(hi), half(lo), half(hi));
		std::fill(t + 4, t + 37, half(std::max(lo, std::min(hi, 0.f))));
		sides(one, 0, one, 0, 0x40, 1);
		break;
	}
	case Table::sigmoid:
		ends(half(-8), half(8), 0, one);
		for (int i = 0; i < 33; i++)
			t[4 + i] = half(1 / (1 + std::exp(-(i - 16) / 2.)));
		sides(0, 0, 0, one, 1, 0x11);
		break;
	case Table::tanh:
		ends(half(-4), half(4), half(-1), one);
		for (int i = 0; i < 33; i++)
			t[4 + i] = half(std::tanh(i / 8.));
		sides(0, half(-1), 0, one, 3, 0x60);
		break;
	default:	// hard_swish
		ends(half(-4), inf, 0, inf);
		for (int i = 0; i < 33; i++) {
			const double x = (i - 16) / 4.;
			t[4 + i] = half(x * std::min(6., std::max(0., x + 3)) / 6);
		}
		sides(0, 0, one, 0, 2, 0x11);
	}
	std::vector<uint8_t> b(128);
	memcpy(b.data(), t, 128);
	return b;
}
}

int Builder::value(Dims d, int use)
{
	values_.push_back({d, use});
	return values_.size() - 1;
}

void Builder::shape(Task &t, Dims in, Dims out, u32 height)
{
	t.set(WIN, in.w), t.set(HIN, in.h), t.set(CIN, in.c), t.set(WOUT, out.w), t.set(HOUT, out.h), t.set(COUT, out.c);
	t.set(BATCH, 1), t.set(HEIGHT, height);
}

// row: bytes of all channels of one row, inside the engine; line: of one channel
void Builder::source(Task &t, const Port &p, u64 base, u64 row, u64 line, bool second, bool)
{
	const u32 b = second ? SRC2_BASE : SRC1_BASE, from = second ? FROM2 : FROM1;
	t.set(b, base), t.set(b + 4, line), t.set(b + 8, row), t.set(b + 12, row), t.set(b + 16, row);
	t.set(second ? DMA2 : DMA1, 0xce);
	t.set(from + 8, dims(p.value).row()), t.set(from + 12, dims(p.value).row() * dims(p.value).h);
	t.set(second ? FMT2 : FMT1, 0x01002031);
	(second ? t.in2 : t.in) = p;
}
void Builder::result(Task &t, const Port &p, u64 base, bool direct, u64 line)
{
	t.set(RES_BASE, base), t.set(TO + 8, dims(p.value).row()), t.set(TO + 12, dims(p.value).row() * dims(p.value).h), t.set(RES_FMT, 0x01302031);
	if (!direct) {
		const u64 row = line * p.dims.c;
		t.set(RES_BASE + 4, line), t.set(RES_BASE + 8, row), t.set(RES_BASE + 12, row), t.set(RES_BASE + 16, row);
	}
	t.direct = direct;
	t.out = p;
}

bool Builder::convolve(Port in, Port out, const Conv &c, u32 first, u32 count)
{
	Shape s{in.dims.h, in.dims.w, in.dims.c, count, c.kh, c.kw, c.sy, c.sx, c.top, c.left, out.dims.h, out.dims.w, c.depthwise && in.dims.c > 1};
	const auto lut = table(c.after);
	const bool alone = !s.depth && count == 1, bias = !c.bias.empty() && !alone;
	Tiling t;
	if (force)
		t = *force;
	else if (!choose(s, c, first, lut, bias, t))
		return false;
	const Inside i = inside(s, t);
	Task k;
	shape(k, {s.cin, s.hin(), s.win()}, {count, s.ho, s.wo}, t.height);
	k.set(KERNEL, c.kw | c.kh << 6 | c.sx << 13 | c.sy << 15 | c.left << 17 | c.top << 22 | 1u << 28 | 1u << 30);
	k.set(COMMON, t.pref << 8 | t.pref << 12 | t.max << 16 | t.f << 19);
	k.set(TILE, (s.depth ? 0 : t.ocg) | t.fat << 3 | wu(t) << 4);
	k.set(TARGET, 0x200000);
	k.set(NE_CFG, 0x10000082 | u32(s.sparse()) << 8);
	k.set(NE_OP, 0x103c00 | u32(bias) << 4 | u32(c.after.table == Table::relu) << 16 | u32(!lut.empty()) << 17);
	k.set(NE_SCALE, 0x3c00);
	if (s.depth)
		k.set(GROUPS, 0x14000);
	if (alone)
		k.set(NE_BIAS, half(c.bias.empty() ? 0 : c.bias[first]));
	source(k, in, 0, s.cin * i.line, i.line, false);
	result(k, out, i.base, i.direct, i.out);
	k.kernel = true, k.sparse = s.sparse(), k.ne = t.ne, k.weights = kernel_.size();
	const u32 id = tasks_.size(), groups = 1u << t.f, step = (1u << t.ne) >> t.f;
	u32 used = 0;
	for (u32 g = 0; g < groups; g++) {
		std::vector<uint8_t> b;
		u64 n;
		if (!pack(s, t, c, first, lut, bias, g, &b, n))
			return false;
		if (b.empty())
			continue;
		const u32 slot = g * step;
		used |= 1u << slot;
		k.set(SLOT + 4 * slot, 0x21 | id << 16), k.set(OFFSET + 4 * slot, kernel_.size() - k.weights), k.set(SIZE + 4 * slot, b.size());
		kernel_.insert(kernel_.end(), b.begin(), b.end());
	}
	for (u32 slot = 0; id && slot < 16; slot++)
		if (!(used >> slot & 1))
			k.set(SLOT + 4 * slot, 0x20 | id << 16);
	tasks_.push_back(std::move(k));
	return true;
}

bool Builder::conv(int in, int out, const Conv &c, u32 to)
{
	const Dims a = dims(in);
	Dims b = dims(out);
	const u32 lines = c.depthwise ? 1 : a.c;
	if (!c.kh || !c.kw || c.kh > 16 || c.kw > 8 || !c.sy || !c.sx || c.sy > 2 || c.sx > 2)
		return no("a kernel or step that is too large");
	const u32 count = c.weights.size() / (u64(lines) * c.kh * c.kw);
	if (!count || c.weights.size() != u64(count) * lines * c.kh * c.kw || to + count > b.c || (!c.bias.empty() && c.bias.size() != count) || (c.depthwise && count != a.c))
		return no("weights of another size");
	if (a.h + c.top + c.bottom < c.kh || a.w + c.left + c.right < c.kw || c.top >= c.kh || c.bottom >= c.kh || c.left >= c.kw || c.right >= c.kw)
		return no("a wrong edge");
	if (b.h != (a.h + c.top + c.bottom - c.kh) / c.sy + 1 || b.w != (a.w + c.left + c.right - c.kw) / c.sx + 1)
		return no("a result of another size");
	if ((c.kh == 2 && !c.top && (b.h - 1) * c.sy + 2 > a.h) || (c.kw == 2 && !c.left && (b.w - 1) * c.sx + 2 > a.w))
		return no("a kernel of 2 that hangs over the edge");
	if (c.depthwise && a.c > 1 && c.kh == 1 && c.kw == 1) {	// Not known for 1x1: the middle of a larger one
		if (c.sy != 1 || c.sx != 1)
			return no("steps without a kernel");
		Conv big = c;
		big.kh = big.kw = 3, big.top = big.left = big.bottom = big.right = 1;
		big.weights.assign(9ull * count, 0);
		for (u32 i = 0; i < count; i++)
			big.weights[9ull * i + 4] = c.weights[i];
		return conv(in, out, big, to);
	}
	if (c.kh == 1 && c.kw == 1 && (c.sy > 1 || c.sx > 1) && !c.depthwise) {
		/* Fine: the general rules hold for a small kernel with steps */
	}
	// The largest part of the channels that one task can do
	for (u32 first = 0; first < count;) {
		u32 n = count - first;
		const size_t before = tasks_.size();
		for (;;) {
			const Port from{in, c.depthwise ? first : 0, {c.depthwise ? n : a.c, a.h, a.w}}, where{out, to + first, {n, b.h, b.w}};
			if (convolve(from, where, c, first, n))
				break;
			if (n == 1)
				return no("a layer that does not fit");
			n = n > 32 ? (n - 1) / 32 * 32 : n > 8 ? (n - 1) / 8 * 8 : n - 1;
		}
		if (tasks_.size() != before + 1)
			return no("inner error");
		first += n;
	}
	return true;
}

bool Builder::act(int in, int out, After a, u32 to, u32 from)
{
	Dims d = dims(in);
	const Dims o = dims(out);
	d.c = std::min(d.c - from, o.c - to);
	if (d.h != o.h || d.w != o.w)
		return no("a result of another size");
	const auto lut = table(a);
	for (u32 done = 0, n; done < d.c; done += n) {
		n = d.c - done;
		Tiling t{};
		t.ne = 0;
		u64 line = 0, base = 0;
		bool ok = false;
		for (; !ok; n = parts(n, 2)) {
			for (t.pref = 0; t.pref < 5 && !ok; t.pref++) {
				t.max = t.pref;
				line = 2 * std::min<u64>(up(d.w, 8), std::max(strip(t), 32u));
				const u64 row = n * line, rows = direct(t, d.w) ? (ROOM - 512) / row : ROOM / (2 * row);
				for (u32 h = std::min<u64>(d.h, rows); h && !ok; h--)
					if (up(h * row, 64) + (direct(t, d.w) ? 512 : h * row) <= ROOM)
						t.height = h, ok = true;
				if (ok)
					break;
			}
			if (ok)
				break;
			if (n == 1)
				return no("a layer that does not fit");
		}
		base = up(t.height * n * line, 64);
		Task k;
		const Dims part{n, d.h, d.w};
		shape(k, part, part, t.height);
		k.set(GROUPS, 0x14000);
		k.set(COMMON, t.pref << 8 | t.pref << 12 | t.max << 16);
		k.set(TILE, 0);
		k.set(TARGET, 0x200000);
		k.set(NE_OP, a.table == Table::none ? 0x103c0c : 0x103c0c | u32(a.table == Table::relu) << 16 | u32(!lut.empty()) << 17);
		k.set(NE_SCALE, 0x3c00);
		source(k, {in, from + done, part}, 0, n * line, line, false);
		result(k, {out, to + done, part}, base, direct(t, d.w), line);
		k.ne = 0, k.copy = a.table == Table::none;
		if (!lut.empty()) {
			k.kernel = k.table = true;
			k.weights = kernel_.size();
			kernel_.insert(kernel_.end(), lut.begin(), lut.end());
			k.set(NE_CFG, 0x10082), k.set(LUT, 0x21 | u32(tasks_.size()) << 16), k.set(LUT_SIZE, 128);
		}
		tasks_.push_back(std::move(k));
	}
	return true;
}

namespace {
u32 tile(u32 widest, u32 k, u32 h) { return k | std::min(widest - k, log(h)) << 4; }
u64 ring(u64 c, u64 line, u64 h) { return up(std::max<u64>(2048, std::min(c * line * h, 4 * line * h)), 64); }
template <typename F> u32 highest(u32 h, F fits)
{
	if (fits(h))
		return h;
	u32 low = 0;
	while (h - low > 1) {
		const u32 m = (low + h) / 2;
		(fits(m) ? low : h) = m;
	}
	return low;
}
}

bool Builder::scalar(int in, int out, float scale, float add)
{
	const Dims d = dims(in);
	if (!(d == dims(out)) || !std::isfinite(scale) || !std::isfinite(add))
		return no("a result of another size");
	const u64 line = 2 * std::min<u64>(up(d.w, 8), 512), row = line * d.c;
	const u32 h = highest(d.h, [&](u64 n) { return up(n * row, 64) + ring(d.c, line, n) <= ROOM; });
	if (!h)
		return no("a layer that does not fit");
	Task k;
	k.planar = true;
	shape(k, d, d, h);
	k.set(COMMON, 0x20), k.set(PLANE_TILE, tile(9, 9, h)), k.set(TARGET, 0);
	if (add)
		k.set(PLANE_BIAS, bits(add));
	if (scale != 1)
		k.set(PLANE_IN, bits(scale));	// Before the sum
	source(k, {in, 0, d}, 0, row, line, false);
	result(k, {out, 0, d}, up(h * row, 64), true, line);
	tasks_.push_back(std::move(k));
	return true;
}

bool Builder::two(Two op, int a, int b, int out)
{
	const Dims x = dims(a), y = dims(b), o = dims(out);
	auto fits = [&](u32 p, u32 q, u32 r) { return (p == r || p == 1) && (q == r || q == 1) && std::max(p, q) == r; };
	if (!fits(x.c, y.c, o.c) || !fits(x.h, y.h, o.h) || !fits(x.w, y.w, o.w))
		return no("sizes that do not go together");
	auto side = [&](const Dims &d, u32 h, u64 &line) {
		const bool all = d.c == 1 && d.h == 1 && d.w > 1 && o.h > 1 && h < o.h;
		line = 2 * (all ? up(d.w, 8) : std::min<u64>(up(d.w, 8), 256));
		return (d.h > 1 ? h : 1) * d.c * line;
	};
	const u64 out_line = 2 * std::min<u64>(up(o.w, 8), 256);
	u64 l1, l2;
	const u32 h = highest(o.h, [&](u32 n) { return up(up(side(x, n, l1), 64) + side(y, n, l2), 64) + ring(o.c, out_line, n) <= ROOM; });
	if (!h)
		return no("a layer that does not fit");
	const u64 second = up(side(x, h, l1), 64), end = up(second + side(y, h, l2), 64);
	static const u32 ops[] = {0x80000, 0xc0000, 0x80004, 0x80008, 0x8000c};
	Task k;
	k.planar = true;
	shape(k, o, o, h);
	k.set(COMMON, 0x30), k.set(PLANE_TILE, tile(8, 8, h)), k.set(TARGET, 0);
	k.set(SPREAD, u32(x.w != o.w) | u32(x.h != o.h) << 1 | u32(x.c != o.c) << 3 | u32(y.w != o.w) << 4 | u32(y.h != o.h) << 5 | u32(y.c != o.c) << 7);
	k.set(PLANE_OP, ops[int(op)]);
	source(k, {a, 0, x}, 0, l1 * x.c, l1, false);
	source(k, {b, 0, y}, second, l2 * y.c, l2, true);
	result(k, {out, 0, o}, end, true, out_line);
	tasks_.push_back(std::move(k));
	return true;
}

bool Builder::pool(int in, int out, const Pool &p)
{
	const Dims a = dims(in), o = dims(out);
	if (a.c != o.c || !p.kh || !p.kw || a.h + p.top + p.bottom < p.kh || a.w + p.left + p.right < p.kw || p.top >= p.kh || p.left >= p.kw || p.bottom >= p.kh || p.right >= p.kw || !p.sy || !p.sx)
		return no("a wrong edge");
	if (o.h != (a.h + p.top + p.bottom - p.kh) / p.sy + 1 || o.w != (a.w + p.left + p.right - p.kw) / p.sx + 1)
		return no("a result of another size");
	const bool edge = p.top || p.left || p.bottom || p.right;
	if (p.kh == 1 && p.kw == 1 && p.sy == 1 && p.sx == 1)
		return act(in, out, {});
	if (!p.max && !edge && p.kh == a.h && p.kw == a.w)
		return mean(in, out);
	if (p.kh > 5 || p.kw > 5) {
		if (p.max || edge || p.kh > 16 || p.kw > 8)	// Before there are weights for it
			return no("a pool that is too large");
		Conv c;
		c.kh = p.kh, c.kw = p.kw, c.sy = p.sy, c.sx = p.sx, c.depthwise = true;
		c.weights.assign(u64(a.c) * p.kh * p.kw, 1.f / (p.kh * p.kw));
		return conv(in, out, c);
	}
	if (p.sy > 2 || p.sx > 2 || (o.h - 1) * p.sy >= a.h + p.top || (o.w - 1) * p.sx >= a.w + p.left)
		return no("a step that is too large");
	auto step = [](u32 n, u32 k, u32 s, u32 o, u32 all) { return o == 1 && k == n && n > 1 && all <= s ? 1 : s; };
	const u32 sy = step(a.h, p.kh, p.sy, o.h, a.h + p.top + p.bottom), sx = step(a.w, p.kw, p.sx, o.w, a.w + p.left + p.right);
	const u32 used_h = std::min(a.h, (o.h - 1) * p.sy + p.kh - p.top), used_w = std::min(a.w, (o.w - 1) * p.sx + p.kw - p.left);
	int64_t r = up(used_w, 8), px = r;
	if (o.w > 512) {
		const int64_t t = 512 * sx, l = p.left ? 8 : 0, look = std::max<int64_t>(24, std::min<int64_t>(32, r - 2 * t));
		px = std::min(r, t + l + (int64_t(p.kw) - p.left > sx ? std::max(look, 32 - l) : 0));
	}
	const u64 line = 2 * px, out_line = 2 * std::min<u64>(up(o.w, 8), 512);
	auto need = [&](u32 h) {
		int64_t best = 0;
		for (int64_t y = 0; y < o.h; y += h) {
			const int64_t end = std::min<int64_t>(o.h, y + h);
			best = std::max(best, std::min<int64_t>(used_h, (end - 1) * sy + std::max(p.kh, sy) - p.top) - std::max<int64_t>(0, y * sy - p.top));
		}
		return up(best * a.c * line, 64);
	};
	const u32 h = highest(o.h, [&](u32 n) { return need(n) + ring(a.c, out_line, n) <= ROOM; });
	if (!h)
		return no("a layer that does not fit");
	Task k;
	k.planar = true;
	shape(k, {a.c, used_h, used_w}, o, h);
	k.set(KERNEL, p.kw | p.kh << 6 | sx << 13 | sy << 15 | p.left << 17 | p.top << 22 | 1u << 28 | 1u << 30);
	k.set(COMMON, 0x10), k.set(PLANE_TILE, tile(9, 9, h)), k.set(TARGET, 0);
	if (p.max)
		k.set(COMPARE, 4);
	k.set(PLANE_OP, p.max ? 2 : 0);
	source(k, {in, 0, a}, 0, line * a.c, line, false);
	result(k, {out, 0, o}, need(h), true, out_line);
	tasks_.push_back(std::move(k));
	return true;
}

bool Builder::mean(int in, int out)
{
	const Dims a = dims(in), o = dims(out);
	if (o.c != a.c || o.h != 1 || o.w != 1 || a.w > 512)
		return no("a result of another size");
	const u64 line = 2 * up(a.w, 8);
	for (u32 done = 0, n; done < a.c; done += n) {	// The engine keeps 384 sums
		n = std::min(a.c - done, 384u);
		const u32 h = highest(a.h, [&](u64 r) { return up(r * n * line, 64) + 2048 <= ROOM; });
		if (!h)
			return no("a layer that does not fit");
		const Dims part{n, a.h, a.w};
		Task k;
		k.planar = true;
		shape(k, part, part, h);
		k.set(DIN, 1), k.set(DOUT, 1);
		k.set(COMMON, 0x50), k.set(PLANE_TILE, tile(9, 9, h)), k.set(TARGET, 0);
		k.set(PLANE_OP, 0), k.set(PLANE_MEAN, bits(1.f / (float(a.h) * a.w)));
		source(k, {in, done, part}, 0, n * line, line, false);
		result(k, {out, done, {n, 1, 1}}, up(h * n * line, 64), true, 16);
		tasks_.push_back(std::move(k));
	}
	return true;
}

namespace {
struct Bytes : std::vector<uint8_t> {
	using vector::vector;
	void u(u64 v, int n = 4) { while (n--) push_back(v), v >>= 8; }
	void set(size_t at, u64 v, int n = 4) { for (; n--; v >>= 8) (*this)[at++] = v; }
	void name(const char *s, size_t n) { for (size_t i = 0; i < n; i++) push_back(*s ? *s++ : 0); }
	void words(const char *s, size_t at) { memcpy(data() + at, s, strlen(s)); }
	void add(const std::vector<uint8_t> &b) { insert(end(), b.begin(), b.end()); }
};
constexpr u64 PAGE = 0x4000;
void segment(Bytes &b, const char *name, u64 at, u64 room, u64 file, u64 size, u32 use, u32 count, u32 flags)
{
	b.u(0x19), b.u(72 + 80 * count), b.name(name, 16), b.u(at, 8), b.u(room, 8), b.u(file, 8), b.u(size, 8), b.u(use), b.u(use), b.u(count), b.u(flags);
}
void section(Bytes &b, const char *name, const char *in, u64 at, u64 size, u32 file, u32 align, u32 rel, u32 rels, u32 flags)
{
	b.name(name, 16), b.name(in, 16), b.u(at, 8), b.u(size, 8), b.u(file), b.u(align), b.u(rel), b.u(rels), b.u(flags), b.u(0), b.u(0, 8);
}
}

bool Builder::build(Program &p)
{
	const u32 n = tasks_.size();
	if (!why_.empty() || !n)
		return no("no layers");
	if (n > 255)
		return no("too many layers for one program");
	std::vector<int> order, slot(values_.size(), -1);
	p = {};
	for (int use : {1, 2})
		for (size_t i = 0; i < values_.size(); i++)
			if (values_[i].use == use) {
				slot[i] = 5 + order.size();
				order.push_back(i);
				p.surfaces.push_back({values_[i].dims, use == 2, up(values_[i].dims.bytes(), PAGE)});
			}
	if (order.size() < 2 || order.size() > 16 || !p.surfaces.back().out || p.surfaces[0].out)
		return no("too many inputs and outputs");
	// Room for what lies between the layers: a place is free again after the last reader
	for (u32 i = 0; i < n; i++) {
		auto use = [&](const Port &q, bool write) {
			if (q.value < 0)
				return true;
			Value &v = values_[q.value];
			if ((v.use == 1 && write) || (v.use == 2 && !write) || (!write && v.use == 0 && v.first < 0))
				return false;
			v.first = v.first < 0 ? int(i) : v.first, v.last = i;
			return true;
		};
		if (!use(tasks_[i].in, false) || !use(tasks_[i].in2, false) || !use(tasks_[i].out, true))
			return no("layers in a wrong order");
	}
	u64 scratch = 0;
	std::vector<int> placed;
	std::vector<int> all;
	for (size_t i = 0; i < values_.size(); i++)
		if (!values_[i].use && values_[i].first >= 0)
			all.push_back(i);
		else if (values_[i].use == 2 && values_[i].first < 0)
			return no("an output that nothing writes");
	std::sort(all.begin(), all.end(), [&](int a, int b) { return values_[a].first < values_[b].first; });
	for (int i : all) {
		Value &v = values_[i];
		const u64 size = up(v.dims.bytes(), PAGE);
		u64 at = 0;
		for (bool moved = true; moved;) {
			moved = false;
			for (int j : placed) {
				const Value &w = values_[j];
				if (w.first <= v.last && v.first <= w.last && at < w.at + up(w.dims.bytes(), PAGE) && w.at < at + size)
					at = w.at + up(w.dims.bytes(), PAGE), moved = true;
			}
		}
		v.at = at;
		placed.push_back(i);
		scratch = std::max(scratch, at + size);
	}

	// The stream of tasks
	const u32 kernel_slot = 5 + order.size();
	Bytes text;
	std::vector<u32> links;
	u32 records = 0;
	int last_ne = -1, last_planar = -1;
	text.u(0, 8), text.u(0, 8);
	for (u32 i = 0; i < n; i++) {
		Task &t = tasks_[i];
		const bool first = !i, last = i + 1 == n;
		const u32 start = 1u << 4 | 1u << 5 | 1u << 20 | 1u << 22;
		const u32 wait = first ? start : u32(last_ne >= 0) << 5 | u32(last_planar >= 0) << 22;	// One after the other
		std::map<u32, u32> r(t.plain.begin(), t.plain.end());
		if (r.size() != t.plain.size())
			return no("a register that is set twice");
		r[SRC1] = 0x142 | wait;
		r[RES] = 0x142 | u32(t.direct) << 3 | (first ? start : 0);
		if (t.in2.value >= 0)
			r[SRC2] = 0x142 | wait;
		else if (first)
			r[SRC2] = 0x100 | start;
		if (t.kernel)
			r[STAGE] = 0x240 | u32(last) << 7 | u32(t.sparse) << 5 | (i + 1) << 16;
		else if (last)
			r[STAGE] = 0x80;
		if (last)
			r[0x5900] = 0x12, r[0x5904] = 0xa000a0, r[0x5908] = 0xe0 | i << 16, r[0x5918] = 0, r[0x5928] = 0x7f0000, r[0x592c] = 0x20010701;

		struct Tagged { u32 reg, slot; std::vector<u32> v; };
		std::vector<Tagged> tagged;
		if (t.kernel)
			tagged.push_back({t.table ? u32(LUT_BASE) : u32(WEIGHTS), kernel_slot, {u32(t.weights), 0}});
		auto where = [&](const Port &q, u32 reg) {
			const Value &v = values_[q.value];
			const u64 off = v.at + q.channel * v.dims.row() * v.dims.h;
			tagged.push_back({reg, v.use ? u32(slot[q.value]) : 3, {u32(off), 0}});
		};
		auto depends = [&](const Port &q, u32 reg) {
			u32 d = 0x21 | i << 16;
			if (!first && !t.planar)
				d |= 1u << 28;
			else if (!first && !values_[q.value].use) {
				int j = i - 1;	// Who wrote it last
				while (j > 0 && tasks_[j].out.value != q.value)
					j--;
				d |= 2u << 28 | std::min<u32>(15, i - j - 1) << 24;
			}
			tagged.push_back({reg, 4, {d}});
		};
		where(t.in, FROM1), depends(t.in, DEP1);
		if (t.in2.value >= 0)
			where(t.in2, FROM2), depends(t.in2, DEP2);
		where(t.out, TO);
		tagged.push_back({RES_DEP, 4, {0x21u | (values_[t.out.value].use ? 0 : 0xc0) | i << 16 | u32(t.direct) << 24}});

		std::vector<u32> body;
		std::vector<std::pair<u32, u32>> w(r.begin(), r.end());
		for (size_t a = 0; a < w.size();) {
			const u32 base = w[a].first / 4;
			size_t run = 1, near = 1;
			while (a + run < w.size() && run < 64 && w[a + run].first / 4 == base + run)
				run++;
			while (a + near < w.size() && w[a + near].first / 4 <= base + 16)
				near++;
			if (near > run) {
				u32 mask = 0;
				for (size_t k = 1; k < near; k++)
					mask |= 1u << (w[a + k].first / 4 - base - 1);
				body.push_back(1u << 31 | mask << 15 | base);
			} else {
				near = run;
				body.push_back(u32(run - 1) << 15 | base);
			}
			for (size_t k = 0; k < near; k++)
				body.push_back(w[a + k].second);
			a += near;
			records++;
		}
		const size_t begin = text.size();
		for (auto &g : tagged) {
			body.push_back(1u << 29 | g.slot << 23 | u32(g.v.size() - 1) << 15 | g.reg / 4);
			if (g.slot == kernel_slot && t.kernel)
				links.push_back(begin + 4 * (9 + body.size()));
			body.insert(body.end(), g.v.begin(), g.v.end());
			records++;
		}
		const u32 size = 9 + body.size();
		if (size > 0x7ff)
			return no("a task that is too long");
		const u32 head[9] = {i | size << 16, 0, (first ? 0x68u : 0) | u32(last) << 26, 0,
			first && last && t.copy ? 0xfff868u : 0xfff800u | (first ? 8 : 0) | (first || last ? 0x60 : 0), 0, 0, 0,
			1u | u32(last) << 3 | (t.planar ? 0 : t.ne + 1) << 16};
		for (u32 v : head)
			text.u(v);
		for (u32 v : body)
			text.u(v);
		if (!last)
			text.resize(up(text.size(), 16));
		(t.planar ? last_planar : last_ne) = i;
	}
	if (text.size() > 0x60000)
		return no("too many layers for one program");

	// The file
	const u64 text_size = up(text.size(), 64) + PAGE, text_room = up(text_size, PAGE);
	u64 at = PAGE, scratch_at = 0;
	if (scratch)
		scratch_at = at, at += scratch;
	const u64 text_at = at, const_at = at + up(text.size(), 64);
	at += text_room;
	const u64 kernel_at = kernel_.empty() ? 0 : at;
	at += up(kernel_.size(), PAGE);
	std::vector<u64> surface_at;
	u64 work = 0;
	for (auto &s : p.surfaces)
		surface_at.push_back(at), at += s.room, work += s.room;
	if (at > 0x20000000 || scratch > 0x10000000 || kernel_.size() > 0x10000000)
		return no("too large");
	const bool k = !kernel_.empty(), inner = scratch;
	const u32 count = p.surfaces.size(), sections = 2 + k + inner, descriptor = inner ? 0x8c0 : 0x8a0;
	const u32 commands = 2 + k + inner + count + 1 + count + count + 1;
	const u32 command_size = 72 + (inner ? 152 : 0) + 232 + (k ? 152 : 0) + count * (152 + 32 + 0xd48) + 24 + descriptor;
	const u64 text_file = up(32 + command_size, PAGE), kernel_file = up(text_file + text_size, PAGE), relocations = up(k ? kernel_file + kernel_.size() : text_file + text_size, 8);
	const u64 symbols = relocations + 8 * links.size(), strings = symbols + 16 * count;
	Bytes b;
	for (u32 v : {0xbeefface, 0x80u, 9u, 2u, commands, command_size, 0x200000u, 0u})
		b.u(v);
	segment(b, "__PAGEZERO", 0, PAGE, 0, 0, 0, 0, 4);
	if (inner)
		segment(b, "__DATA", scratch_at, scratch, 0, 0, 3, 1, 4), section(b, "__bss", "__DATA", scratch_at, scratch, 0, 14, 0, 0, 0x25);
	segment(b, "__TEXT", text_at, text_room, text_file, text_size, 5, 2, inner ? 4 : 0);
	section(b, "__text", "__TEXT", text_at, text.size(), text_file, 4, links.empty() ? 0 : relocations, links.size(), links.empty() ? 0x28 : 0x128);
	section(b, "__const", "__TEXT", const_at, PAGE, text_file + up(text.size(), 64), 6, 0, 0, 0x26);
	if (k)
		segment(b, "__KERN_0", kernel_at, up(kernel_.size(), PAGE), kernel_file, kernel_.size(), 1, 1, 4), section(b, "__kern_0", "__KERN_0", kernel_at, kernel_.size(), kernel_file, 6, 0, 0, 0x26);
	for (u32 i = 0; i < count; i++) {
		const auto &s = p.surfaces[i];
		segment(b, "__FVMLIB", surface_at[i], s.room, 0, 0, s.out ? 2 : 1, 1, 6);
		section(b, s.out ? "__data" : "__const", "__FVMLIB", surface_at[i], s.dims.bytes(), 0, 14, 0, 0, s.out ? 0x23 : 0x21);
	}
	b.u(2), b.u(24), b.u(symbols), b.u(count), b.u(strings), b.u(1 + 3 * count);
	auto label = [&](u32 i) { return std::string(1, p.surfaces[i].out ? 'y' : 'x') + char('0' + i); };
	for (u32 i = 0; i < count; i++)
		b.u(0x40), b.u(32), b.u(0x18, 8), b.u(surface_at[i], 8), b.name(label(i).c_str(), 8);
	for (u32 i = 0; i < count; i++) {
		const Dims &d = p.surfaces[i].dims;
		Bytes e(0xd48);
		const u64 plane = d.row() * d.h, batch = d.bytes();
		e.set(0, 4), e.set(4, 0xd48), e.set(8, 3), e.set(12, 0x34a), e.set(16, 3), e.set(20, p.surfaces[i].out ? 2 : 1), e.set(24, 0xd38), e.set(32, 0xd3d), e.set(36, 5);
		e.set(40, 1), e.set(44, d.c), e.set(48, d.h), e.set(52, d.w), e.set(56, 1), e.set(0x50, batch, 8), e.set(0x58, plane, 8), e.set(0x60, d.row(), 8), e.set(0x68, 2, 8);
		e.set(0x70, batch, 8), e.set(0x78, 1), e.set(0x7c, 0xd3d + 3), e.set(0x80, batch, 8);
		e.words("main", 0xd38), e.words(label(i).c_str(), 0xd3d), e.words(label(i).c_str(), 0xd40);
		b.add(e);
	}
	Bytes d(descriptor);
	d.set(0, 4), d.set(4, descriptor), d.set(8, 4), d.set(12, inner ? 0x22a : 0x222), d.set(0x10, text_at, 8), d.set(0x20, const_at, 8), d.set(0x40, scratch_at, 8);
	for (u32 i = 0; i < count; i++)
		d.set(0x60 + 16 * i, surface_at[i], 8);
	d.set(0x60 + 16 * count, kernel_at, 8);
	d.set(0x810, text_at, 8), d.set(0x820, 4), d.set(0x824, text.size() / 4), d.set(0x830, n), d.set(0x838, ~0ull, 8), d.set(0x844, 0xffff), d.set(0x860, records), d.set(0x868, 4);
	if (inner) {
		d.set(0x848, 0x8b8), d.set(0x858, scratch);
		const u32 v[] = {4, 0, 2, 8, u32(scratch), 0, 3, 8, 0x08020004, 8, 7, 8, 0x461c4000, 0, 9, 8, u32(work), 0};
		for (int i = 0; i < 18; i++)
			d.set(0x870 + 4 * i, v[i]);
		d.words("main", 0x8b8);
	} else {
		d.set(0x848, 0x898);
		const u32 v[] = {2, 0, 7, 8, 0x461c4000, 0, 9, 8, u32(work), 0};
		for (int i = 0; i < 10; i++)
			d.set(0x870 + 4 * i, v[i]);
		d.words("main", 0x898);
	}
	b.add(d);
	if (b.size() != 32 + command_size)
		return no("inner error");
	b.resize(text_file), b.add(text), b.resize(text_file + text_size);
	if (k)
		b.resize(kernel_file), b.add(kernel_);
	b.resize(relocations);
	for (u32 l : links)
		b.u(l), b.u(7u << 24 | sections);	// The weights are the last section before the surfaces
	for (u32 i = 0; i < count; i++)
		b.u(1 + 3 * i), b.u(0xf, 1), b.u(sections + 1 + i, 1), b.u(0, 2), b.u(surface_at[i], 8);
	b.u(0, 1);
	for (u32 i = 0; i < count; i++)
		b.name(label(i).c_str(), 3);
	p.file = std::move(b);

	// The four tables for the firmware. The first output is 4, everything else counts from 5
	std::vector<u32> id(count);
	u32 next = 5;
	bool had = false;
	for (u32 i = 0; i < count; i++)
		if (!p.surfaces[i].out)
			id[i] = next++;
	for (u32 i = 0; i < count; i++)
		if (p.surfaces[i].out)
			id[i] = had ? next++ : 4, had = true;
	Bytes g(0x208), o(0x410), q, x;
	g.set(0, 1), g.set(4, 16), g.set(0x204, count + inner);
	for (u32 i = 0; i < count + inner; i++) {
		const bool in = i < count, out = in && p.surfaces[i].out;
		g.u(1), g.u(in ? id[i] : next), g.u(out), g.u(0), g.u(out ? 2 : 1), g.u(0, 8), g.u(0), g.u(in ? p.surfaces[i].room : scratch, 8), g.u(0xffff), g.u(0);
	}
	u32 m = 0;
	auto link = [&](u32 s, u32 to) { o.set(16 + 8 * m, s), o.set(20 + 8 * m, to), m++; };
	if (inner)
		link(3, next);
	for (u32 i = 0; i < count; i++)
		link(5 + i, id[i]);
	if (k)
		link(kernel_slot, 1007);
	o.set(0, 1), o.set(12, m);
	for (u32 v : {1u, 0u, 0x18u, 0u, 0x20u, 0u, 1u, 3u, 0u, 0u, 1u, 0u, 0xffffffffu, 4u})
		q.u(v);
	for (u32 v : {1u, 0u, 0u, n, 0u, 0u, 0u, 0u, u32(text.size()), 0u})
		x.u(v);
	p.table[0] = g, p.table[1] = o, p.table[2] = q, p.table[3] = x;
	p.tasks = n;
	return true;
}
}
