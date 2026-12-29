// SPDX-License-Identifier: GPL-3.0-or-later
// Turns a small list of layers into a program for the Neural Engine of the M5.
// What the registers mean comes from vane (MIT, Copyright 2026 Bartosz Nitka), see licenses/vane-MIT.txt.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

struct Dims {
	uint32_t c = 1, h = 1, w = 1;
	bool operator==(const Dims &o) const { return c == o.c && h == o.h && w == o.w; }
	uint64_t count() const { return uint64_t(c) * h * w; }
	uint64_t row() const { return (2ull * w + 63) & ~63ull; }	// Bytes; every row starts at 64
	uint64_t bytes() const { return row() * h * c; }
};

enum class Table { none, relu, relu6, clip, sigmoid, tanh, hard_swish };
struct After { Table table = Table::none; float low = 0, high = 0; };	// What follows a layer in the same step

struct Conv {
	uint32_t kh = 1, kw = 1, sy = 1, sx = 1, top = 0, left = 0, bottom = 0, right = 0;
	bool depthwise = false;
	std::vector<float> weights;	// out, in (1 for depthwise), height, width
	std::vector<float> bias;	// out, or nothing
	After after;
};
struct Pool { uint32_t kh, kw, sy, sx, top, left, bottom, right; bool max; };
enum class Two { add, sub, mul, max, min };

struct Tiling { uint32_t ne = 4, f = 0, fat = 0, ocg = 0, pref = 0, max = 0, height = 0; };

struct Program {
	std::vector<uint8_t> file, table[4];
	struct Surface { Dims dims; bool out; uint64_t room; };
	std::vector<Surface> surfaces;	// In the order that the driver uses
	uint32_t tasks = 0;
};

class Builder {
public:
	int input(Dims d) { return value(d, 1); }
	int output(Dims d) { return value(d, 2); }
	int between(Dims d) { return value(d, 0); }
	// Each returns false when the engine cannot do it. A layer can write some of the channels of a value, from channel "to" on.
	bool conv(int in, int out, const Conv &c, uint32_t to = 0);
	bool act(int in, int out, After a, uint32_t to = 0, uint32_t from = 0);	// Table::none copies
	bool scalar(int in, int out, float scale, float add);			// in * scale + add
	bool two(Two op, int a, int b, int out);
	bool pool(int in, int out, const Pool &p);
	bool mean(int in, int out);						// Over height and width
	bool build(Program &p);
	const std::string &why() const { return why_; }
	const Dims &dims(int v) const { return values_[v].dims; }
	const Tiling *force = nullptr;	// Tests only: the tiling that macOS chose

private:
	struct Value { Dims dims; int use; uint64_t at = 0; int first = -1, last = -1; };
	struct Port { int value = -1; uint32_t channel = 0; Dims dims; };
	struct Task {
		std::vector<std::pair<uint32_t, uint32_t>> plain;
		bool planar = false, kernel = false, table = false, copy = false, sparse = false, direct = true;
		uint32_t ne = 0;
		Port in, in2, out;
		uint64_t weights = 0;
		void set(uint32_t reg, uint64_t v) { plain.push_back({reg, uint32_t(v)}); }
	};
	std::vector<Value> values_;
	std::vector<Task> tasks_;
	std::vector<uint8_t> kernel_;
	std::string why_;

	int value(Dims d, int use);
	bool no(const std::string &s) { if (why_.empty()) why_ = s; return false; }
	bool convolve(Port in, Port out, const Conv &c, uint32_t first, uint32_t count);
	void source(Task &t, const Port &p, uint64_t base, uint64_t row, uint64_t line, bool second, bool h1 = false);
	void result(Task &t, const Port &p, uint64_t base, bool direct, uint64_t row);
	void shape(Task &t, Dims in, Dims out, uint32_t height);
};

uint16_t half(float f);
float whole(uint16_t h);
}
