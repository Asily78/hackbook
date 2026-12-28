// SPDX-License-Identifier: GPL-3.0-or-later
// Test only: a finger reader made of a file, for the virtual machine. "echo 1 > /data/local/tmp/finger" puts finger 1 on it
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>
#include "finger.h"

namespace {
constexpr char FILE_[] = "/data/local/tmp/finger", KEPT[] = "/metadata/own-finger-test";
struct Kept : Finger { int which; };
std::vector<Kept> all;
int bad, mode, stage, who;	// mode: 1 a new finger, 2 compare
Finger wanted;
void save() { FILE *f = fopen(KEPT, "w"); if (f) fwrite(all.data(), sizeof(Kept), all.size(), f), fclose(f); }
int touch()
{
	int n = 0;
	FILE *f = fopen(FILE_, "r");
	if (!f) return 0;
	if (fscanf(f, "%d", &n) != 1) n = 0;
	fclose(f), unlink(FILE_);
	return n;
}
}

bool reader::ready() { return true; }
int reader::news() { return -1; }
bool reader::open()
{
	Kept k;
	FILE *f = fopen(KEPT, "r");
	while (f && fread(&k, sizeof k, 1, f) == 1) all.push_back(k);
	if (f) fclose(f);
	sleep(4);
	say("test reader, %zu fingers", all.size());
	return true;
}
bool reader::fingers(std::vector<Finger> &to) { for (const Kept &k : all) to.push_back(k); return true; }
int reader::room() { return 3; }
int reader::enrol(int user, int id)
{
	if (all.size() >= 3) return ENOSPC;
	wanted = {}, wanted.id = id, wanted.user = user, memcpy(wanted.uuid, &id, 4);
	return mode = 1, stage = 0, 0;
}
bool reader::enrolling(sep_bio_enrol_poll &p)
{
	p = {}, p.state = SEP_BIO_STATE_PENDING;
	if (mode != 1) return true;
	if (const int n = touch()) who = n, stage++;
	p.stage = stage, p.progress_percent = stage * 20;
	if (stage) p.state = SEP_BIO_STATE_PROGRESS;
	if (stage >= 5) all.push_back({wanted, who}), save(), p.state = SEP_BIO_STATE_DONE, mode = 0;
	return true;
}
int reader::verify() { return mode = 2, 0; }
bool reader::verifying(sep_bio_verify_poll &p)
{
	p = {}, p.state = SEP_BIO_STATE_PENDING;
	if (bad >= 5) return p.state = SEP_BIO_STATE_FAILED, p.status = SEP_BIO_STATUS_LOCKOUT, true;
	const int n = touch();
	if (!n) return true;
	p.state = SEP_BIO_STATE_DONE, bad++;
	for (const Kept &k : all) if (k.which == n) p.result = SEP_BIO_MATCH, memcpy(p.uuid, k.uuid, sizeof p.uuid), bad = 0;
	return true;
}
void reader::cancel() { mode = 0; }
bool reader::remove(const Finger &f)
{
	std::erase_if(all, [&](const Kept &k) { return !memcmp(k.uuid, f.uuid, sizeof f.uuid); });
	return save(), true;
}
bool reader::rearm() { return bad = 0, true; }
