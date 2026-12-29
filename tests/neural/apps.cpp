// SPDX-License-Identifier: GPL-3.0-or-later
// What an app does: networks through Android's own library, once on the Neural Engine and once on Android's slow processor path. own-apps [UID]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>
#include <vector>
#include <dlfcn.h>
#include <unistd.h>

struct Type { int32_t type; uint32_t n; const uint32_t *dims; float scale; int32_t zero; };
struct Channel { uint32_t dim, n; const float *scales; };
#define F(r, name, ...) static r (*name)(__VA_ARGS__)
F(int, getDeviceCount, uint32_t *); F(int, getDevice, uint32_t, void **); F(int, Device_getName, void *, const char **);
F(int, Model_create, void **); F(void, Model_free, void *); F(int, Model_addOperand, void *, const Type *); F(int, Model_setOperandValue, void *, int32_t, const void *, size_t);
F(int, Model_setOperandSymmPerChannelQuantParams, void *, int32_t, const Channel *); F(int, Model_addOperation, void *, int, uint32_t, const uint32_t *, uint32_t, const uint32_t *);
F(int, Model_identifyInputsAndOutputs, void *, uint32_t, const uint32_t *, uint32_t, const uint32_t *); F(int, Model_finish, void *); F(int, Model_relaxComputationFloat32toFloat16, void *, bool);
F(int, Model_getSupportedOperationsForDevices, void *, void *const *, uint32_t, bool *); F(int, Compilation_createForDevices, void *, void *const *, uint32_t, void **); F(int, Compilation_finish, void *); F(void, Compilation_free, void *);
F(int, Execution_create, void *, void **); F(int, Execution_setInput, void *, int32_t, const void *, const void *, size_t); F(int, Execution_setOutput, void *, int32_t, const void *, void *, size_t); F(int, Execution_compute, void *); F(void, Execution_free, void *);
F(int, Burst_create, void *, void **); F(int, Execution_burstCompute, void *, void *); F(void, Burst_free, void *);

static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static uint32_t seed = 1;
static int any() { seed = seed * 1103515245u + 12345; return int(seed >> 16 & 255) - 128; }

enum { REAL = 3, INTS = 4, Q8 = 5, PER = 11, S8 = 14, ONE = 1, YES = 6 };
struct Net {
	void *m = nullptr;
	int kind;	// Q8, S8 or REAL
	std::deque<std::vector<uint8_t>> kept;
	std::deque<std::vector<uint32_t>> dims;
	struct Info { int kind; std::vector<uint32_t> d; float scale; int zero; };
	std::vector<Info> info;
	std::vector<uint32_t> in, out;
	bool bad = false;
	explicit Net(int k) : kind(k) { bad = Model_create(&m); }
	void ok(int r, const char *what) { if (r && !bad) printf("   %s: %d\n", what, r), bad = true; }
	static size_t size(const Info &i) { size_t n = i.kind == REAL || i.kind == INTS || i.kind == ONE ? 4 : 1; for (auto d : i.d) n *= d; return n; }
	uint32_t add(int k, std::vector<uint32_t> d, float s = 0, int z = 0) {
		dims.push_back(d);
		Type t{k, uint32_t(d.size()), d.empty() ? nullptr : dims.back().data(), k == REAL || k == PER || k == ONE || k == YES ? 0 : s, z};
		ok(Model_addOperand(m, &t), "operand"), info.push_back({k, d, s, z});
		return info.size() - 1;
	}
	template <typename T, typename G> uint32_t keep(uint32_t i, G f) {
		std::vector<T> v(size(info[i]) / sizeof(T));
		for (size_t k = 0; k < v.size(); k++) v[k] = f(k);
		kept.emplace_back((uint8_t *)v.data(), (uint8_t *)(v.data() + v.size()));
		ok(Model_setOperandValue(m, i, kept.back().data(), kept.back().size()), "value");
		return i;
	}
	uint32_t set(int v) { return keep<int32_t>(add(ONE, {}), [v](size_t) { return v; }); }
	uint32_t value(std::vector<uint32_t> d, float s = 0.05f, int z = 0) { return add(kind, d, s, kind == Q8 ? z + 128 : kind == REAL ? 0 : z); }
	uint32_t weights(std::vector<uint32_t> d, float s = 0.004f, int channel = -1) {
		if (kind == REAL) return keep<float>(add(REAL, d), [s](size_t) { return any() * s; });
		if (channel >= 0) {
			const uint32_t i = add(PER, d);
			std::vector<float> scales;
			for (uint32_t k = 0; k < d[channel]; k++) scales.push_back(s * (1 + k % 5 / 5.f));
			Channel c{uint32_t(channel), d[channel], scales.data()};
			ok(Model_setOperandSymmPerChannelQuantParams(m, i, &c), "scales");
			return keep<int8_t>(i, [](size_t) { return std::max(-127, any()); });
		}
		return kind == Q8 ? keep<uint8_t>(add(Q8, d, s, 120), [](size_t) { return any() + 128; }) : keep<int8_t>(add(S8, d, s, 0), [](size_t) { return any(); });
	}
	uint32_t bias(uint32_t n, float s, bool per = false) {
		if (kind == REAL) return keep<float>(add(REAL, {n}), [](size_t) { return any() / 256.f; });
		return keep<int32_t>(add(INTS, {n}, per ? 0 : s), [s](size_t) { return int(any() / 200.f / s); });
	}
	void op(int type, std::vector<uint32_t> a, std::vector<uint32_t> b) { ok(Model_addOperation(m, type, a.size(), a.data(), b.size(), b.data()), "layer"); }
	uint32_t conv(uint32_t x, uint32_t out, uint32_t k, uint32_t stride, int act, bool deep = false, bool per = false, float s = 0.06f, int z = 0, int scheme = 1) {
		const auto d = info[x].d;
		const float ws = 0.5f / 128 / std::sqrt(float(k * k * (deep ? 1 : d[3]))) * 2, xs = info[x].scale;
		const uint32_t w = weights(deep ? std::vector<uint32_t>{1, k, k, out} : std::vector<uint32_t>{out, k, k, d[3]}, ws, per ? deep ? 3 : 0 : -1), b = bias(out, xs * ws, per);
		const uint32_t h = scheme == 1 ? (d[1] + stride - 1) / stride : (d[1] - k) / stride + 1, v = scheme == 1 ? (d[2] + stride - 1) / stride : (d[2] - k) / stride + 1;
		const uint32_t y = value({1, h, v, out}, s, z);
		std::vector<uint32_t> a{x, w, b, set(scheme), set(stride), set(stride)};
		if (deep) a.push_back(set(1));
		a.push_back(set(act));
		op(deep ? 4 : 3, a, {y});
		return y;
	}
	bool finish() {
		ok(Model_identifyInputsAndOutputs(m, in.size(), in.data(), out.size(), out.data()), "ends");
		if (kind == REAL) ok(Model_relaxComputationFloat32toFloat16(m, true), "16 bits");
		ok(Model_finish(m), "finish");
		return !bad;
	}
};

static bool run(Net &n, void *device, std::vector<std::vector<uint8_t>> &in, std::vector<std::vector<uint8_t>> &out, double *ms, bool burst)
{
	void *c = nullptr, *e = nullptr, *b = nullptr;
	int r = Compilation_createForDevices(n.m, &device, 1, &c);
	if (!r) r = Compilation_finish(c);
	if (r) return printf("   compile: %d\n", r), false;
	if (burst) r = Burst_create(c, &b);
	for (int turn = 0; turn < (burst ? 3 : 1) && !r; turn++) {
		r = Execution_create(c, &e);
		for (size_t i = 0; i < in.size() && !r; i++) r = Execution_setInput(e, i, nullptr, in[i].data(), in[i].size());
		out.resize(n.out.size());
		for (size_t i = 0; i < out.size() && !r; i++) out[i].assign(Net::size(n.info[n.out[i]]), 0), r = Execution_setOutput(e, i, nullptr, out[i].data(), out[i].size());
		const double t = now();
		if (!r) r = burst ? Execution_burstCompute(e, b) : Execution_compute(e);
		*ms = now() - t, Execution_free(e);
	}
	if (b) Burst_free(b);
	Compilation_free(c);
	if (r) printf("   run: %d\n", r);
	return !r;
}

int main(int argc, char **argv)
{
	if (argc > 1 && (setgid(atoi(argv[1])) || setuid(atoi(argv[1])))) return 1;	// As an app
	void *l = dlopen("/apex/com.android.neuralnetworks/lib64/libneuralnetworks.so", RTLD_NOW);
	if (!l) return printf("no library: %s\n", dlerror()), 1;
#define G(name) if (!(name = (decltype(name))dlsym(l, "ANeuralNetworks" #name)) && !(name = (decltype(name))dlsym(l, "ANeuralNetworks_" #name))) return printf("no %s\n", #name), 1
	G(getDeviceCount); G(getDevice); G(Device_getName); G(Model_create); G(Model_free); G(Model_addOperand); G(Model_setOperandValue); G(Model_setOperandSymmPerChannelQuantParams); G(Model_addOperation); G(Model_identifyInputsAndOutputs); G(Model_finish);
	G(Model_relaxComputationFloat32toFloat16); G(Model_getSupportedOperationsForDevices); G(Compilation_createForDevices); G(Compilation_finish); G(Compilation_free); G(Execution_create); G(Execution_setInput); G(Execution_setOutput); G(Execution_compute); G(Execution_free); G(Burst_create); G(Execution_burstCompute); G(Burst_free);
	uint32_t count = 0;
	void *ours = nullptr, *slow = nullptr;
	getDeviceCount(&count);
	for (uint32_t i = 0; i < count; i++) {
		void *d; const char *name;
		getDevice(i, &d), Device_getName(d, &name);
		printf("device %s\n", name);
		if (!strcmp(name, "neural-engine")) ours = d;
		if (!strcmp(name, "nnapi-reference")) slow = d;
	}
	if (!ours || !slow) return printf("FAIL: the engine is not there\n"), 1;

	int good = 0, all = 0;
	for (int kind : {int(S8), int(Q8), int(REAL)})
		for (int t = 0; t < 14; t++) {
			Net n(kind);
			const char *name = "";
			auto done = [&](uint32_t y) { n.out.push_back(y); };
			const uint32_t x = n.value(t == 7 ? std::vector<uint32_t>{1, 40} : t == 12 ? std::vector<uint32_t>{1, 96, 96, 3} : std::vector<uint32_t>{1, 18, 21, 12}, t == 12 ? 1 / 128.f : 0.05f);
			n.in = {x};
			switch (t) {
			case 0: name = "convolution 3x3", done(n.conv(x, 20, 3, 1, 0)); break;
			case 1: name = "convolution 3x3, step 2, up to 6", done(n.conv(x, 33, 3, 2, 3)); break;
			case 2: name = "depthwise 3x3 and 1x1, a scale for each channel", done(n.conv(n.conv(x, 12, 3, 1, 3, true, kind == S8), 50, 1, 1, 1, false, kind == S8)); break;
			case 3: name = "convolution 5x5 without edge", done(n.conv(x, 16, 5, 1, 1, false, false, 0.06f, 0, 2)); break;
			case 4: { name = "sum and difference"; const uint32_t z = n.value({1, 18, 21, 12}, 0.03f, 5), a = n.value({1, 18, 21, 12}, 0.08f), b = n.value({1, 18, 21, 12}, 0.08f); n.in.push_back(z), n.op(0, {x, z, n.set(0)}, {a}), n.op(36, {x, z, n.set(1)}, {b}), done(a), done(b); break; }
			case 5: { name = "product with one number for each channel"; const uint32_t z = n.value({1, 1, 1, 12}, 0.02f), a = n.value({1, 18, 21, 12}, 0.1f); n.in.push_back(z), n.op(18, {x, z, n.set(0)}, {a}), done(a); break; }
			case 6: { name = "pools"; const uint32_t a = n.value({1, 9, 11, 12}), b = n.value({1, 18, 21, 12}); n.op(17, {x, n.set(1), n.set(2), n.set(2), n.set(2), n.set(2), n.set(0)}, {a}), n.op(1, {x, n.set(1), n.set(1), n.set(1), n.set(3), n.set(3), n.set(0)}, {b}), done(a), done(b); break; }
			case 7: { name = "fully connected"; const uint32_t w = n.weights({70, 40}, 0.001f), b = n.bias(70, 0.05f * 0.001f), y = n.value({1, 70}, 0.03f); n.op(9, {x, w, b, n.set(0)}, {y}), done(y); break; }
			case 8: { name = "joined and split"; const uint32_t y = n.value({1, 18, 21, 24}), a = n.value({1, 18, 21, 8}), b = n.value({1, 18, 21, 8}), c = n.value({1, 18, 21, 8}); n.op(2, {x, n.conv(x, 12, 1, 1, 0), n.set(3)}, {y}), n.op(87, {y, n.set(3), n.set(3)}, {a, b, c}), done(b), done(a), done(c); break; }
			case 9: { name = "curves"; const uint32_t a = kind == REAL ? n.value({1, 18, 21, 12}) : n.add(kind, {1, 18, 21, 12}, 1 / 256.f, kind == Q8 ? 0 : -128), b = n.add(kind, {1, 18, 21, 12}, 1 / 128.f, kind == Q8 ? 128 : 0), c = n.value({1, 18, 21, 12}); n.op(14, {x}, {a}), n.op(28, {x}, {b}), n.op(99, {x}, {c}), done(a), done(b), done(c); break; }
			case 10: { name = "limits"; const uint32_t a = n.value({1, 18, 21, 12}), b = n.value({1, 18, 21, 12}), c = n.value({1, 18, 21, 12}); if (kind != REAL) n.info[b].scale = 0.05f; n.op(19, {x}, {a}), n.op(21, {x}, {b}), done(a), done(b); n.op(18, {a, n.keep<float>(n.add(kind == REAL ? REAL : REAL, {1}), [](size_t) { return 0.5f; }), n.set(0)}, {c}); if (kind == REAL) done(c); break; }
			case 11: { name = "mean, and a new shape"; const uint32_t a = n.value({1, 1, 1, 12}), b = n.value({1, 12}), y = n.value({1, 30}, 0.03f); n.op(31, {x, n.keep<int32_t>(n.add(INTS, {2}), [](size_t i) { return i + 1; }), n.set(1)}, {a}), n.op(22, {a, n.keep<int32_t>(n.add(INTS, {2}), [](size_t i) { return i ? 12 : 1; })}, {b}), n.op(9, {b, n.weights({30, 12}, 0.002f), n.bias(30, 0.05f * 0.002f), n.set(0)}, {y}), done(y); break; }
			case 12: {	name = "a small picture network";
				uint32_t v = n.conv(x, 16, 3, 2, 3, false, kind == S8, 6 / 255.f, -128), c = 16;
				for (int k = 0; k < 6; k++) {
					const uint32_t s = k % 2 ? 1 : 2, o = k % 2 ? c : c * 2, e = n.conv(v, c * 4, 1, 1, 3, false, kind == S8, 6 / 255.f, -128), d = n.conv(e, c * 4, 3, s, 3, true, kind == S8, 6 / 255.f, -128), p = n.conv(d, o, 1, 1, 0, false, kind == S8);
					if (s == 1) { const uint32_t a = n.value(n.info[p].d, 0.08f); n.op(0, {v, p, n.set(0)}, {a}), v = a; } else v = p;
					c = o;
				}
				done(v); break; }
			case 13: { name = "an edge around"; const uint32_t a = n.value({1, 19, 23, 12}); n.op(32, {x, n.keep<int32_t>(n.add(INTS, {4, 2}), [](size_t i) { return i == 3 || i == 4 || i == 5; })}, {a}), done(n.conv(a, 16, 3, 2, 1, false, false, 0.06f, 0, 2)); break; }
			}
			if (t == 10 && kind != REAL) continue;	// Its numbers are of one kind only
			all++;
			const char *what = kind == S8 ? "signed 8 bits" : kind == Q8 ? "8 bits" : "16 bits";
			if (!n.finish()) { printf("FAIL %s, %s: the network itself\n", name, what); continue; }
			std::vector<uint8_t> can(256);
			bool some[256] = {};
			Model_getSupportedOperationsForDevices(n.m, &ours, 1, some);
			std::vector<std::vector<uint8_t>> in, a, b;
			for (uint32_t i : n.in) {
				in.emplace_back(Net::size(n.info[i]));
				if (kind == REAL) for (size_t k = 0; k + 3 < in.back().size(); k += 4) { const float f = any() / 40.f; memcpy(&in.back()[k], &f, 4); }
				else for (auto &v : in.back()) v = any();
			}
			double ta = 0, tb = 0, off = 0, worst = 0, most = 1e-9, sum = 0;
			if (!run(n, ours, in, a, &ta, t % 2) || !run(n, slow, in, b, &tb, false)) { printf("FAIL %s, %s: supported %d%d%d%d\n", name, what, some[0], some[1], some[2], some[3]); continue; }
			size_t numbers = 0;
			for (size_t i = 0; i < a.size(); i++)
				for (size_t k = 0; k < a[i].size(); k += kind == REAL ? 4 : 1, numbers++) {
					float p, q;
					if (kind == REAL) memcpy(&p, &a[i][k], 4), memcpy(&q, &b[i][k], 4);
					else p = kind == Q8 ? a[i][k] : int8_t(a[i][k]), q = kind == Q8 ? b[i][k] : int8_t(b[i][k]);
					off += std::abs(p - q), worst = std::max(worst, double(std::abs(p - q))), most = std::max(most, double(std::abs(q))), sum += q != b[i][0];
				}
			off /= numbers;
			const bool deep = t == 12, fine = kind == REAL ? worst < most * 0.01 : worst <= (deep ? 8 : 2) && off < (deep ? 1.2 : 0.6);
			good += fine;
			printf("%s %s, %s: %zu numbers, off by %.4f, at worst %.3f of %.1f, %.1f ms and %.1f ms\n", fine ? "ok  " : "FAIL", name, what, numbers, off, worst, most, ta, tb);
			Model_free(n.m);
		}
	printf("%d of %d networks\n%s\n", good, all, good == all ? "PASS" : "FAIL");
	return good != all;
}
