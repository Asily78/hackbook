// SPDX-License-Identifier: GPL-3.0-or-later
// Two small networks with every kind of layer. If the engine does not do these like the processor, no app gets it
#include <cstring>
#include "network.h"

namespace engine {
void trial(int turn, Model &m, std::vector<std::vector<uint8_t>> &room)
{
	room.assign(64, {});	// Must not move
	size_t used = 0;
	auto operand = [&](int kind, int life, std::vector<int> dims, float scale = 0, int zero = 0) { Operand o; o.kind = kind, o.life = life, o.dims = std::move(dims), o.scale = scale, o.zero = zero; m.operands.push_back(o); return int(m.operands.size()) - 1; };
	auto constant = [&](int i, size_t n, auto f) {
		auto &b = room[used++];
		Operand &o = m.operands[i];
		b.resize(n * width(o.kind));
		for (size_t k = 0; k < n; k++) { const int32_t v = f(k); memcpy(&b[k * width(o.kind)], &v, width(o.kind)); }
		o.data = b.data(), o.size = b.size();
	};
	auto setting = [&](int v) { const int i = operand(INT, KEPT_COPY, {}); constant(i, 1, [v](size_t) { return v; }); return i; };
	uint32_t r = 7;
	auto random = [&](size_t) { r = r * 1103515245u + 12345; return int(r >> 16 & 255) - 128; };
	const int size = turn ? 20 : 34, c = turn ? 40 : 16;
	const int x = operand(QUANT8_SIGNED, INPUT, {1, size, size, 3}, 1 / 128.f);
	const int w = operand(QUANT8_SIGNED, KEPT_COPY, {c, 3, 3, 3}, 0.004f), b = operand(TENSOR_INT, KEPT_COPY, {c}, 0.004f / 128);
	constant(w, c * 27, random), constant(b, c, [&](size_t i) { return random(i) * 40; });
	const int half = size / 2, a = operand(QUANT8_SIGNED, BETWEEN, {1, half, half, c}, 6 / 255.f, -128);
	m.layers.push_back({3, {x, w, b, setting(1), setting(2), setting(2), setting(3)}, {a}});
	const int dw = operand(QUANT8_SIGNED, KEPT_COPY, {1, 3, 3, c}, 0.004f), db = operand(TENSOR_INT, KEPT_COPY, {c}, 0.004f * 6 / 255), d = operand(QUANT8_SIGNED, BETWEEN, {1, half, half, c}, 6 / 255.f, -128);
	constant(dw, c * 9, random), constant(db, c, [&](size_t i) { return random(i) * 20; });
	m.layers.push_back({4, {a, dw, db, setting(1), setting(1), setting(1), setting(1), setting(3)}, {d}});
	const int pw = operand(QUANT8_SIGNED, KEPT_COPY, {c, 1, 1, c}, 0.004f), pb = operand(TENSOR_INT, KEPT_COPY, {c}, 0.004f * 6 / 255), e = operand(QUANT8_SIGNED, BETWEEN, {1, half, half, c}, 0.1f);
	constant(pw, c * c, random), constant(pb, c, random);
	m.layers.push_back({3, {d, pw, pb, setting(2), setting(1), setting(1), setting(0)}, {e}});
	const int s = operand(QUANT8_SIGNED, BETWEEN, {1, half, half, c}, 0.15f), g = operand(QUANT8_SIGNED, BETWEEN, {1, 1, 1, c}, 0.15f), l = operand(QUANT8_SIGNED, BETWEEN, {1, 1, 1, c}, 1 / 256.f, -128), y = operand(QUANT8_SIGNED, BETWEEN, {1, half, half, c}, 0.15f);
	m.layers.push_back({0, {a, e, setting(0)}, {s}});
	const int axes = operand(TENSOR_INT, KEPT_COPY, {2});
	constant(axes, 2, [](size_t i) { return i + 1; });
	m.layers.push_back({31, {s, axes, setting(1)}, {g}});
	m.layers.push_back({14, {g}, {l}});
	m.layers.push_back({18, {s, l, setting(0)}, {y}});
	const int o = operand(QUANT8_SIGNED, OUTPUT, {1, (half + 1) / 2, (half + 1) / 2, c}, 0.15f);
	m.layers.push_back({17, {y, setting(1), setting(2), setting(2), setting(3), setting(3), setting(0)}, {o}});
	m.inputs = {x}, m.outputs = {o};
}
}
