// SPDX-License-Identifier: GPL-3.0-or-later
// The networks of trial.cpp, and thousands of damaged ones, without an engine. sh network.sh
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../../neural/network.h"

using namespace engine;
static uint32_t r = 1;
static uint32_t any(uint32_t n) { r = r * 1103515245u + 12345; return (r >> 8) % n; }

int main(int argc, char **argv)
{
	const int rounds = argc > 1 ? atoi(argv[1]) : 4000;
	r = argc > 2 ? atoi(argv[2]) : 1;
	int taken = 0, wrong = 0;
	for (int turn = 0; turn < 2; turn++) {
		Model m;
		std::vector<std::vector<uint8_t>> room;
		trial(turn, m, room);
		Plan p; Program g;
		if (!plan(m, p) || !p.compile(g)) return printf("trial %d: %s\n", turn, p.why.c_str()), 1;
		auto e = Engine::load(g, p);
		std::string why;
		if (!check(m, p, g, *e, why)) return printf("trial %d: %s\n", turn, why.c_str()), 1;
		// A fault in the answer must be seen
		struct Broken : Engine { Engine &e; int at; Broken(Engine &e, int at) : e(e), at(at) {} uint16_t *surface(int i) override { return e.surface(i); } bool run() override { e.run(); for (int i = 0; i < 200; i++) e.surface(at)[i] = 0x4400; return true; } } b(*e, g.surfaces.size() - 1);
		if (check(m, p, g, b, why)) return puts("a wrong answer was taken"), 1;
		printf("trial %d: %u steps, %zu bytes\n", turn, g.tasks, g.file.size());
	}
	static const int wild[] = {0, 1, -1, 2, 3, 7, 8, 16, 255, 256, 16384, 16385, 1 << 20, 1 << 30, INT32_MAX, INT32_MIN};
	for (int i = 0; i < rounds; i++) {
		Model m;
		std::vector<std::vector<uint8_t>> room;
		trial(i & 1, m, room);
		for (int k = any(3) + 1; k--;) {
			Operand &o = m.operands[any(m.operands.size())];
			Layer &l = m.layers[any(m.layers.size())];
			auto number = [&] { return any(2) ? wild[any(std::size(wild))] : int(any(80)) - 8; };
			switch (any(12)) {
			case 0: o.kind = any(16); break;
			case 1: if (o.dims.size()) o.dims[any(o.dims.size())] = number(); break;
			case 2: o.dims.resize(any(6), 1); break;
			case 3: o.scale = any(2) ? 0 : float(number()); break;
			case 4: o.zero = number(); break;
			case 5: o.life = any(7), o.data = o.life == 3 && o.size ? o.data : nullptr, o.size = o.data ? o.size : 0; break;
			case 6: o.size = o.size ? any(o.size) : 0; break;
			case 7: l.type = any(100); break;
			case 8: if (l.in.size()) l.in[any(l.in.size())] = any(8) ? any(m.operands.size()) : number(); break;
			case 9: l.out.resize(any(3), any(m.operands.size())); break;
			case 10: l.in.resize(any(12), any(m.operands.size())); break;
			case 11: if (o.kind == INT && o.size == 4) { const int v = number(); for (auto &b : room) if (b.data() == o.data) memcpy(b.data(), &v, 4); } break;
			}
		}
		supported(m);
		Plan p; Program g;
		if (!plan(m, p) || !p.compile(g) || p.work > 200000000) continue;
		auto e = Engine::load(g, p);
		std::string why;
		taken++;
		if (!check(m, p, g, *e, why)) wrong++;
	}
	printf("%d damaged networks: %d could still run, %d of them gave numbers without end\nPASS\n", rounds, taken, wrong);
}
