// SPDX-License-Identifier: GPL-3.0-or-later
// The Neural Engine behind /dev/accel. With -DPRETEND the processor does the work, for the virtual machine
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "network.h"

namespace engine {
#ifdef PRETEND
namespace {
const char mark[] __attribute__((used, retain)) = "pretend engine";
struct Pretend : Engine {
	Plan plan;
	std::vector<std::vector<uint16_t>> s;
	std::vector<int> at;
	uint16_t *surface(int i) override { return s[i].data(); }
	bool run() override {
		std::vector<std::vector<float>> v(plan.values.size());
		auto each = [&](bool in) {
			for (size_t k = 0; k < at.size(); k++) {
				const auto &val = plan.values[at[k]];
				if ((val.use == 1) != in) continue;
				const Dims d = val.dims;
				auto &f = v[at[k]];
				f.resize(d.count());
				for (size_t c = 0, i = 0; c < d.c; c++)
					for (size_t y = 0; y < d.h; y++)
						for (size_t x = 0; x < d.w; x++, i++) {
							uint16_t &h = s[k][(c * d.h + y) * (d.row() / 2) + x];
							in ? void(f[i] = whole(h)) : void(h = half(f[i]));
						}
			}
		};
		each(true), reference(plan, v), each(false);
		return true;
	}
};
}
std::unique_ptr<Engine> Engine::load(const Program &p, const Plan &plan)
{
	auto e = std::make_unique<Pretend>();
	e->plan = plan;
	if (static int n = 0; FILE *f = fopen(("/data/local/tmp/neural/" + std::to_string(n++)).c_str(), "wb")) {	// For the driver's own checks, in the form of neural.bin
		uint32_t head[8] = {uint32_t(p.file.size())};
		for (int i = 0; i < 4; i++) head[1 + i] = p.table[i].size();
		for (auto &x : p.surfaces) head[x.out ? 6 : 5] += x.dims.bytes();
		uint64_t sum = 0, none = 0;
		fwrite(head, 1, sizeof head, f), fwrite(&sum, 1, 8, f), fwrite(p.file.data(), 1, p.file.size(), f), fwrite(&none, 1, -p.file.size() & 7, f);
		for (auto &t : p.table) fwrite(t.data(), 1, t.size(), f), fwrite(&none, 1, -t.size() & 7, f);
		fclose(f);
	}
	for (auto &x : p.surfaces) e->s.emplace_back(x.room / 2);
	for (int use : {1, 2})
		for (size_t i = 0; i < plan.values.size(); i++)
			if (plan.values[i].use == use) e->at.push_back(i);
	return e;
}
#else
#include <drm/ane_accel.h>
namespace {
constexpr char NODE[] = "/dev/own-neural";
// The driver never waits here: while the camera or its own power work holds the engine, it asks to come again
template <class F> bool again(F f)
{
	for (int i = 0; i < 2000; i++, usleep(500)) {
		if (f()) return true;
		if (errno != EAGAIN && errno != EINTR && errno != EBUSY) return false;
	}
	return false;
}
struct Real : Engine {
	int fd = -1;
	std::vector<std::pair<uint16_t *, size_t>> s;
	~Real() override {
		for (auto &[p, n] : s) munmap(p, n);
		if (fd >= 0) close(fd);
	}
	uint16_t *surface(int i) override { return s[i].first; }
	bool run() override {
		drm_ane_h16_exec e{};
		e.count = s.size(), e.flags = DRM_ANE_H16_EXEC_IN_PLACE;
		return again([&] { return !ioctl(fd, DRM_IOCTL_ANE_H16_EXEC, &e); });
	}
};
}
std::unique_ptr<Engine> Engine::load(const Program &p, const Plan &)
{
	auto e = std::make_unique<Real>();
	e->fd = open(NODE, O_RDWR | O_CLOEXEC);	// One program for each time it is open
	drm_ane_h16_section t[4] = {};
	for (int i = 0; i < 4; i++) t[i].kind = i + 1, t[i].size = p.table[i].size(), t[i].data_ptr = (uintptr_t)p.table[i].data();
	drm_ane_h16_load l{};
	l.hwx_ptr = (uintptr_t)p.file.data(), l.hwx_size = p.file.size(), l.sections_ptr = (uintptr_t)t, l.section_count = 4, l.flags = DRM_ANE_H16_LOAD_SURFACES;
	if (e->fd < 0 || !again([&] { return !ioctl(e->fd, DRM_IOCTL_ANE_H16_LOAD, &l); })) return nullptr;
	errno = EPROTO;	// From here on the driver has another idea of the program than we have
	if (l.surface_count != p.surfaces.size()) return nullptr;
	for (uint32_t i = 0; i < l.surface_count; i++) {
		const uint64_t n = i < 4 ? l.surface_size[i] : l.ext_surface_size[i - 4];
		const uint32_t way = i < 4 ? l.surface_direction[i] : l.ext_surface_direction[i - 4];
		if (n < p.surfaces[i].dims.bytes() || (way == 1) == p.surfaces[i].out) return nullptr;
		void *m;
		if (!again([&] { return (m = mmap(nullptr, n, way == 1 ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, e->fd, off_t(i + 1) << 32)) != MAP_FAILED; })) return nullptr;
		errno = EPROTO;
		e->s.push_back({(uint16_t *)m, n});
	}
	return e;
}
#endif
}
