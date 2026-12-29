// SPDX-License-Identifier: GPL-3.0-or-later
#include "network.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>

namespace engine {
namespace {
constexpr float INF = std::numeric_limits<float>::infinity();
enum : int { ADD = 0, AVERAGE = 1, JOIN = 2, CONV = 3, DEPTHWISE = 4, DEQUANTIZE = 6, FULL = 9, LOGISTIC = 14, MAX_POOL = 17, MUL = 18, RELU = 19, RELU1 = 20, RELU6 = 21,
	RESHAPE = 22, TANH = 28, MEAN = 31, PAD = 32, SQUEEZE = 34, SUB = 36, EXPAND = 50, MAXIMUM = 65, MINIMUM = 66, PRELU = 71, QUANTIZE = 72, SPLIT = 87, HARD_SWISH = 99 };

bool quant(int k) { return k == QUANT8 || k == QUANT8_SIGNED; }
bool kept(const Operand &o) { return o.life == KEPT_COPY || o.life == KEPT_POOL; }
template <typename T> T at(const uint8_t *p, size_t i) { T v; memcpy(&v, p + i * sizeof(T), sizeof(T)); return v; }

float number(const Operand &o, size_t i)
{
	switch (o.kind) {
	case FLOAT: case TENSOR_FLOAT: return at<float>(o.data, i);
	case HALF: case TENSOR_HALF: return whole(at<uint16_t>(o.data, i));
	case QUANT8: return (int(o.data[i]) - o.zero) * o.scale;
	case QUANT8_SIGNED: return (int(int8_t(o.data[i])) - o.zero) * o.scale;
	case QUANT8_CHANNEL: return int8_t(o.data[i]);	// The scale comes later
	default: return at<int32_t>(o.data, i);
	}
}

bool sound(const Model &m)	// The zero lies among the numbers, as Android wants it
{
	return std::all_of(m.operands.begin(), m.operands.end(), [](const Operand &o) { return !quant(o.kind) || (o.kind == QUANT8 ? o.zero >= 0 && o.zero <= 255 : o.zero >= -128 && o.zero <= 127); });
}

struct Range { float low = -INF, high = INF; };
Range range(const Operand &o)	// What its numbers can say
{
	if (!quant(o.kind))
		return {};
	const int low = o.kind == QUANT8 ? 0 : -128;
	return {(low - o.zero) * o.scale, (low + 255 - o.zero) * o.scale};
}
Range both(Range a, Range b) { return {std::max(a.low, b.low), std::min(a.high, b.high)}; }

class Maker {
	const Model &m;
	Plan &p;
	std::vector<int> value;	// For each operand
	bool no(const char *s) { if (p.why.empty()) p.why = s; return false; }
	const Operand &op(int i) const { return m.operands[i]; }

	int make(Dims d) { p.values.push_back({d, 0, -1}); return p.values.size() - 1; }
	Step &step(Step::What w, int in, int out) { p.steps.push_back({w, in, -1, out}); return p.steps.back(); }

	// Android counts batch, height, width, channel. Fewer are filled up with ones at the front
	bool dims(int i, Dims &d) {
		const auto &v = op(i).dims;
		if (v.empty() || v.size() > 4)
			return no("more than four sides");
		uint32_t s[4] = {1, 1, 1, 1};
		for (size_t k = 0; k < v.size(); k++) {
			if (v[k] < 1 || v[k] > 16384)
				return no("a side that is not known");
			s[4 - v.size() + k] = v[k];
		}
		d = {s[3], s[1], s[2]};
		return s[0] == 1 && d.bytes() <= 64u << 20 ? true : no("more than one picture at once, or a large one");
	}
	bool type(int i) {
		const Operand &o = op(i);
		if (o.kind == TENSOR_HALF || (o.kind == TENSOR_FLOAT && m.relaxed))
			return true;
		if (quant(o.kind) && o.scale > 0 && std::isfinite(o.scale))
			return true;
		return no("numbers of another kind");
	}
	bool source(int i, int &v) {	// Something that is there when the network runs
		if (kept(op(i)) || op(i).life == NONE || !type(i))
			return no("a kept value where another is needed");
		if (value[i] < 0)
			return no("a value before it is made");
		v = value[i];
		return true;
	}
	bool target(int i, int &v) {	// Always one of our own. What goes out is copied at the end
		Dims d;
		if (!type(i) || !dims(i, d) || (op(i).life != BETWEEN && op(i).life != OUTPUT) || value[i] >= 0)
			return no("a wrong result");
		v = value[i] = make(d);
		return true;
	}
	bool integer(const Layer &l, size_t i, int &v) {
		if (i >= l.in.size())
			return no("too few inputs");
		const Operand &o = op(l.in[i]);
		if (o.kind != INT || !kept(o) || o.size < 4)
			return no("a setting that is not kept");
		v = at<int32_t>(o.data, 0);
		return std::abs(int64_t(v)) <= 1 << 20 ? true : no("a wild setting");
	}
	bool channels_last(const Layer &l, size_t i) {	// Without the setting it is so
		if (i >= l.in.size())
			return true;
		const Operand &o = op(l.in[i]);
		return o.life == NONE || (o.kind == BOOL && kept(o) && o.size && !o.data[0]) ? true : no("channels first");
	}
	bool fused(const Layer &l, size_t i, Range &r) {
		int a;
		if (!integer(l, i, a))
			return false;
		static const Range all[] = {{-INF, INF}, {0, INF}, {-1, 1}, {0, 6}};
		if (a < 0 || a > 3)
			return no("another activation");
		r = all[a];
		return true;
	}
	static After limits(Range r) {
		if (r.low == 0 && r.high == INF)
			return {Table::relu};
		return r.low == -INF && r.high == INF ? After{} : After{Table::clip, r.low, r.high};
	}
	// Writes to v with limits: straight when there are none, else over one more step
	int before(int v, const After &a) { return a.table == Table::none ? v : make(p.values[v].dims); }
	void finish(int from, int v, const After &a) { if (from != v) step(Step::ACT, from, v).after = a; }

	bool edges(const Layer &l, size_t i, bool same, int kh, int kw, const Dims &in, uint32_t (&e)[4], int &sy, int &sx) {	// e: top left bottom right
		int left, right, top, bottom, scheme;
		if (same) {
			if (!integer(l, i, scheme) || !integer(l, i + 1, sx) || !integer(l, i + 2, sy) || sx < 1 || sy < 1)
				return no("a wrong step");
			if (scheme != 1 && scheme != 2)
				return no("another edge");
			auto one = [&](int n, int k, int s, int &a, int &b) { const int t = scheme == 1 ? std::max(0, ((n + s - 1) / s - 1) * s + k - n) : 0; a = t / 2, b = t - t / 2; };
			one(in.h, kh, sy, top, bottom), one(in.w, kw, sx, left, right);
		} else if (!integer(l, i, left) || !integer(l, i + 1, right) || !integer(l, i + 2, top) || !integer(l, i + 3, bottom) || !integer(l, i + 4, sx) || !integer(l, i + 5, sy))
			return false;
		if (left < 0 || right < 0 || top < 0 || bottom < 0 || sx < 1 || sy < 1 || sx > 2 || sy > 2 || kh < 1 || kw < 1)
			return no("a wrong edge or step");
		e[0] = top, e[1] = left, e[2] = bottom, e[3] = right;
		return true;
	}

	bool conv(const Layer &l, bool deep) {
		if (l.in.size() < 7 || l.out.size() != 1)
			return no("too few inputs");
		const Operand &w = op(l.in[1]), &b = op(l.in[2]);
		int x, y, sy, sx, multiplier = 1, dw = 1, dh = 1;
		Dims in;
		if (!source(l.in[0], x) || !kept(w) || !kept(b) || w.dims.size() != 4)
			return no("weights that are not kept");
		in = p.values[x].dims;
		const size_t n = l.in.size();
		const bool same = deep ? n == 8 || (n >= 9 && op(l.in[8]).kind == BOOL) : n == 7 || (n >= 8 && op(l.in[7]).kind == BOOL);
		size_t i = same ? 6 : 9;
		Range r;
		if (deep && !integer(l, i++, multiplier))
			return false;
		if (!fused(l, i, r) || !channels_last(l, i + 1) || (n > i + 2 && (!integer(l, i + 2, dw) || !integer(l, i + 3, dh))))
			return false;
		const int out = deep ? w.dims[3] : w.dims[0], kh = w.dims[1], kw = w.dims[2], lines = deep ? 1 : w.dims[3];
		if (dw < 1 || dh < 1 || kh < 1 || kw < 1 || kh > 16 || kw > 8 || dw > 8 || dh > 8)
			return no("a large kernel");
		const int eh = (kh - 1) * dh + 1, ew = (kw - 1) * dw + 1;
		if (deep ? multiplier != 1 || out != int(in.c) || w.dims[0] != 1 : lines != int(in.c))
			return no("groups of channels");
		if (eh > 16 || ew > 8 || uint64_t(std::max(out, 0)) * lines * eh * ew > 64 << 20)
			return no("a large kernel");
		Step s{Step::CONV};
		uint32_t e[4];
		if (!edges(l, 3, same, eh, ew, in, e, sy, sx) || !weights(w, b, op(l.in[0]).scale, out, s.conv))
			return false;
		s.conv.kh = eh, s.conv.kw = ew, s.conv.sy = sy, s.conv.sx = sx, s.conv.top = e[0], s.conv.left = e[1], s.conv.bottom = e[2], s.conv.right = e[3], s.conv.depthwise = deep;
		auto &t = s.conv.weights;
		t.assign(size_t(out) * lines * eh * ew, 0);
		for (int o = 0; o < out; o++)
			for (int a = 0; a < kh; a++)
				for (int c = 0; c < kw; c++)
					for (int k = 0; k < lines; k++)
						t[((size_t(o) * lines + k) * eh + a * dh) * ew + c * dw] = deep ? weight(w, (size_t(a) * kw + c) * out + o, o) : weight(w, ((size_t(o) * kh + a) * kw + c) * lines + k, o);
		if (!target(l.out[0], y))
			return false;
		s.in = x, s.out = y, s.conv.after = limits(both(r, range(op(l.out[0]))));
		p.steps.push_back(std::move(s));
		return true;
	}
	static float weight(const Operand &w, size_t i, int channel) { return number(w, i) * (w.kind == QUANT8_CHANNEL ? w.scales[channel] : 1); }
	bool weights(const Operand &w, const Operand &b, float in, int out, Conv &c) {	// Looks at both and takes the bias
		if (w.kind != TENSOR_FLOAT && w.kind != TENSOR_HALF && !quant(w.kind) && w.kind != QUANT8_CHANNEL)
			return no("weights of another kind");
		if (w.kind == QUANT8_CHANNEL && int(w.scales.size()) != out)
			return no("a wrong number of scales");
		if (count(w) * width(w.kind) > w.size || count(b) != uint64_t(out) || count(b) * width(b.kind) > b.size)
			return no("weights of a wrong size");
		if (b.kind != TENSOR_FLOAT && b.kind != TENSOR_HALF && b.kind != TENSOR_INT)
			return no("a bias of another kind");
		c.bias.resize(out);
		bool any = false;
		for (int o = 0; o < out; o++) {
			c.bias[o] = number(b, o) * (b.kind == TENSOR_INT ? in * (w.kind == QUANT8_CHANNEL ? w.scales[o] : w.scale) : 1);
			any |= c.bias[o] != 0;
			if (std::abs(c.bias[o]) > 60000)
				return no("a bias that is too large");
		}
		if (!any)
			c.bias.clear();
		return true;
	}

	bool full(const Layer &l) {
		if (l.in.size() < 4 || l.out.size() != 1)
			return no("too few inputs");
		const Operand &w = op(l.in[1]), &b = op(l.in[2]);
		int x, y;
		Range r;
		if (!source(l.in[0], x) || !kept(w) || !kept(b) || w.dims.size() != 2 || !fused(l, 3, r))
			return no("weights that are not kept");
		const int out = w.dims[0], lines = w.dims[1];
		if (out < 1 || lines != int(p.values[x].dims.c))
			return no("a picture that is laid out in one row");
		Step s{Step::CONV};
		if (!weights(w, b, op(l.in[0]).scale, out, s.conv) || !target(l.out[0], y))
			return false;
		const Dims &a = p.values[x].dims, &c = p.values[y].dims;
		if (int(c.c) != out || c.h != 1 || uint64_t(a.h) * a.w != c.w)
			return no("a result of another size");
		if (a.h != 1)
			return no("rows that change");
		s.conv.weights.resize(size_t(out) * lines);
		for (int o = 0; o < out; o++)
			for (int k = 0; k < lines; k++)
				s.conv.weights[size_t(o) * lines + k] = weight(w, size_t(o) * lines + k, o);
		s.in = x, s.out = y, s.conv.after = limits(both(r, range(op(l.out[0]))));
		p.steps.push_back(std::move(s));
		return true;
	}

	bool pair(const Layer &l, Two two, bool act) {
		if (l.in.size() < 2 || l.out.size() != 1)
			return no("too few inputs");
		Range r;
		int a = l.in[0], b = l.in[1], x, y, z;
		if (act && !fused(l, 2, r))
			return false;
		if (kept(op(a)) && kept(op(b)))
			return no("nothing to do");
		if (!target(l.out[0], z))
			return false;
		const After after = limits(both(r, range(op(l.out[0]))));
		const int to = before(z, after);
		const Dims o = p.values[z].dims;
		if (kept(op(a)) || kept(op(b))) {
			const bool turned = kept(op(a));
			const Operand &k = op(turned ? a : b);
			Dims d;
			if (!source(turned ? b : a, x) || !type(turned ? a : b) || !dims(turned ? a : b, d) || count(k) * width(k.kind) > k.size)
				return false;
			if (!(p.values[x].dims == o) || d.h != 1 || d.w != 1 || (d.c != 1 && d.c != o.c) || two == Two::max || two == Two::min)
				return no("a kept picture");
			if (d.c == 1) {
				const float v = number(k, 0);
				Step &s = step(Step::SCALAR, x, to);
				s.scale = two == Two::mul ? v : two == Two::sub && turned ? -1 : 1;
				s.add = two == Two::mul ? 0 : two == Two::sub && !turned ? -v : v;
				if (std::abs(s.scale) > 60000 || std::abs(s.add) > 60000 || !std::isfinite(s.scale + s.add))
					return no("a number that is too large");
			} else {	// One number for each channel
				Step &s = step(Step::CONV, x, to);
				s.conv.depthwise = true;
				for (uint32_t c = 0; c < d.c; c++) {
					const float v = number(k, c);
					s.conv.weights.push_back(two == Two::mul ? v : two == Two::sub && turned ? -1 : 1);
					if (two != Two::mul)
						s.conv.bias.push_back(two == Two::sub && !turned ? -v : v);
				}
			}
		} else {
			if (!source(a, x) || !source(b, y))
				return false;
			Step &s = step(Step::TWO, x, to);
			s.in2 = y, s.two = two;
		}
		finish(to, z, after);
		return true;
	}

	bool alone(const Layer &l, After a, Range natural) {	// One in, one out, each number for itself
		int x, y;
		if (l.in.empty() || l.out.size() != 1 || !source(l.in[0], x) || !target(l.out[0], y))
			return no("too few inputs");
		if (!(p.values[x].dims == p.values[y].dims))
			return no("a result of another size");
		const Operand &o = op(l.out[0]);
		const Range can = range(o), got = both(natural, range(op(l.in[0])));
		const Range from = a.table == Table::none || a.table == Table::relu || a.table == Table::clip || a.table == Table::relu6 ? both(got, natural) : natural;
		const bool cut = from.low < can.low - o.scale || from.high > can.high + o.scale;
		if (cut && (a.table == Table::none || a.table == Table::relu || a.table == Table::relu6 || a.table == Table::clip))
			step(Step::ACT, x, y).after = limits(both(natural, can));	// Both in one
		else {
			const After more = cut ? limits(can) : After{};
			const int to = before(y, more);
			step(Step::ACT, x, to).after = a;
			finish(to, y, more);
		}
		return true;
	}

	// Below zero each channel has a slope of its own. relu(x) - slope * relu(-x), from what the engine has
	bool slope(const Layer &l) {
		int x, y;
		if (l.in.size() != 2 || l.out.size() != 1 || !source(l.in[0], x))
			return no("too few inputs");
		const Operand &k = op(l.in[1]), &o = op(l.out[0]);
		const Dims d = p.values[x].dims;
		const uint64_t n = count(k);
		if (!kept(k) || !type(l.in[1]) || (n != 1 && (n != d.c || k.dims.back() != int(d.c))) || k.size < n * width(k.kind))
			return no("a slope that is not one for each channel");
		std::vector<float> a(d.c);
		bool below = false;
		for (uint32_t c = 0; c < d.c; c++) {
			a[c] = number(k, n == 1 ? 0 : c), below |= a[c] < 0;
			if (!std::isfinite(a[c]) || std::abs(a[c]) > 64)
				return no("a wild slope");
		}
		if (!target(l.out[0], y) || !(p.values[y].dims == d))
			return no("a result of another size");
		auto times = [&](int from, After after, auto f) {
			const int to = make(d);
			Step &s = step(Step::CONV, from, to);
			s.conv.depthwise = true, s.conv.after = after;
			for (uint32_t c = 0; c < d.c; c++)
				s.conv.weights.push_back(f(c));
			return to;
		};
		const int up = make(d);
		step(Step::ACT, x, up).after = {Table::relu};
		const int down = below ? times(times(x, {Table::relu}, [](uint32_t) { return -1.f; }), {}, [&](uint32_t c) { return a[c]; }) : times(x, {Table::relu}, [&](uint32_t c) { return -a[c]; });
		const After more = quant(o.kind) ? limits(range(o)) : After{};
		const int to = before(y, more);
		Step &s = step(Step::TWO, up, to);
		s.in2 = down, s.two = Two::sub;
		finish(to, y, more);
		return true;
	}

	bool same(const Layer &l) {	// Another shape, the same numbers in the same order
		int x;
		Dims d;
		if (l.in.empty() || l.out.size() != 1 || !source(l.in[0], x) || !dims(l.out[0], d) || !type(l.out[0]))
			return no("too few inputs");
		if (!(p.values[x].dims == d) || value[l.out[0]] >= 0)
			return no("a shape with another order");
		const Operand &a = op(l.in[0]), &b = op(l.out[0]);
		if (a.kind != b.kind || a.scale != b.scale || a.zero != b.zero)
			return no("numbers that change");
		value[l.out[0]] = x;
		return true;
	}

	bool pool(const Layer &l, bool max) {
		if (l.in.size() < 7 || l.out.size() != 1)
			return no("too few inputs");
		int x, y, kh, kw, sy, sx;
		Range r;
		const size_t n = l.in.size();
		const bool same = n == 7 || (n >= 8 && op(l.in[7]).kind == BOOL && n < 10);
		const size_t i = same ? 4 : 7;
		if (!source(l.in[0], x) || !integer(l, i, kw) || !integer(l, i + 1, kh) || !fused(l, i + 2, r) || !channels_last(l, i + 3))
			return false;
		uint32_t e[4];
		const Dims in = p.values[x].dims;
		// A step does not matter when there is one result only
		int px = -1, py = -1;
		if (same ? integer(l, 2, px) && integer(l, 3, py) : integer(l, 5, px) && integer(l, 6, py)) {}
		if (!edges(l, 1, same, kh, kw, in, e, sy, sx)) {
			int scheme = 0;
			const bool whole_picture = kh == int(in.h) && kw == int(in.w) && px > 0 && py > 0 && (same ? integer(l, 1, scheme) && scheme == 2 : false);
			if (!whole_picture)
				return false;
			p.why.clear();
			sy = sx = 1, e[0] = e[1] = e[2] = e[3] = 0;
		}
		if (!target(l.out[0], y))
			return false;
		const Operand &o = op(l.out[0]), &a = op(l.in[0]);
		const bool equal = a.kind == o.kind && a.scale == o.scale && a.zero == o.zero;	// Then the limits are those of the input
		const After after = limits(equal ? r : both(r, range(o)));
		const int to = before(y, after);
		Step &s = step(Step::POOL, x, to);
		s.pool = {uint32_t(kh), uint32_t(kw), uint32_t(sy), uint32_t(sx), e[0], e[1], e[2], e[3], max};
		finish(to, y, after);
		return true;
	}

	bool mean(const Layer &l) {
		int x, y;
		if (l.in.size() < 2 || l.out.size() != 1 || !source(l.in[0], x))
			return no("too few inputs");
		const Operand &a = op(l.in[1]);
		const int sides = op(l.in[0]).dims.size();
		if (!kept(a) || a.kind != TENSOR_INT || count(a) * 4 > a.size || sides != 4)
			return no("another mean");
		int seen = 0;
		for (uint64_t i = 0; i < count(a); i++) {
			const int k = at<int32_t>(a.data, i);
			seen |= 1 << ((k < 0 ? k + sides : k) & 31);
		}
		if (seen != 6 || !target(l.out[0], y))
			return no("another mean");
		const After after = limits(range(op(l.out[0])));
		const int to = before(y, after);
		step(Step::MEAN, x, to);
		finish(to, y, after);
		return true;
	}

	bool join(const Layer &l) {
		int axis, y;
		if (l.in.size() < 2 || l.out.size() != 1 || !integer(l, l.in.size() - 1, axis))
			return no("too few inputs");
		const Operand &o = op(l.out[0]);
		if (axis != int(o.dims.size()) - 1 || !target(l.out[0], y))
			return no("joined along another side");
		uint32_t to = 0;
		for (size_t i = 0; i + 1 < l.in.size(); i++) {
			int x;
			if (!source(l.in[i], x))
				return false;
			const Dims d = p.values[x].dims, e = p.values[y].dims;
			if (d.h != e.h || d.w != e.w || to + d.c > e.c)
				return no("a result of another size");
			const Range can = range(o), got = range(op(l.in[i]));
			Step &s = step(Step::ACT, x, y);
			s.to = to;
			if (got.low < can.low - o.scale || got.high > can.high + o.scale)
				s.after = limits(can);
			to += d.c;
		}
		return to == p.values[y].dims.c ? true : no("a result of another size");
	}

	bool split(const Layer &l) {
		int axis, n, x;
		if (l.in.size() != 3 || !source(l.in[0], x) || !integer(l, 1, axis) || !integer(l, 2, n) || n != int(l.out.size()))
			return no("too few inputs");
		const int sides = op(l.in[0]).dims.size();
		if ((axis < 0 ? axis + sides : axis) != sides - 1)
			return no("split along another side");
		uint32_t from = 0;
		for (int i : l.out) {
			int y;
			if (!target(i, y))
				return false;
			const Dims d = p.values[y].dims, e = p.values[x].dims;
			const Operand &a = op(l.in[0]), &b = op(i);
			if (d.h != e.h || d.w != e.w || from + d.c > e.c || a.kind != b.kind || a.scale != b.scale || a.zero != b.zero)
				return no("a result of another size");
			step(Step::ACT, x, y).from = from;
			from += d.c;
		}
		return from == p.values[x].dims.c ? true : no("a result of another size");
	}

	bool pad(const Layer &l) {	// The middle of a larger kernel
		int x, y;
		if (l.in.size() != 2 || l.out.size() != 1 || !source(l.in[0], x))
			return no("too few inputs");
		const Operand &e = op(l.in[1]), &a = op(l.in[0]), &b = op(l.out[0]);
		if (!kept(e) || e.kind != TENSOR_INT || a.dims.size() != 4 || count(e) != 8 || e.size < 32 || a.kind != b.kind || a.scale != b.scale || a.zero != b.zero)
			return no("another edge");
		int v[8], most = 0;
		for (int i = 0; i < 8; i++)
			v[i] = at<int32_t>(e.data, i), most = std::max(most, v[i]);
		if (v[0] || v[1] || v[6] || v[7] || std::min({v[2], v[3], v[4], v[5]}) < 0 || most > 3 || !target(l.out[0], y))
			return no("another edge");
		const uint32_t half = std::max(1, most), k = 2 * half + 1, c = p.values[x].dims.c;
		Step &s = step(Step::CONV, x, y);
		s.conv.depthwise = true, s.conv.kh = s.conv.kw = k;
		s.conv.top = half + v[2], s.conv.bottom = half + v[3], s.conv.left = half + v[4], s.conv.right = half + v[5];
		s.conv.weights.assign(size_t(c) * k * k, 0);
		for (uint32_t i = 0; i < c; i++)
			s.conv.weights[size_t(i) * k * k + half * k + half] = 1;
		return true;
	}

public:
	Maker(const Model &m, Plan &p) : m(m), p(p), value(m.operands.size(), -1) {}

	bool bring(int i) {
		Dims d;
		if (value[i] >= 0 || !type(i) || !dims(i, d))
			return no("a wrong input");
		value[i] = make(d);
		p.values.back().use = 1, p.values.back().operand = i;
		return true;
	}
	bool give(int i) {
		if (value[i] < 0)
			return no("an output that nothing makes");
		const int from = value[i];
		// The value itself can go out when nothing reads it and it is not in use yet
		bool read = p.values[from].use != 0;
		for (auto &s : p.steps)
			read |= s.in == from || s.in2 == from;
		const int v = read ? make(p.values[from].dims) : from;
		if (read)
			step(Step::ACT, from, v);
		p.values[v].use = 2, p.values[v].operand = i;
		return true;
	}
	bool layer(const Layer &l) {
		for (int i : l.in)
			if (i < 0 || size_t(i) >= m.operands.size())
				return no("a wrong number");
		for (int i : l.out)
			if (i < 0 || size_t(i) >= m.operands.size())
				return no("a wrong number");
		switch (l.type) {
		case ADD: return pair(l, Two::add, true);
		case SUB: return pair(l, Two::sub, true);
		case MUL: return pair(l, Two::mul, true);
		case MAXIMUM: return pair(l, Two::max, false);
		case MINIMUM: return pair(l, Two::min, false);
		case CONV: return conv(l, false);
		case DEPTHWISE: return conv(l, true);
		case FULL: return full(l);
		case AVERAGE: return pool(l, false);
		case MAX_POOL: return pool(l, true);
		case MEAN: return mean(l);
		case JOIN: return join(l);
		case SPLIT: return split(l);
		case PAD: return pad(l);
		case RELU: return alone(l, {Table::relu}, {0, INF});
		case PRELU: return slope(l);
		case RELU1: return alone(l, {Table::clip, -1, 1}, {-1, 1});
		case RELU6: return alone(l, {Table::relu6}, {0, 6});
		case LOGISTIC: return alone(l, {Table::sigmoid}, {0, 1});
		case TANH: return alone(l, {Table::tanh}, {-1, 1});
		case HARD_SWISH: return alone(l, {Table::hard_swish}, {-0.375f, INF});
		case QUANTIZE: case DEQUANTIZE: return alone(l, {}, {});
		case RESHAPE: case SQUEEZE: case EXPAND: return same(l);
		}
		return no("a layer of another kind");
	}
};

// Runs f(first, last) in four parts
template <typename F> void share(uint32_t n, F f)
{
	const uint32_t parts = std::min(4u, n);
	std::vector<std::thread> t;
	for (uint32_t i = 1; i < parts; i++)
		t.emplace_back(f, uint64_t(n) * i / parts, uint64_t(n) * (i + 1) / parts);
	f(0, parts ? n / parts : 0);
	for (auto &x : t)
		x.join();
}
}

size_t width(int kind)
{
	switch (kind) {
	case FLOAT: case INT: case TENSOR_FLOAT: case TENSOR_INT: return 4;
	case TENSOR_HALF: case HALF: return 2;
	default: return 1;
	}
}
uint64_t count(const Operand &o)
{
	uint64_t n = 1;
	for (int d : o.dims)
		if (d < 0 || (n *= d) > 1ull << 31)
			return 1ull << 40;
	return n;
}

std::vector<bool> supported(const Model &m, uint64_t least)
{
	uint64_t work = 0;
	std::vector<bool> r;
	if (!sound(m))
		return std::vector<bool>(m.layers.size());
	for (auto &l : m.layers) {	// Each for itself, with the engine's own rules
		Plan p;
		Maker k(m, p);
		bool ok = true;
		std::vector<int> seen;
		for (int i : l.in) {
			ok = ok && i >= 0 && size_t(i) < m.operands.size();
			if (ok && !kept(m.operands[i]) && m.operands[i].life != NONE && std::find(seen.begin(), seen.end(), i) == seen.end())
				ok = k.bring(i), seen.push_back(i);
		}
		ok = ok && k.layer(l);
		for (int i : l.out)
			ok = ok && k.give(i);
		Program g;
		r.push_back(ok && p.compile(g));
		for (auto &s : p.steps)
			if (r.back())
				work += p.load(s);
	}
	return work < least ? std::vector<bool>(r.size()) : r;
}

bool plan(const Model &m, Plan &p)
{
	if (!sound(m))
		return p.why = "a wrong zero", false;
	Maker k(m, p);
	for (int i : m.inputs)
		if (i < 0 || size_t(i) >= m.operands.size() || !k.bring(i))
			return false;
	for (auto &l : m.layers)
		if (!k.layer(l))
			return false;
	for (int i : m.outputs)
		if (i < 0 || size_t(i) >= m.operands.size() || !k.give(i))
			return false;
	for (auto &s : p.steps)
		p.work += p.load(s);
	return true;
}

uint64_t Plan::load(const Step &s) const
{
	const Dims &d = values[s.out].dims;
	return s.what == Step::CONV ? s.conv.weights.size() * d.h * d.w : d.count();
}

bool Plan::compile(Program &g)
{
	Builder b;
	for (auto &v : values)
		v.use == 1 ? b.input(v.dims) : v.use == 2 ? b.output(v.dims) : b.between(v.dims);
	bool ok = true;
	for (auto &s : steps) {
		switch (s.what) {
		case Step::CONV: ok = b.conv(s.in, s.out, s.conv, s.to); break;
		case Step::ACT: ok = b.act(s.in, s.out, s.after, s.to, s.from); break;
		case Step::SCALAR: ok = b.scalar(s.in, s.out, s.scale, s.add); break;
		case Step::TWO: ok = b.two(s.two, s.in, s.in2, s.out); break;
		case Step::POOL: ok = b.pool(s.in, s.out, s.pool); break;
		case Step::MEAN: ok = b.mean(s.in, s.out); break;
		}
		if (!ok)
			break;
	}
	if (ok && b.build(g))
		return true;
	why = b.why();
	return false;
}

void fill(const Operand &o, const uint8_t *from, const Dims &d, uint16_t *to)
{
	const size_t line = d.row() / 2, plane = line * d.h;
	uint16_t table[256];
	if (quant(o.kind))
		for (int i = 0; i < 256; i++)
			table[i] = half(((o.kind == QUANT8 ? i : int(int8_t(i))) - o.zero) * o.scale);
	for (size_t y = 0; y < d.h; y++)
		for (size_t x = 0; x < d.w; x++) {
			const size_t at0 = (y * d.w + x) * d.c;
			uint16_t *q = to + y * line + x;
			if (quant(o.kind))
				for (size_t c = 0; c < d.c; c++)
					q[c * plane] = table[from[at0 + c]];
			else if (o.kind == TENSOR_FLOAT)
				for (size_t c = 0; c < d.c; c++)
					q[c * plane] = half(at<float>(from, at0 + c));
			else
				for (size_t c = 0; c < d.c; c++)
					q[c * plane] = at<uint16_t>(from, at0 + c);
		}
}

void empty(const Operand &o, const uint16_t *from, const Dims &d, uint8_t *to)
{
	const size_t line = d.row() / 2, plane = line * d.h;
	const float turn = quant(o.kind) ? 1 / o.scale : 1;
	const int low = o.kind == QUANT8 ? 0 : -128;
	for (size_t y = 0; y < d.h; y++)
		for (size_t x = 0; x < d.w; x++) {
			const size_t at0 = (y * d.w + x) * d.c;
			const uint16_t *q = from + y * line + x;
			for (size_t c = 0; c < d.c; c++) {
				const uint16_t h = q[c * plane];
				if (o.kind == TENSOR_HALF)
					memcpy(to + 2 * (at0 + c), &h, 2);
				else {
					const float v = whole(h);
					if (o.kind == TENSOR_FLOAT)
						memcpy(to + 4 * (at0 + c), &v, 4);
					else
						to[at0 + c] = uint8_t(int(std::min<float>(low + 255, std::max<float>(low, std::round((std::isnan(v) ? 0 : v) * turn) + o.zero))));
				}
			}
		}
}

void reference(const Plan &p, std::vector<std::vector<float>> &v)
{
	v.resize(p.values.size());
	for (size_t i = 0; i < v.size(); i++)
		if (p.values[i].use != 1)
			v[i].assign(p.values[i].dims.count(), 0);
	auto curve = [](const After &a, float x) -> float {
		switch (a.table) {
		case Table::none: return x;
		case Table::relu: return std::max(0.f, x);
		case Table::relu6: return std::min(6.f, std::max(0.f, x));
		case Table::clip: return std::min(a.high, std::max(a.low, x));
		case Table::sigmoid: return 1 / (1 + std::exp(-x));
		case Table::tanh: return std::tanh(x);
		case Table::hard_swish: return x * std::min(6.f, std::max(0.f, x + 3)) / 6;
		}
		return x;
	};
	for (auto &s : p.steps) {
		const Dims a = p.values[s.in].dims, o = p.values[s.out].dims;
		const float *in = v[s.in].data();
		float *out = v[s.out].data() + s.to * size_t(o.h) * o.w;
		const size_t ap = size_t(a.h) * a.w, op = size_t(o.h) * o.w;
		switch (s.what) {
		case Step::CONV: {
			const Conv &c = s.conv;
			const uint32_t lines = c.depthwise ? 1 : a.c, n = c.weights.size() / (size_t(lines) * c.kh * c.kw);
			share(n, [&](uint32_t from, uint32_t last) {
				for (uint32_t k = from; k < last; k++) {
					float *to = out + k * op;
					std::fill(to, to + op, c.bias.empty() ? 0 : c.bias[k]);
					for (uint32_t l = 0; l < lines; l++)
						for (uint32_t ky = 0; ky < c.kh; ky++)
							for (uint32_t kx = 0; kx < c.kw; kx++) {
								const float w = c.weights[((size_t(k) * lines + l) * c.kh + ky) * c.kw + kx];
								if (!w)
									continue;
								const float *pic = in + (c.depthwise ? k : l) * ap;
								const int dx = int(kx) - int(c.left);
								int x0 = 0, x1 = o.w;
								while (x0 < x1 && x0 * int(c.sx) + dx < 0) x0++;
								while (x1 > x0 && (x1 - 1) * int(c.sx) + dx >= int(a.w)) x1--;
								for (uint32_t y = 0; y < o.h; y++) {
									const int sy = int(y * c.sy + ky) - int(c.top);
									if (sy < 0 || sy >= int(a.h))
										continue;
									const float *row = pic + size_t(sy) * a.w + dx;
									float *t = to + size_t(y) * o.w;
									if (c.sx == 1)
										for (int x = x0; x < x1; x++) t[x] += w * row[x];
									else
										for (int x = x0; x < x1; x++) t[x] += w * row[x * int(c.sx)];
								}
							}
					if (c.after.table != Table::none)
						for (size_t i = 0; i < op; i++)
							to[i] = curve(c.after, to[i]);
				}
			});
			break;
		}
		case Step::ACT: {
			const size_t n = std::min(a.c - s.from, o.c - s.to) * op;
			for (size_t i = 0; i < n; i++)
				out[i] = curve(s.after, in[s.from * ap + i]);
			break;
		}
		case Step::SCALAR:
			for (size_t i = 0; i < o.count(); i++)
				out[i] = in[i] * s.scale + s.add;
			break;
		case Step::TWO: {
			const Dims b = p.values[s.in2].dims;
			const float *in2 = v[s.in2].data();
			for (uint32_t c = 0; c < o.c; c++)
				for (uint32_t y = 0; y < o.h; y++)
					for (uint32_t x = 0; x < o.w; x++) {
						auto get = [&](const float *f, const Dims &d) { return f[(size_t(d.c > 1 ? c : 0) * d.h + (d.h > 1 ? y : 0)) * d.w + (d.w > 1 ? x : 0)]; };
						const float l = get(in, a), r = get(in2, b);
						out[(size_t(c) * o.h + y) * o.w + x] = s.two == Two::add ? l + r : s.two == Two::sub ? l - r : s.two == Two::mul ? l * r : s.two == Two::max ? std::max(l, r) : std::min(l, r);
					}
			break;
		}
		case Step::POOL:
			for (uint32_t c = 0; c < o.c; c++)
				for (uint32_t y = 0; y < o.h; y++)
					for (uint32_t x = 0; x < o.w; x++) {
						float sum = 0, most = -INF;
						int n = 0;
						for (uint32_t ky = 0; ky < s.pool.kh; ky++)
							for (uint32_t kx = 0; kx < s.pool.kw; kx++) {
								const int sy = int(y * s.pool.sy + ky) - int(s.pool.top), sx = int(x * s.pool.sx + kx) - int(s.pool.left);
								if (sy < 0 || sx < 0 || sy >= int(a.h) || sx >= int(a.w))
									continue;
								const float f = in[c * ap + size_t(sy) * a.w + sx];
								sum += f, most = std::max(most, f), n++;
							}
						out[c * op + size_t(y) * o.w + x] = s.pool.max ? most : sum / n;
					}
			break;
		case Step::MEAN:
			for (uint32_t c = 0; c < o.c; c++) {
				double sum = 0;
				for (size_t i = 0; i < ap; i++)
					sum += in[c * ap + i];
				out[c] = sum / ap;
			}
			break;
		}
	}
}

bool check(const Model &m, const Plan &p, const Program &g, Engine &e, std::string &why)
{
	std::vector<std::vector<float>> v(p.values.size());
	std::vector<int> at0;	// The value of each surface: first what comes in, then what goes out, as Builder does it
	for (int use : {1, 2})
		for (size_t i = 0; i < p.values.size(); i++)
			if (p.values[i].use == use)
				at0.push_back(i);
	if (at0.size() != g.surfaces.size())
		return why = "another number of surfaces", false;
	uint32_t r = 5;
	for (size_t s = 0; s < at0.size(); s++) {
		const auto &val = p.values[at0[s]];
		if (val.use != 1)
			continue;
		const Dims d = val.dims;
		const Operand &o = m.operands[val.operand];
		auto &f = v[at0[s]];
		f.resize(d.count());
		uint16_t *q = e.surface(s);
		const Range can = quant(o.kind) ? range(o) : Range{-1, 1};
		float wave = 0;
		for (size_t c = 0, i = 0; c < d.c; c++)
			for (size_t y = 0; y < d.h; y++)
				for (size_t x = 0; x < d.w; x++, i++) {
					r = r * 1103515245u + 12345;
					wave = 0.7f * wave + 0.3f * ((r >> 16 & 4095) / 4095.f);	// Not only noise: pictures have places that look alike
					const uint16_t h = half(can.low + (can.high - can.low) * (r >> 30 ? wave : (r >> 16 & 4095) / 4095.f));
					q[(c * d.h + y) * (d.row() / 2) + x] = h, f[i] = whole(h);
				}
	}
	reference(p, v);
	if (!e.run())
		return why = "the engine did not finish", false;
	for (size_t s = 0; s < at0.size(); s++) {
		const auto &val = p.values[at0[s]];
		if (val.use != 2)
			continue;
		const Dims d = val.dims;
		const Operand &o = m.operands[val.operand];
		const auto &f = v[at0[s]];
		const uint16_t *q = e.surface(s);
		const Range can = range(o);
		double off = 0, all = 0, worst = 0, most = 0;
		for (size_t c = 0, i = 0; c < d.c; c++)
			for (size_t y = 0; y < d.h; y++)
				for (size_t x = 0; x < d.w; x++, i++) {
					const double want = std::min(can.high, std::max(can.low, f[i])), got = std::min(can.high, std::max(can.low, whole(q[(c * d.h + y) * (d.row() / 2) + x])));
					if (!std::isfinite(got) || !std::isfinite(want))
						return why = "a number without end", false;
					off += (got - want) * (got - want), all += want * want, most = std::max(most, std::abs(want)), worst = std::max(worst, std::abs(got - want));
				}
		off = std::sqrt(off / d.count()), all = std::sqrt(all / d.count());
		const double step = quant(o.kind) ? o.scale : 1e-3;
		if (off > std::max(step, 0.02 * all) || worst > std::max(4 * step, 0.1 * most)) {
			char b[160];
			snprintf(b, sizeof b, "output %zu is off by %g, at worst %g, of %g", s, off, worst, most);
			return why = b, false;
		}
	}
	return true;
}
}
