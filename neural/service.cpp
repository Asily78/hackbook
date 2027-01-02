// SPDX-License-Identifier: GPL-3.0-or-later
// own-neural: the Neural Engine for apps, behind Android's interface for neural networks.
// Each network runs once on the processor too before an app gets it. If the two do not agree, Android takes the processor.
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <map>
#include <mutex>
#include <poll.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/sysmacros.h>
#include <sys/system_properties.h>
#include <sys/utsname.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_process.h>
#include <android/binder_stability.h>
#include <android/binder_status.h>
#include "network.h"
#define NODE "/dev/own-neural"

using namespace engine;

namespace {
int log_ = -1;
void say(const char *form, ...)
{
	char b[400];
	va_list a;
	va_start(a, form);
	vsnprintf(b, sizeof b, form, a);
	va_end(a);
	if (log_ >= 0) dprintf(log_, "<4>hackbook: neural: %s\n", b);
}

#define NN "android.hardware.neuralnetworks."
constexpr uid_t USER = 2950;	// From the range that Android leaves to the maker of a device
constexpr uint64_t WORK = 6000000000;	// More is not checked, and what is not checked is not used
#ifdef PRETEND
constexpr uint64_t LEAST = 0;
#else
constexpr uint64_t LEAST = 5000000;	// The processor does less than that before the engine is awake
#endif
enum Status : int { FINE = 0, FAILED = 2, SHORT = 3, WRONG = 4 };
enum : int { ON, OFF, WAITING };
std::atomic<int> state{WAITING}, alive{0};
// Failures in a row, for each app: the models of one say nothing about those of another
std::mutex counting;
std::map<uid_t, int> wrong;
void failed() { std::lock_guard g(counting); wrong[AIBinder_getCallingUid()]++; }
void worked() { std::lock_guard g(counting); wrong.erase(AIBinder_getCallingUid()); }
bool usable()
{
	std::lock_guard g(counting);
	const auto i = wrong.find(AIBinder_getCallingUid());
	return state == ON && (i == wrong.end() || i->second < 5);
}
using Clock = std::chrono::steady_clock;
int64_t since(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count(); }

void *keep(void *p) { return p; }
void leave(void *) {}
binder_status_t nothing(AIBinder *, transaction_code_t, const AParcel *, AParcel *) { return STATUS_UNKNOWN_TRANSACTION; }
binder_status_t fine(AParcel *out)
{
	AStatus *s = AStatus_newOk();
	const binder_status_t r = AParcel_writeStatusHeader(out, s);
	AStatus_delete(s);
	return r;
}
binder_status_t fail(AParcel *out, int status)
{
	AStatus *s = AStatus_fromServiceSpecificError(status);
	const binder_status_t r = AParcel_writeStatusHeader(out, s);
	AStatus_delete(s);
	return r;
}
bool about(transaction_code_t code, AParcel *out)
{
	if (code == 16777215) return fine(out), AParcel_writeInt32(out, 1), true;	// Version 1 has all that is needed
	if (code == 16777214) return fine(out), AParcel_writeString(out, "", 0), true;
	return false;
}

// Reads what an app has sent. Nothing in it is trusted
class In {
	const AParcel *p;
	template <typename T> static bool room(void *to, int32_t n, T **b) {
		auto &v = *static_cast<std::vector<T> *>(to);
		if (n < 0) return *b = nullptr, true;
		if (size_t(n) > (1 << 20) / sizeof(T)) return false;	// More than one message can hold
		v.resize(n), *b = v.data();
		return true;
	}
public:
	bool good = true;
	explicit In(const AParcel *p) : p(p) {}
	int32_t number() { int32_t v = 0; good = good && !AParcel_readInt32(p, &v); return good ? v : 0; }
	int64_t large() { int64_t v = 0; good = good && !AParcel_readInt64(p, &v); return good ? v : 0; }
	float real() { float v = 0; good = good && !AParcel_readFloat(p, &v); return good ? v : 0; }
	int file() { int v = -1; good = good && !AParcel_readParcelFileDescriptor(p, &v); return good ? v : -1; }
	std::vector<int32_t> numbers() { std::vector<int32_t> v; good = good && !AParcel_readInt32Array(p, &v, room<int32_t>); return v; }
	std::vector<float> reals() { std::vector<float> v; good = good && !AParcel_readFloatArray(p, &v, room<float>); return v; }
	std::vector<int8_t> bytes() { std::vector<int8_t> v; good = good && !AParcel_readByteArray(p, &v, room<int8_t>); return v; }
	template <typename F> void record(F f) {	// One with a size in front; what is new in it is passed over
		if (number() != 1) { good = false; return; }
		const int32_t start = AParcel_getDataPosition(p), n = number();
		if (n < 4 || start > INT32_MAX - n) { good = false; return; }
		f([&] { return good && AParcel_getDataPosition(p) - start < n; });
		good = good && AParcel_getDataPosition(p) <= start + n && !AParcel_setDataPosition(p, start + n);
	}
	template <typename F> void list(int32_t most, F f) {
		const int32_t n = number();
		if (n > most) good = false;
		for (int32_t i = 0; i < n && good; i++) f();
	}
	AIBinder *binder() { AIBinder *b = nullptr; good = good && !AParcel_readStrongBinder(p, &b); return good ? b : nullptr; }
};

struct Place { int pool = 0; uint64_t from = 0, size = 0; };
Place place(In &in)
{
	Place l;
	in.record([&](auto) { l.pool = in.number(), l.from = in.large(), l.size = in.large(), in.large(); });
	return l;
}

struct Memory {	// Shared by the app
	uint8_t *start = nullptr;
	size_t size = 0, skip = 0;
	bool writes = false;
	Memory() = default;
	Memory(Memory &&o) noexcept { *this = std::move(o); }
	Memory &operator=(Memory &&o) noexcept { std::swap(start, o.start), std::swap(size, o.size), std::swap(skip, o.skip), std::swap(writes, o.writes); return *this; }
	~Memory() { if (start) munmap(start - skip, size + skip); }
	uint8_t *at(uint64_t from, uint64_t n) const { return start && from <= size && n <= size - from ? start + from : nullptr; }
};
Memory memory(In &in)
{
	Memory m;
	int fd = -1, prot = PROT_READ | PROT_WRITE;
	int64_t size = 0, from = 0;
	if (in.number() != 1) in.good = false;
	switch (in.good ? in.number() : -1) {
	case 0: in.record([&](auto) { fd = in.file(), size = in.large(); }); break;
	case 1: in.record([&](auto) { size = in.large(), prot = in.number(), fd = in.file(), from = in.large(); }); break;
	default: in.good = false;	// Buffers of the graphics
	}
	const int64_t page = sysconf(_SC_PAGESIZE);
	struct stat st;
	// A file that is shorter than it says would stop us with a signal later. ashmem has no length here
	const bool whole_file = fd >= 0 && !fstat(fd, &st) && (!S_ISREG(st.st_mode) || (from >= 0 && size >= 0 && st.st_size >= from && st.st_size - from >= size));
	if (in.good && whole_file && size > 0 && size <= 1ll << 30 && from >= 0) {
		m.skip = from % page, prot &= PROT_READ | PROT_WRITE;
		void *a = mmap(nullptr, size + m.skip, prot | PROT_READ, MAP_SHARED, fd, from - m.skip);
		if (a != MAP_FAILED) m.start = (uint8_t *)a + m.skip, m.size = size, m.writes = prot & PROT_WRITE;
	}
	if (fd >= 0) close(fd);
	return m;
}

struct Network {
	Model model;
	std::vector<int8_t> kept;
	std::vector<Memory> pools;
};
bool read_model(In &in, Network &n)
{
	std::vector<Place> places;
	bool other = false;
	in.record([&](auto more) {
		in.record([&](auto) {	// The main part
			in.list(100000, [&] {
				Operand o;
				Place l;
				in.record([&](auto rest) {
					o.kind = in.number(), o.dims = in.numbers(), o.scale = in.real(), o.zero = in.number(), o.life = in.number(), l = place(in);
					if (rest() && in.number()) {
						if (in.number() == 0) in.record([&](auto) { o.scales = in.reals(), o.channel = in.number(); });
						else in.bytes();
					}
				});
				n.model.operands.push_back(std::move(o)), places.push_back(l);
			});
			in.list(100000, [&] {
				Layer l;
				in.record([&](auto) { l.type = in.number(), l.in = in.numbers(), l.out = in.numbers(); });
				n.model.layers.push_back(std::move(l));
			});
			n.model.inputs = in.numbers(), n.model.outputs = in.numbers();
		});
		in.list(1000, [&] { in.record([&](auto) { other = true; }); });	// Loops and branches
		n.kept = in.bytes();
		in.list(1000, [&] { n.pools.push_back(memory(in)); });
		if (more()) n.model.relaxed = in.number();
	});
	if (!in.good) return false;
	for (size_t i = 0; i < places.size(); i++) {
		Operand &o = n.model.operands[i];
		const Place &l = places[i];
		if (o.life == KEPT_COPY) {
			if (l.from > n.kept.size() || l.size > n.kept.size() - l.from) return false;
			o.data = (const uint8_t *)n.kept.data() + l.from;
		} else if (o.life == KEPT_POOL) {
			if (l.pool < 0 || size_t(l.pool) >= n.pools.size() || !(o.data = n.pools[l.pool].at(l.from, l.size))) return false;
		} else continue;
		o.size = l.size;
	}
	return !other || (say("a network with branches"), true);
}

struct Ready {	// A network that can run
	Model model;	// Without the kept numbers
	Plan plan;
	std::unique_ptr<Engine> engine;
	std::vector<int> in, out;	// The surface of each input and output
	std::vector<Dims> in_dims, out_dims;
	std::mutex lock;
	Ready() { alive++; }
	~Ready() { alive--; }
};

std::shared_ptr<Ready> make(Network &n, std::string &why)
{
	auto r = std::make_shared<Ready>();
	Program g;
	const auto start = Clock::now();
	if (alive > 64) return why = "too many at once", nullptr;
	if (!plan(n.model, r->plan) || !r->plan.compile(g)) return why = r->plan.why, nullptr;
	if (r->plan.work > WORK) return why = "too large to check", nullptr;
	const int64_t made = since(start);
	r->engine = Engine::load(g, r->plan);
	if (!r->engine) return why = "the driver did not take it", failed(), nullptr;
	if (!check(n.model, r->plan, g, *r->engine, why)) return failed(), nullptr;
	int k = 0;
	std::vector<int> surface(r->plan.values.size(), -1);
	for (int use : {1, 2})
		for (size_t i = 0; i < surface.size(); i++)
			if (r->plan.values[i].use == use) surface[i] = k++;
	auto find = [&](int operand, int use, std::vector<int> &to, std::vector<Dims> &dims) {
		for (size_t i = 0; i < surface.size(); i++)
			if (r->plan.values[i].use == use && r->plan.values[i].operand == operand) return to.push_back(surface[i]), dims.push_back(r->plan.values[i].dims), true;
		return false;
	};
	for (int i : n.model.inputs) if (!find(i, 1, r->in, r->in_dims)) return why = "an input is missing", nullptr;
	for (int i : n.model.outputs) if (!find(i, 2, r->out, r->out_dims)) return why = "an output is missing", nullptr;
	r->model = std::move(n.model);
	for (auto &o : r->model.operands) o.data = nullptr, o.size = 0;
	for (auto &s : r->plan.steps) s.conv = {};
	const auto t = Clock::now();
	if (!r->engine->run()) return why = "the engine did not finish", nullptr;
	say("%zu layers, %u steps, %llu million operations: made in %lld ms, one run %lld us", r->model.layers.size(), g.tasks, (unsigned long long)r->plan.work / 500000, (long long)made / 1000000, (long long)since(t) / 1000);
	return r;
}

struct Result { int status = FAILED; std::vector<std::pair<std::vector<int>, bool>> shapes; int64_t engine = -1, all = -1; };
struct Argument { bool none = false; Place place; std::vector<int32_t> dims; };
struct Request { std::vector<Argument> in, out; std::vector<Memory> pools; };

bool read_request(In &in, Request &r)
{
	in.record([&](auto) {
		for (auto *l : {&r.in, &r.out})
			in.list(1000, [&] { Argument a; in.record([&](auto) { a.none = in.number(), a.place = place(in), a.dims = in.numbers(); }); l->push_back(std::move(a)); });
		in.list(1000, [&] {
			if (in.number() != 1 || in.number() != 0) in.good = false;	// No memory of our own
			else r.pools.push_back(memory(in));
		});
	});
	return in.good;
}

Result execute(Ready &n, const Request &q, bool measure)
{
	Result r;
	const auto start = Clock::now();
	if (q.in.size() != n.in.size() || q.out.size() != n.out.size()) return r.status = WRONG, r;
	auto find = [&](const Argument &a, const Operand &o, bool write, bool &small) -> uint8_t * {
		const uint64_t need = count(o) * width(o.kind);
		for (size_t i = 0; i < a.dims.size(); i++)
			if (a.dims.size() != o.dims.size() || (a.dims[i] && a.dims[i] != o.dims[i])) return nullptr;
		if (a.none || a.place.pool < 0 || size_t(a.place.pool) >= q.pools.size() || (write && !q.pools[a.place.pool].writes)) return nullptr;
		if (a.place.size < need) return small = true, nullptr;
		return q.pools[a.place.pool].at(a.place.from, need);
	};
	std::vector<uint8_t *> from, to;
	bool small = false;
	for (size_t i = 0; i < q.in.size(); i++)
		if (from.push_back(find(q.in[i], n.model.operands[n.model.inputs[i]], false, small)); !from.back()) return r.status = WRONG, r;
	for (size_t i = 0; i < q.out.size(); i++) {
		const Operand &o = n.model.operands[n.model.outputs[i]];
		bool little = false;
		to.push_back(find(q.out[i], o, true, little));
		r.shapes.push_back({o.dims, !little});
		if (!to.back() && !little) return r.status = WRONG, r;
		small |= little;
	}
	if (small) return r.status = SHORT, r;
	std::lock_guard g(n.lock);
	for (size_t i = 0; i < from.size(); i++) fill(n.model.operands[n.model.inputs[i]], from[i], n.in_dims[i], n.engine->surface(n.in[i]));
	const auto t = Clock::now();
	if (!n.engine->run()) return failed(), say("the engine did not finish"), r;
	worked();
	r.engine = since(t);
	for (size_t i = 0; i < to.size(); i++) empty(n.model.operands[n.model.outputs[i]], n.engine->surface(n.out[i]), n.out_dims[i], to[i]);
	r.status = FINE, r.all = since(start);
	if (!measure) r.engine = r.all = -1;
	return r;
}

template <typename F> void record(AParcel *p, F f)
{
	AParcel_writeInt32(p, 1);
	const int32_t from = AParcel_getDataPosition(p);
	AParcel_writeInt32(p, 0), f();
	const int32_t to = AParcel_getDataPosition(p);
	AParcel_setDataPosition(p, from), AParcel_writeInt32(p, to - from), AParcel_setDataPosition(p, to);
}
void timing(AParcel *p, const Result &r) { record(p, [&] { AParcel_writeInt64(p, r.engine), AParcel_writeInt64(p, r.all); }); }
binder_status_t answer(AParcel *out, const Result &r)
{
	if (r.status != FINE && r.status != SHORT) return fail(out, r.status);
	fine(out);
	record(out, [&] {
		AParcel_writeBool(out, r.status == FINE);
		AParcel_writeInt32(out, r.shapes.size());
		for (auto &[dims, enough] : r.shapes) record(out, [&] { AParcel_writeInt32Array(out, dims.data(), dims.size()), AParcel_writeBool(out, enough); });
		timing(out, r);
	});
	return STATUS_OK;
}

// What has run already, for an app that waits with a fence
binder_status_t done_call(AIBinder *b, transaction_code_t code, const AParcel *, AParcel *out)
{
	if (code != 1) return about(code, out) ? STATUS_OK : STATUS_UNKNOWN_TRANSACTION;
	const Result &r = *static_cast<Result *>(AIBinder_getUserData(b));
	fine(out), AParcel_writeInt32(out, r.status), timing(out, r), timing(out, r);
	return STATUS_OK;
}
AIBinder *offer(const AIBinder_Class *kind, void *with) { AIBinder *b = AIBinder_new(kind, with); AIBinder_markVintfStability(b); return b; }
binder_status_t hand(AParcel *out, AIBinder *b) { const binder_status_t r = AParcel_writeStrongBinder(out, b); AIBinder_decStrong(b); return r; }

using Held = std::shared_ptr<Ready>;
void held_delete(void *p) { delete static_cast<Held *>(p); }

binder_status_t burst_call(AIBinder *b, transaction_code_t code, const AParcel *p, AParcel *out)
{
	In in(p);
	if (code == 2) return fine(out);
	if (code != 1) return about(code, out) ? STATUS_OK : STATUS_UNKNOWN_TRANSACTION;
	Request q;
	if (!read_request(in, q)) return fail(out, WRONG);
	std::vector<int64_t> tokens;
	const binder_status_t s = AParcel_readInt64Array(p, &tokens, [](void *to, int32_t n, int64_t **b) { auto &v = *static_cast<std::vector<int64_t> *>(to); if (n > 1000) return false; v.resize(n < 0 ? 0 : n), *b = n < 0 ? nullptr : v.data(); return true; });
	return s ? fail(out, WRONG) : answer(out, execute(**static_cast<Held *>(AIBinder_getUserData(b)), q, in.number()));
}

binder_status_t network_call(AIBinder *b, transaction_code_t code, const AParcel *p, AParcel *out)
{
	const Held &n = *static_cast<Held *>(AIBinder_getUserData(b));
	In in(p);
	Request q;
	switch (code) {
	case 1:
		return read_request(in, q) ? answer(out, execute(*n, q, in.number())) : fail(out, WRONG);
	case 2: {
		if (!read_request(in, q)) return fail(out, WRONG);
		bool ok = true;
		in.list(1000, [&] {
			const int fd = in.file();
			pollfd w{fd, POLLIN, 0};
			if (fd >= 0) ok = ok && poll(&w, 1, 5000) == 1 && !(w.revents & (POLLERR | POLLNVAL)), close(fd);
		});
		const Result r = ok && in.good ? execute(*n, q, in.number()) : Result{};
		if (r.status != FINE) return fail(out, r.status);
		static AIBinder_Class *kind = AIBinder_Class_define(NN "IFencedExecutionCallback", keep, [](void *d) { delete static_cast<Result *>(d); }, done_call);
		fine(out);
		record(out, [&] { hand(out, offer(kind, new Result(r))), AParcel_writeParcelFileDescriptor(out, -1); });
		return STATUS_OK;
	}
	case 3: {
		static AIBinder_Class *kind = AIBinder_Class_define(NN "IBurst", keep, held_delete, burst_call);
		return fine(out), hand(out, offer(kind, new Held(n)));
	}
	}
	return about(code, out) ? STATUS_OK : STATUS_UNKNOWN_TRANSACTION;
}

int guard_ = -1;
int hear() { char c = 0; return recv(guard_, &c, 1, 0) == 1 ? c : 0; }
void tell(char c) { if (send(guard_, &c, 1, MSG_NOSIGNAL) == 1 && c == 't') hear(); }	// Goes on when it is written down

std::mutex busy;	// One new network at a time: the check wants the processor

binder_status_t prepare(const AParcel *p, AParcel *out)
{
	In in(p);
	Network n;
	const bool good = read_model(in, n);
	in.number(), in.number(), in.large();	// Preference, priority, time
	for (int i = 0; i < 2; i++) in.list(1000, [&] { const int fd = in.file(); if (fd >= 0) close(fd); });
	in.bytes();
	AIBinder *to = in.binder();
	if (!to) return fail(out, WRONG);
	Held r;
	std::string why = "not a network";
	if (good && usable()) { std::lock_guard g(busy); tell('t'), r = make(n, why), tell('d'); }
	if (!r && usable()) say("not this network: %s", why.c_str());
	static AIBinder_Class *caller = AIBinder_Class_define(NN "IPreparedModelCallback", keep, leave, nothing), *kind = AIBinder_Class_define(NN "IPreparedModel", keep, held_delete, network_call);
	AIBinder_associateClass(to, caller);
	AParcel *q = nullptr, *a = nullptr;
	if (!AIBinder_prepareTransaction(to, &q)) {
		AParcel_writeInt32(q, r ? FINE : good ? FAILED : WRONG);
		if (r) hand(q, offer(kind, new Held(r)));
		else AParcel_writeStrongBinder(q, nullptr);
		AIBinder_transact(to, 1, &q, &a, 0);
		if (a) AParcel_delete(a);
	}
	AIBinder_decStrong(to);
	return r ? fine(out) : fail(out, good ? FAILED : WRONG);
}

binder_status_t device_call(AIBinder *, transaction_code_t code, const AParcel *p, AParcel *out)
{
	auto speed = [&](float t, float w) { record(out, [&] { AParcel_writeFloat(out, t), AParcel_writeFloat(out, w); }); };
	switch (code) {
	case 1: case 9: return fail(out, FAILED);	// No memory of our own, nothing kept in files
	case 2:
		fine(out);
		record(out, [&] {
			const float fast = usable() ? 0.1f : 100;
			speed(fast, fast), speed(fast, fast);
			const int kinds[] = {FLOAT, INT, 2, TENSOR_FLOAT, TENSOR_INT, QUANT8, BOOL, 7, TENSOR_HALF, 9, HALF, QUANT8_CHANNEL, 12, 13, QUANT8_SIGNED};
			AParcel_writeInt32(out, std::size(kinds));
			for (int k : kinds) record(out, [&] { AParcel_writeInt32(out, k); const bool ours = k == QUANT8 || k == QUANT8_SIGNED || k == QUANT8_CHANNEL || k == TENSOR_HALF; speed(ours ? fast : 100, ours ? fast : 100); });
			speed(100, 100), speed(100, 100);
		});
		return STATUS_OK;
	case 3: fine(out), record(out, [&] { AParcel_writeInt32(out, 0), AParcel_writeInt32(out, 0); }); return STATUS_OK;
	case 4: return fine(out), AParcel_writeInt32(out, 0);
	case 5: {
		In in(p);
		Network n;
		if (!read_model(in, n)) return fail(out, WRONG);
		const std::vector<bool> s = usable() ? supported(n.model, LEAST) : std::vector<bool>(n.model.layers.size());
		fine(out);
		return AParcel_writeBoolArray(out, &s, s.size(), [](const void *d, size_t i) { return bool((*static_cast<const std::vector<bool> *>(d))[i]); });
	}
	case 6: return fine(out), AParcel_writeInt32(out, 4);	// An accelerator
	case 7: return fine(out), AParcel_writeString(out, "Hackbook 1", 10);
	case 8: return prepare(p, out);
	}
	return about(code, out) ? STATUS_OK : STATUS_UNKNOWN_TRANSACTION;
}

bool first_try()
{
	for (int turn = 0; turn < 2; turn++) {
		Model m;
		std::vector<std::vector<uint8_t>> room;
		trial(turn, m, room);
		Plan p;
		Program q;
		std::string why;
		if (!plan(m, p) || !p.compile(q)) return say("first try %d: %s", turn + 1, p.why.c_str()), false;
		const auto engine = Engine::load(q, p);
		if (!engine) return say("first try %d: the driver did not take it, error %d", turn + 1, errno), false;
		if (!check(m, p, q, *engine, why)) return say("first try %d: %s", turn + 1, why.c_str()), false;
	}
	return true;
}
}

// The guard keeps the rights: it finds the engine, makes a way to it for this service, and writes down when something new is tried.
// Whoever stopped the Mac twice is left out until the system is a new one.
constexpr char DIR_[] = "/metadata/own-chips", TRIES[] = "/metadata/own-chips/apps.tries", GOOD[] = "/metadata/own-chips/apps.good";
std::string text(const char *path)
{
	char b[300];
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	const ssize_t n = fd < 0 ? 0 : read(fd, b, sizeof b);
	if (fd >= 0) close(fd);
	return {b, size_t(n > 0 ? n : 0)};
}
void keep_text(const char *path, const std::string &s)
{
	const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0) return;
	if (write(fd, s.data(), s.size()) >= 0) fsync(fd);
	close(fd);
}
std::string property(const char *name)
{
	char b[PROP_VALUE_MAX] = "";
	__system_property_get(name, b);
	return b;
}
[[noreturn]] void guard(int way)
{
	utsname u{};
	uname(&u);
	uint64_t sum = 14695981039346656037u;
	char b[4096];
	const int self = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
	for (ssize_t n; (n = read(self, b, sizeof b)) > 0;) for (ssize_t i = 0; i < n; i++) sum = (sum ^ uint8_t(b[i])) * 1099511628211u;
	close(self);
	const std::string id = std::string(u.version) + " " + std::to_string(sum);
	__system_property_set("vendor.own.neural", "waiting");
	auto answer = [&](char c) { return send(way, &c, 1, MSG_NOSIGNAL) == 1; };
	auto keep_state = [&](const char *s) { keep_text("/metadata/own-chips/apps.log", s); };	// For a look from macOS
	auto leave_out = [&](char c) { keep_state(c == 'n' ? "no engine\n" : "left out\n"), answer(c), __system_property_set("vendor.own.neural", "off"), _exit(0); };
	int tries = 0;
	mkdir(DIR_, 0700);
#ifndef PRETEND
	unsigned major = 0, minor = 0;
	const bool before = text(GOOD) == id;	// If not, own-chips.sh first tries work that macOS has made
	for (int i = 0; i < 400; i++, sleep(1))
		if (sscanf(text("/sys/class/accel/accel0/dev").c_str(), "%u:%u", &major, &minor) == 2 && (before || property("vendor.own.chips") == "done")) break;
	if (!major) leave_out('n');
	if (!before && access("/metadata/own-chips/neural.good", F_OK) && !access("/metadata/own-chips/neural.log", F_OK)) leave_out('s');
	unlink(NODE);
	if (mknod(NODE, S_IFCHR | 0600, makedev(major, minor)) || chown(NODE, USER, USER)) leave_out('n');
#endif
	const std::string old = text(TRIES);
	if (const size_t at = old.find('\n'); at != old.npos && old.substr(at + 1) == id) tries = atoi(old.c_str());
	if (tries >= 2) leave_out('s');
	answer('y');
	for (char c; recv(way, &c, 1, 0) == 1;) {
		if (c == 't') keep_text(TRIES, std::to_string(tries + 1) + "\n" + id);
		else unlink(TRIES), tries = 0;
		if (c == 'g') keep_state("on\n"), keep_text(GOOD, id), __system_property_set("vendor.own.neural", "on");
		if (c == 'b') keep_state("wrong or no answer\n"), unlink(GOOD), __system_property_set("vendor.own.neural", "off");
		if (c == 't') answer('k');
	}
	unlink(TRIES);	// The service has ended, but the Mac goes on
	_exit(0);
}

int main()
{
	log_ = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	int way[2];
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, way)) return 1;
	if (!fork()) close(way[0]), guard(way[1]);
	close(way[1]), guard_ = way[0];
	const gid_t none = USER;
	if (setgroups(1, &none) || setresgid(USER, USER, USER) || setresuid(USER, USER, USER) || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return say("cannot give up the rights"), 1;
	ABinderProcess_setThreadPoolMaxThreadCount(3);
	// Android waits for every service that is announced, so this one is there with or without an engine
	AIBinder *device = offer(AIBinder_Class_define(NN "IDevice", keep, leave, device_call), nullptr);
	if (AServiceManager_addService(device, NN "IDevice/neural-engine")) return say("Android did not take the service"), 1;
	ABinderProcess_startThreadPool();
	const int there = hear();	// Until the guard has found the engine and tried its luck
	bool good = false;
	if (there == 'y') tell('t'), good = first_try(), tell(good ? 'g' : 'b');
	state = good ? ON : OFF;
	say(good ? "apps can use the engine" : there == 's' ? "left out, its test did not end well before" : there == 'y' ? "the engine stays off" : "no engine");
	ABinderProcess_joinThreadPool();
	return 1;
}
