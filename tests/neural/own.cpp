// SPDX-License-Identifier: GPL-3.0-or-later
// Makes one small network with our own generator, for compare.py.   own KIND NUMBERS... WEIGHTS TILING(-|7 numbers) OUT
#include "../../neural/program.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
using namespace engine;
int main(int n, char **v)
{
	const std::string kind = v[1];
	std::vector<int> a;
	for (int i = 2; i < n - 3; i++)
		a.push_back(atoi(v[i]));
	Builder b;
	Tiling t;
	if (*v[n - 2] != '-') {
		sscanf(v[n - 2], "%u,%u,%u,%u,%u,%u,%u", &t.ne, &t.f, &t.fat, &t.ocg, &t.pref, &t.max, &t.height);
		b.force = &t;
	}
	const Dims in = {uint32_t(a[0]), uint32_t(a[1]), uint32_t(a[2])};
	bool ok = false;
	if (kind == "conv") {	// c h w  out kh kw sy sx top left bottom right depthwise bias after
		Conv c;
		c.kh = a[4], c.kw = a[5], c.sy = a[6], c.sx = a[7], c.top = a[8], c.left = a[9], c.bottom = a[10], c.right = a[11], c.depthwise = a[12];
		c.after.table = Table(a[14]);
		std::ifstream f(v[n - 3], std::ios::binary);
		std::vector<char> raw((std::istreambuf_iterator<char>(f)), {});
		std::vector<float> all;
		for (size_t i = 0; i + 1 < raw.size(); i += 2) {
			uint16_t h;
			memcpy(&h, &raw[i], 2);
			all.push_back(whole(h));
		}
		const size_t count = size_t(a[3]) * (c.depthwise ? 1 : a[0]) * c.kh * c.kw;
		c.weights.assign(all.begin(), all.begin() + count);
		if (a[13])
			c.bias.assign(all.begin() + count, all.begin() + count + a[3]);
		const int x = b.input(in), y = b.output({uint32_t(a[3]), (in.h + c.top + c.bottom - c.kh) / c.sy + 1, (in.w + c.left + c.right - c.kw) / c.sx + 1});
		ok = b.conv(x, y, c);
	} else if (kind == "act") {
		const int x = b.input(in), y = b.output(in);
		ok = b.act(x, y, {Table(a[3])});
	} else if (kind == "scalar") {
		const int x = b.input(in), y = b.output(in);
		ok = b.scalar(x, y, atof(v[5]) , atof(v[6]));
	} else if (kind == "two") {	// c h w  c2 h2 w2 op
		const Dims z = {uint32_t(a[3]), uint32_t(a[4]), uint32_t(a[5])}, o = {std::max(in.c, z.c), std::max(in.h, z.h), std::max(in.w, z.w)};
		const int x = b.input(in), w = b.input(z), y = b.output(o);
		ok = b.two(Two(a[6]), x, w, y);
	} else if (kind == "pool") {	// c h w  kh kw sy sx top left bottom right max
		Pool p = {uint32_t(a[3]), uint32_t(a[4]), uint32_t(a[5]), uint32_t(a[6]), uint32_t(a[7]), uint32_t(a[8]), uint32_t(a[9]), uint32_t(a[10]), a[11] != 0};
		const int x = b.input(in), y = b.output({in.c, (in.h + p.top + p.bottom - p.kh) / p.sy + 1, (in.w + p.left + p.right - p.kw) / p.sx + 1});
		ok = b.pool(x, y, p);
	} else if (kind == "mean") {
		const int x = b.input(in), y = b.output({in.c, 1, 1});
		ok = b.mean(x, y);
	}
	Program p;
	if (!ok || !b.build(p)) {
		printf("no: %s\n", b.why().c_str());
		return 1;
	}
	std::ofstream(v[n - 1], std::ios::binary).write((char *)p.file.data(), p.file.size());
	for (int i = 0; i < 4; i++)
		std::ofstream(std::string(v[n - 1]) + "." + char('0' + i), std::ios::binary).write((char *)p.table[i].data(), p.table[i].size());
}
