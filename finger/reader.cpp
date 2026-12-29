// SPDX-License-Identifier: GPL-3.0-or-later
// Touch ID: the enclave takes the picture, compares it and keeps the fingers. Only a number and the answer come out.
// The label of a finger holds Android's number and user, so there is no second list that could disagree
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#include "finger.h"

namespace {
constexpr char FOLDER[] = "/metadata/own-finger", TRIES[] = "/metadata/own-finger/tries";
int bio = -1;

bool put(const char *path, const char *text)
{
	const int fd = ::open(path, O_WRONLY | O_CLOEXEC);
	const bool done = fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text);
	const int e = errno;
	if (fd >= 0) close(fd);
	errno = e;
	return done;
}

bool device(char *path, size_t size)	// The enclave's own folder
{
	DIR *d = opendir("/sys/bus/platform/devices");
	bool found = false;
	while (dirent *e = d ? readdir(d) : nullptr) {
		const size_t n = strlen(e->d_name);
		if (n < 4 || strcmp(e->d_name + n - 4, ".sep")) continue;
		snprintf(path, size, "/sys/bus/platform/devices/%s/complete_attach", e->d_name);
		if ((found = !access(path, F_OK))) break;
	}
	if (d) closedir(d);
	return found;
}

int tries()
{
	char c = '0';
	const int fd = ::open(TRIES, O_RDONLY | O_CLOEXEC);
	if (fd >= 0) read(fd, &c, 1), close(fd);
	return c - '0';
}

void tries(int n)	// On the disk before anything can stop the Mac
{
	const char c = '0' + n;
	const int fd = ::open(TRIES, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0) return;
	write(fd, &c, 1), fsync(fd), close(fd);
	const int dir = ::open(FOLDER, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dir >= 0) fsync(dir), close(dir);
}

void name(__u8 *label, int user, int id, int finger)	// The driver wants this form
{
	const time_t now = time(nullptr);
	tm t{};
	localtime_r(&now, &t);
	snprintf((char *)label, SEP_BIO_LABEL_LEN, "FP1-%04d%02d%02d-%c-%08x-%d", (t.tm_year + 1900) % 10000, t.tm_mon + 1, t.tm_mday, "123456789A"[finger - 1], id, user);
}

bool read_name(const __u8 *label, Finger &f, int &finger)
{
	char s[SEP_BIO_LABEL_LEN + 1] = {}, which = 0;
	unsigned id = 0;
	memcpy(s, label, SEP_BIO_LABEL_LEN);
	if (sscanf(s, "FP1-%*8c-%c-%8x-%d", &which, &id, &f.user) != 3 || !id || id > INT32_MAX) return false;
	f.id = (int)id;
	finger = which == 'A' ? 10 : which - '0';
	return finger > 0 && finger < 11;
}

bool list(std::vector<Finger> &to, bool *taken)
{
	sep_bio_list l{};
	int r;
	for (int i = 0; (r = ioctl(bio, SEP_BIO_LIST, &l)) && (errno == EAGAIN || errno == EBUSY) && i < 20; i++) usleep(100000);
	if (r) return say("list: %s", strerror(errno)), false;
	for (__u32 i = 0; i < l.count && i < SEP_BIO_MAX_IDENTITIES; i++) {
		Finger f{};
		int finger;
		memcpy(f.uuid, l.id[i].uuid, sizeof f.uuid);
		if (!read_name(l.id[i].label, f, finger)) continue;
		if (taken) taken[finger] = true;
		to.push_back(f);
	}
	return true;
}
}

static bool writes()
{
	char c = 0;
	const int fd = ::open("/sys/module/apple_sep/parameters/shared_writes", O_RDONLY | O_CLOEXEC);
	if (fd >= 0) read(fd, &c, 1), close(fd);
	return c == 'Y';
}

bool reader::ready() { return bio >= 0; }
int reader::news() { return bio; }
bool reader::fingers(std::vector<Finger> &to) { return ready() && list(to, nullptr); }

bool reader::open()
{
	char at[300];
	mkdir(FOLDER, 0700);
	if (tries() >= 2) return say("left out, it stopped the Mac before"), false;
	for (int i = 0; !device(at, sizeof at); i++) {	// init.c loads the driver
		if (i == 180) return say("no Secure Enclave"), false;
		sleep(1);
	}
	tries(tries() + 1);
	bool done = false;
	if (!writes()) say("this start is without writing, the next one is with it");	// init.c decides it when it loads the driver
	else for (int i = 0; i < 10 && !(done = put(at, "1")); i++) {
		say("the enclave is not ready yet: %s", strerror(errno));
		sleep(3);
	}
	for (int i = 0; done && bio < 0 && i < 60; i++, usleep(500000))
		bio = ::open("/dev/sep-bio", O_RDWR | O_CLOEXEC);
	sep_bio_info info{};
	if (bio >= 0 && (ioctl(bio, SEP_BIO_GET_INFO, &info) || info.version < SEP_BIO_IFACE_VERSION || !info.sensor_present)) {
		say("no sensor, version %u", info.version);
		close(bio), bio = -1;
	}
	tries(0);	// Still running, whatever it said
	if (bio >= 0) say("ready, %u of %u fingers", info.enrolled, info.capacity);
	return ready();
}

int reader::room()
{
	sep_bio_info info{};
	return ready() && !ioctl(bio, SEP_BIO_GET_INFO, &info) ? (int)info.capacity : 0;
}

int reader::enrol(int user, int id)
{
	sep_bio_info info{};
	sep_bio_enrol_start s{};
	std::vector<Finger> all;
	bool taken[11] = {};
	if (!list(all, taken) || ioctl(bio, SEP_BIO_GET_INFO, &info)) return errno ? errno : EIO;
	s.account_uid = 1000;	// Android has no accounts of this kind. One number for all, whose key bag never exists
	for (s.finger = 1; s.finger < 10 && taken[s.finger]; s.finger++);
	name(s.label, user, id, s.finger);
	if ((info.reserved[0] & SEP_BIO_INFO_LIVE_COUNT_VALID) && !info.reserved[1] && !info.enrolled && ioctl(bio, SEP_BIO_PREPARE_ENROL, &s))
		return say("first finger: %s", strerror(errno)), errno;
	return ioctl(bio, SEP_BIO_ENROL_START, &s) ? errno : 0;
}

bool reader::enrolling(sep_bio_enrol_poll &p) { return !ioctl(bio, SEP_BIO_ENROL_POLL, &p); }

int reader::verify()
{
	sep_bio_verify_start s{};
	if (getrandom(s.nonce, sizeof s.nonce, 0) != sizeof s.nonce) return EIO;
	return ioctl(bio, SEP_BIO_VERIFY_START, &s) ? errno : 0;
}

bool reader::verifying(sep_bio_verify_poll &p) { return !ioctl(bio, SEP_BIO_VERIFY_POLL, &p); }
void reader::cancel() { ioctl(bio, SEP_BIO_CANCEL); }

bool reader::remove(const Finger &f)
{
	sep_bio_delete d{};
	memcpy(d.uuid, f.uuid, sizeof d.uuid);
	return !ioctl(bio, SEP_BIO_DELETE, &d);
}

bool reader::rearm()
{
	const int fd = ::open("/dev/sep-bio-rearm", O_RDWR | O_CLOEXEC);
	sep_bio_lockout l{};
	bool done = fd >= 0 && !ioctl(fd, SEP_BIO_LOCKOUT_STATE, &l);
	if (done && (l.locked || (l.flags & SEP_BIO_LOCKOUT_FLAG_EVERY_PASSWORD))) {
		static sep_bio_rearm r{.secret_len = 1, .flags = 0, .secret = {}};	// Android has checked the password and keeps it to itself. The driver asks for one, but does not use it
		done = !ioctl(fd, SEP_BIO_REARM, &r);
	}
	if (!done) say("after the password: %s", strerror(errno));
	if (fd >= 0) close(fd);
	return done;
}
