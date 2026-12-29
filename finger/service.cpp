// SPDX-License-Identifier: GPL-3.0-or-later
// own-finger: the finger reader of the Mac for Android. It only runs when Touch ID was switched on in My Mac.
// A finger unlocks the screen. It is announced as weak, because Android's key store has no way to check the enclave's word
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <mutex>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include <sys/system_properties.h>
#include <thread>
#include <unistd.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_process.h>
#include <android/binder_stability.h>
#include <android/binder_status.h>
#include "finger.h"

void say(const char *form, ...)
{
	char b[300];
	va_list a;
	va_start(a, form);
	vsnprintf(b, sizeof b, form, a);
	va_end(a);
	const int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd >= 0) dprintf(fd, "<4>hackbook: finger: %s\n", b), close(fd);
}

namespace {
constexpr char HAL[] = "android.hardware.biometrics.fingerprint.IFingerprint", SESSION[] = "android.hardware.biometrics.fingerprint.ISession",
	CALLBACK[] = "android.hardware.biometrics.fingerprint.ISessionCallback", CANCEL[] = "android.hardware.biometrics.common.ICancellationSignal";
constexpr char HASH[] = "0a40e5aa0a942c5a4e577ffa6ade668ac294e269", CANCEL_HASH[] = "8a6cd86630181a4df6f20056259ec200ffe39209";
constexpr transaction_code_t VERSION_CODE = 16777215, HASH_CODE = 16777214;
constexpr int SENSOR = 0, FINGERS = 3;
enum : int8_t { UNAVAILABLE = 1, UNABLE = 2, NO_SPACE = 4, CANCELED = 5, NOT_REMOVED = 6 };	// Error
enum : int8_t { GOOD = 1, PARTIAL = 2, INSUFFICIENT = 3, DIRTY = 4, FAST = 6 };	// AcquiredInfo

// The first try to reach the enclave takes some seconds. What Android asks before that waits for it
std::mutex lock;
std::condition_variable changed;
enum { STARTING, WORKS, FAILED } state = STARTING;

binder_status_t fine(AParcel *out)
{
	AStatus *s = AStatus_newOk();
	const binder_status_t r = AParcel_writeStatusHeader(out, s);
	AStatus_delete(s);
	return r;
}

// Everything here is for Android's own finger service. It has seen the password or its proof before it asks; the proof itself is
// signed with a key that only Android's key store knows, so the check is who calls. An app that finds this service gets nothing
constexpr uid_t SYSTEM = 1000;
bool stranger() { return AIBinder_getCallingUid() != SYSTEM; }
binder_status_t denied(AParcel *out)
{
	AStatus *s = AStatus_fromExceptionCode(EX_SECURITY);
	const binder_status_t r = AParcel_writeStatusHeader(out, s);
	AStatus_delete(s);
	return r;
}

bool about(transaction_code_t code, AParcel *out, int version, const char *hash)
{
	if (code == VERSION_CODE) return fine(out), AParcel_writeInt32(out, version), true;
	if (code == HASH_CODE) return fine(out), AParcel_writeString(out, hash, strlen(hash)), true;
	return false;
}

void *keep(void *p) { return p; }
binder_status_t nothing(AIBinder *, transaction_code_t, const AParcel *, AParcel *) { return STATUS_UNKNOWN_TRANSACTION; }
void leave(void *) {}

// What Android is told
class Callback {
	AIBinder *to;
	void tell(transaction_code_t code, const std::function<void(AParcel *)> &write = nullptr) const {
		AParcel *in = nullptr, *out = nullptr;
		if (AIBinder_prepareTransaction(to, &in) != STATUS_OK) return;
		if (write) write(in);
		if (AIBinder_transact(to, code, &in, &out, 0) != STATUS_OK) say("Android did not hear %u", code);
		if (out) AParcel_delete(out);
	}
	void number(transaction_code_t code, int64_t n) const { tell(code, [n](AParcel *p) { AParcel_writeInt64(p, n); }); }
	void numbers(transaction_code_t code, const std::vector<int> &n) const { tell(code, [&n](AParcel *p) { AParcel_writeInt32Array(p, n.data(), (int32_t)n.size()); }); }

public:
	explicit Callback(AIBinder *b) : to(b) {
		static AIBinder_Class *kind = AIBinder_Class_define(CALLBACK, keep, leave, nothing);
		AIBinder_associateClass(to, kind);
	}
	Callback(const Callback &) = delete;
	~Callback() { AIBinder_decStrong(to); }
	void challenge(int64_t n) const { number(1, n); }
	void revoked(int64_t n) const { number(2, n); }
	void acquired(int8_t what) const { tell(3, [what](AParcel *p) { AParcel_writeByte(p, what); AParcel_writeInt32(p, 0); }); }
	void error(int8_t what) const { tell(4, [what](AParcel *p) { AParcel_writeByte(p, what); AParcel_writeInt32(p, 0); }); }
	void progress(int id, int left) const { tell(5, [=](AParcel *p) { AParcel_writeInt32(p, id); AParcel_writeInt32(p, left); }); }
	void other() const { tell(7); }
	void locked() const { tell(9); }
	void unlocked() const { tell(10); }
	void touched() const { tell(11); }
	void all(const std::vector<int> &n) const { numbers(12, n); }
	void removed(const std::vector<int> &n) const { numbers(13, n); }
	void authenticator(int64_t n) const { number(14, n); }
	void renewed(int64_t n) const { number(15, n); }
	void closed() const { tell(16); }
	void known(int id) const {
		tell(6, [id](AParcel *p) {
			AParcel_writeInt32(p, id);
			const int8_t none[32] = {};	// A token without a signature. A weak sensor opens no keys
			AParcel_writeInt32(p, 1);
			const int32_t from = AParcel_getDataPosition(p);
			AParcel_writeInt32(p, 0);
			AParcel_writeInt64(p, 0), AParcel_writeInt64(p, 0), AParcel_writeInt64(p, 0), AParcel_writeInt32(p, 0);
			AParcel_writeInt32(p, 1), AParcel_writeInt32(p, 12), AParcel_writeInt64(p, 0);	// Timestamp
			AParcel_writeByteArray(p, none, sizeof none);
			const int32_t to = AParcel_getDataPosition(p);
			AParcel_setDataPosition(p, from), AParcel_writeInt32(p, to - from), AParcel_setDataPosition(p, to);
		});
	}
};

// One piece of work at a time, which Android can end
struct Stop {
	std::atomic<bool> now{false};
	const int fd = eventfd(0, EFD_CLOEXEC);
	~Stop() { close(fd); }
	void set() { now = true; eventfd_write(fd, 1); { std::lock_guard g(lock); } changed.notify_all(); }
	void wait(int ms) const {	// For news of the reader, or the end
		pollfd p[2] = {{fd, POLLIN, 0}, {reader::news(), POLLIN, 0}};
		poll(p, 2, ms);
		if (p[1].revents & (POLLERR | POLLHUP)) usleep(50000);
	}
	void rest(int ms) const { pollfd p{fd, POLLIN, 0}; poll(&p, 1, ms); }
};

bool works(const Stop &s)
{
	std::unique_lock g(lock);
	changed.wait(g, [&] { return state != STARTING || s.now; });
	return state == WORKS && !s.now;
}

int8_t meaning(uint32_t guidance)
{
	switch (guidance) {
	case SEP_BIO_GUIDANCE_CENTER: return PARTIAL;
	case SEP_BIO_GUIDANCE_TOO_FAST: return FAST;
	case SEP_BIO_GUIDANCE_CLEAN: return DIRTY;
	case SEP_BIO_GUIDANCE_LIFT_AND_MOVE: return INSUFFICIENT;
	default: return 0;
	}
}

struct Session {
	const int user;
	const Callback to;
	std::thread worker;
	std::shared_ptr<Stop> stop = std::make_shared<Stop>();
	static std::atomic<int64_t> asked;	// The number that a password was typed for. It is good until Android takes it back

	Session(int u, AIBinder *cb) : user(u), to(cb) {}
	~Session() { end(); }
	void end() {
		stop->set();
		if (worker.joinable()) worker.join();
	}
	std::shared_ptr<Stop> begin(std::function<void(const Stop &)> what) {
		end();
		auto s = stop = std::make_shared<Stop>();
		worker = std::thread([s, what = std::move(what)] { what(*s); });
		return s;
	}

	bool usable(const Stop &s) const {
		if (works(s)) return true;
		to.error(s.now ? CANCELED : UNAVAILABLE);
		return false;
	}

	void enrol(const Stop &s, int64_t challenge) const {
		if (!usable(s)) return;
		if (!challenge || challenge != asked) return say("a finger without a password was refused"), to.error(UNABLE);
		int id = 0;
		while (id <= 0) getrandom(&id, sizeof id, 0), id &= 0x7fffffff;
		if (const int e = reader::enrol(user, id)) return say("new finger: %s", strerror(e)), to.error(e == ENOSPC ? NO_SPACE : UNABLE);
		uint32_t stage = 0;
		int left = 0;
		while (!s.now) {
			sep_bio_enrol_poll p{};
			s.wait(1000);
			if (s.now) break;
			if (!reader::enrolling(p)) { say("new finger: %s", strerror(errno)); reader::cancel(); return to.error(UNABLE); }
			if (p.state == SEP_BIO_STATE_DONE) return say("new finger added"), to.acquired(GOOD), to.progress(id, 0);
			if (p.state == SEP_BIO_STATE_FAILED || p.state == SEP_BIO_STATE_IDLE) return say("new finger failed, %u", p.status), to.error(UNABLE);
			if (p.status == 5) { if (const int8_t w = meaning(p.guidance)) to.acquired(w); }
			if (p.stage == stage) continue;
			stage = p.stage;
			to.acquired(GOOD);
			const int now = p.progress_percent >= 100 ? 1 : (int)(100 - p.progress_percent + 4) / 5;	// Twenty steps look smooth
			if (now != left) to.progress(id, left = now);
		}
		reader::cancel();
		to.error(CANCELED);
	}

	void look(const Stop &s, bool only_touch) const {
		if (!usable(s)) return;
		int bad = 0;
		while (!s.now) {
			if (const int e = reader::verify()) {	// The Mac may just go to sleep
				if (++bad > 20) return say("compare: %s", strerror(e)), to.error(UNAVAILABLE);
				s.rest(bad * 100);
				continue;
			}
			sep_bio_verify_poll p{};
			bool asked_well = true;
			do s.wait(1000);
			while (!s.now && (asked_well = reader::verifying(p)) && (p.state == SEP_BIO_STATE_PENDING || p.state == SEP_BIO_STATE_PROGRESS));
			if (s.now) break;
			if (!asked_well || p.state != SEP_BIO_STATE_DONE || p.result == SEP_BIO_NOT_COMPARED) {
				if (asked_well && p.status == SEP_BIO_STATUS_LOCKOUT) return say("locked until the next password"), to.locked();
				if (asked_well && p.status == 5) {	// No finger, or no good picture of it
					bad = 0;
					if (const int8_t w = meaning(p.guidance)) to.acquired(w);
					continue;
				}
				if (++bad > 20) return say("compare failed, %u", p.status), to.error(UNAVAILABLE);
				s.rest(bad * 100);
				continue;
			}
			bad = 0;
			to.acquired(GOOD);
			if (only_touch) return to.touched();
			std::vector<Finger> all;
			if (p.result == SEP_BIO_MATCH && reader::fingers(all))
				for (const Finger &f : all)
					if (f.user == user && !memcmp(f.uuid, p.uuid, sizeof f.uuid)) return to.known(f.id);
			to.other();
			s.rest(300);
		}
		reader::cancel();
		to.error(CANCELED);
	}

	void list(const Stop &s) const {
		std::vector<Finger> all;
		if (!usable(s)) return;
		if (!reader::fingers(all)) return to.error(UNABLE);	// An empty list would make Android forget its names
		std::vector<int> mine;
		for (const Finger &f : all) if (f.user == user) mine.push_back(f.id);
		to.all(mine);
	}

	void remove(const Stop &s, const std::vector<int> &which) const {
		std::vector<Finger> all;
		if (!usable(s)) return;
		if (!reader::fingers(all)) return to.error(NOT_REMOVED);
		std::vector<int> gone;
		for (const int id : which) {
			bool ok = true;
			for (const Finger &f : all) if (f.user == user && f.id == id && !reader::remove(f)) ok = false, say("remove: %s", strerror(errno));
			if (ok) gone.push_back(id);
		}
		if (gone.size() < which.size()) to.error(NOT_REMOVED);
		else to.removed(gone);
	}
};
std::atomic<int64_t> Session::asked{0};

// ICancellationSignal
void *stop_new(void *p) { return new std::shared_ptr<Stop>(*(std::shared_ptr<Stop> *)p); }
void stop_delete(void *p) { delete (std::shared_ptr<Stop> *)p; }
binder_status_t stop_call(AIBinder *b, transaction_code_t code, const AParcel *, AParcel *out)
{
	if (about(code, out, 4, CANCEL_HASH)) return STATUS_OK;
	if (stranger()) return denied(out);
	if (code != 1) return STATUS_UNKNOWN_TRANSACTION;
	(*(std::shared_ptr<Stop> *)AIBinder_getUserData(b))->set();
	return fine(out);
}

binder_status_t signal(AParcel *out, std::shared_ptr<Stop> s)
{
	static AIBinder_Class *kind = AIBinder_Class_define(CANCEL, stop_new, stop_delete, stop_call);
	AIBinder *b = AIBinder_new(kind, &s);
	AIBinder_markVintfStability(b);
	fine(out);
	const binder_status_t r = AParcel_writeStrongBinder(out, b);
	AIBinder_decStrong(b);
	return r;
}

bool token(const AParcel *in, int64_t &challenge)	// Of a HardwareAuthToken only this. The rest is for a chip that shares a key with Android's
{
	int32_t there = 0, size = 0;
	return AParcel_readInt32(in, &there) == STATUS_OK && there && AParcel_readInt32(in, &size) == STATUS_OK && size >= 12 && AParcel_readInt64(in, &challenge) == STATUS_OK;
}

// ISession
void session_delete(void *p) { delete (Session *)p; }
binder_status_t session_call(AIBinder *b, transaction_code_t code, const AParcel *in, AParcel *out)
{
	Session &s = *(Session *)AIBinder_getUserData(b);
	int64_t n = 0;
	if (about(code, out, 5, HASH)) return STATUS_OK;
	if (stranger()) return denied(out);
	switch (code) {
	case 1:	// generateChallenge
		while (!n) getrandom(&n, sizeof n, 0);
		Session::asked = n;
		s.to.challenge(n);
		return fine(out);
	case 2:
		if (const binder_status_t r = AParcel_readInt64(in, &n)) return r;
		Session::asked.compare_exchange_strong(n, 0);
		AParcel_setDataPosition(in, AParcel_getDataPosition(in) - 8), AParcel_readInt64(in, &n);
		s.to.revoked(n);
		return fine(out);
	case 3: case 16:	// enroll
		if (!token(in, n)) n = 0;
		return signal(out, s.begin([&s, n](const Stop &t) { s.enrol(t, n); }));
	case 4: case 15:	// authenticate
		return signal(out, s.begin([&s](const Stop &t) { s.look(t, false); }));
	case 5: case 17:	// detectInteraction
		return signal(out, s.begin([&s](const Stop &t) { s.look(t, true); }));
	case 6:
		s.begin([&s](const Stop &t) { s.list(t); });
		return fine(out);
	case 7: {
		int32_t count = 0;
		if (const binder_status_t r = AParcel_readInt32(in, &count)) return r;
		std::vector<int> which;
		for (int32_t i = 0, id; i < count && i < 100 && AParcel_readInt32(in, &id) == STATUS_OK; i++) which.push_back(id);
		s.begin([&s, which](const Stop &t) { s.remove(t, which); });
		return fine(out);
	}
	case 8: s.to.authenticator(0); return fine(out);	// 0: not for the key store
	case 9: s.to.renewed(0); return fine(out);
	case 10:	// resetLockout, after a password
		s.begin([&s](const Stop &t) {
			if (works(t) && !reader::rearm()) return s.to.error(UNABLE);
			s.to.unlocked();
		});
		return fine(out);
	case 11: s.end(); s.to.closed(); return fine(out);
	case 12: case 13: case 14: case 18: case 19: case 20: case 21: case 22: return fine(out);	// For readers under the screen
	default: return STATUS_UNKNOWN_TRANSACTION;
	}
}

// IFingerprint
void part(AParcel *p, const std::function<void()> &write)	// A parcelable begins with its size
{
	AParcel_writeInt32(p, 1);
	const int32_t from = AParcel_getDataPosition(p);
	AParcel_writeInt32(p, 0);
	write();
	const int32_t to = AParcel_getDataPosition(p);
	AParcel_setDataPosition(p, from), AParcel_writeInt32(p, to - from), AParcel_setDataPosition(p, to);
}

void text(AParcel *p, const char *s) { AParcel_writeString(p, s, strlen(s)); }

binder_status_t hal_call(AIBinder *, transaction_code_t code, const AParcel *in, AParcel *out)
{
	if (about(code, out, 5, HASH)) return STATUS_OK;
	if (code == 1) {	// getSensorProps
		fine(out);
		AParcel_writeInt32(out, 1);
		part(out, [out] {
			part(out, [out] {
				AParcel_writeInt32(out, SENSOR), AParcel_writeByte(out, 1), AParcel_writeInt32(out, FINGERS), AParcel_writeInt32(out, 1);
				part(out, [out] { text(out, "touch-id"), text(out, "Apple/Touch ID"), text(out, "1"), text(out, "0"), text(out, "1"); });
			});
			AParcel_writeByte(out, 4);	// In the power button
			AParcel_writeInt32(out, 1);
			part(out, [out] {	// Where Android draws its hint: the upper right corner, above the key
				AParcel_writeInt32(out, 0), AParcel_writeInt32(out, 2440), AParcel_writeInt32(out, 0), AParcel_writeInt32(out, 60);
				text(out, ""), AParcel_writeByte(out, 0), AParcel_writeInt32(out, 0);
			});
			AParcel_writeBool(out, false), AParcel_writeBool(out, false), AParcel_writeBool(out, false), AParcel_writeBool(out, false), AParcel_writeInt32(out, 0);
		});
		return STATUS_OK;
	}
	if (code != 2) return STATUS_UNKNOWN_TRANSACTION;
	if (stranger()) return denied(out);
	int32_t sensor = 0, user = 0;
	AIBinder *cb = nullptr;
	if (AParcel_readInt32(in, &sensor) || AParcel_readInt32(in, &user) || AParcel_readStrongBinder(in, &cb) || !cb) return STATUS_BAD_VALUE;
	static AIBinder_Class *kind = AIBinder_Class_define(SESSION, keep, session_delete, session_call);
	AIBinder *b = AIBinder_new(kind, new Session(user, cb));
	AIBinder_markVintfStability(b);
	fine(out);
	const binder_status_t r = AParcel_writeStrongBinder(out, b);
	AIBinder_decStrong(b);
	return r;
}
}

int main()
{
	char b[400] = {};
	const int fd = open("/vendor/etc/permissions/own-finger.xml", O_RDONLY | O_CLOEXEC);	// init.c puts the full one there
	if (fd >= 0) read(fd, b, sizeof b - 1), close(fd);
	if (!strstr(b, "fingerprint")) return 0;	// Not switched on
	ABinderProcess_setThreadPoolMaxThreadCount(3);
	ABinderProcess_startThreadPool();
	AIBinder *hal = AIBinder_new(AIBinder_Class_define(HAL, keep, leave, hal_call), nullptr);
	AIBinder_markVintfStability(hal);
	if (AServiceManager_addService(hal, "android.hardware.biometrics.fingerprint.IFingerprint/default")) return say("Android did not take the service"), 1;
	const bool good = reader::open();
	{ std::lock_guard g(lock); state = good ? WORKS : FAILED; }
	changed.notify_all();
	if (const int fd = good ? open("/dev/own-touch", O_WRONLY | O_CREAT | O_CLOEXEC, 0600) : -1; fd >= 0) close(fd);	// For mac.c
	__system_property_set("vendor.own.touch", good ? "on" : "failed");
	ABinderProcess_joinThreadPool();
	return 1;
}
