// SPDX-License-Identifier: GPL-3.0-or-later
// Loaded into Android's audio service (own.rc). It reads a block from the microphones, puts it in a pipe and then waits
// 1.15 times as long as the block lasts. So it comes too late for every eighth block, and that part is silent. The
// microphones already set the pace, there is nothing more to wait for: these threads only rest a moment.
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

__attribute__((visibility("default"))) int nanosleep(const struct timespec *t, struct timespec *left)
{
	char name[16] = "";
	struct timespec rest = {0, 2000000};
	prctl(PR_GET_NAME, name);
	if (name[0] == 'i' && name[1] == 'n' && name[2] == '_' && (t->tv_sec || t->tv_nsec > rest.tv_nsec))
		t = &rest;
	return syscall(__NR_nanosleep, t, left) ? -1 : 0;
}
