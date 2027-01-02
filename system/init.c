// SPDX-License-Identifier: GPL-3.0-or-later
/* First program of the kernel. It loads the drivers, finds the system files on the FAT partition and starts Android.
 * The FAT partition is only ever mounted read-only. A writable file is reached through the sectors it already owns,
 * so nothing in the file table changes. The user's files are on a partition of their own. */
#include <linux/dm-ioctl.h>
#include <linux/loop.h>
#include <linux/netlink.h>

#include "sha.h"
#define FOLDER "/fat/hackbook/"
#define MAX 700

static void say(const char *a, const char *b)
{
	static char line[600];
	int n = snprintf(line, sizeof line, "<4>hackbook: %s%s\n", a, b), fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd >= 0) {
		write(fd, line, n < (int)sizeof line ? n : (int)sizeof line - 1);
		close(fd);
	}
}

static void stop(const char *a, const char *b)
{
	say("STOPPED: ", a);
	say("  ", b);
	for (;;)
		sleep(60);
}

static char *slurp(const char *path, size_t *size)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	size_t have = 0, room = 65536;
	if (fd < 0)
		return NULL;
	char *p = malloc(room);
	for (;;) {
		ssize_t n = read(fd, p + have, room - have - 1);
		if (n <= 0)
			break;
		have += n;
		if (room - have < 4096)
			p = realloc(p, room *= 2);
	}
	close(fd);
	p[have] = 0;
	if (size)
		*size = have;
	return p;
}

static int match(const char *p, const char *s)
{
	for (; *p; p++, s++) {
		if (*p == '*') {
			while (*p == '*')
				p++;
			if (!*p)
				return 1;
			for (; *s; s++)
				if (match(p, s))
					return 1;
			return 0;
		}
		if (*p == '[') {
			int ok = 0;
			for (p++; *p && *p != ']'; p++) {
				if (p[1] == '-' && p[2] && p[2] != ']') {
					ok |= *s >= p[0] && *s <= p[2];
					p += 2;
				} else
					ok |= *s == *p;
			}
			if (!ok || !*s)
				return 0;
		} else if (*p != '?' ? *p != *s : !*s)
			return 0;
	}
	return !*s;
}

/* The loop that Android plays into comes after the two sound cards of the Mac */
#ifdef FAKE
#define LOOP "index=0,1,2 enable=1,1,1 id=Mic,Jack,Loopback"
#else
#define LOOP "index=2"
#endif

/* mods/order: name, the drivers it needs (always earlier lines), and the hardware names it serves */
static struct { char *name, *needs, *alias; int state; } mod[MAX];
static int mods;

static void table(void)
{
	char *p = slurp("/mods/order", NULL);
	while (p && *p && mods < MAX) {
		char *end = strchr(p, '\n');
		if (!end)
			break;
		*end = 0;
		char *a = strchr(p, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
		if (!b)
			break;
		*a = *b = 0;
		mod[mods].name = p, mod[mods].needs = a + 1, mod[mods++].alias = b + 1;
		p = end + 1;
	}
}

static int named(const char *name)
{
	for (int i = 0; i < mods; i++)
		if (!strcmp(mod[i].name, name))
			return i;
	return -1;
}

static int writes;	/* Touch ID is on, so the enclave may write to its store. Only said here, when the driver is loaded */
static int trying;	/* A group is loaded now, so what its drivers need comes along, whatever group that is in */

static void load(int i)
{
	char path[200], *n = mod[i].needs;
	if (mod[i].state)
		return;
	mod[i].state = 1;
	while (*n) {
		int k = atoi(n);
		if (k >= 0 && k < mods) {
			if (trying && mod[k].state == 2)
				mod[k].state = 0;
			load(k);
		}
		n = strchr(n, ' ');
		if (!n)
			break;
		n++;
	}
	snprintf(path, sizeof path, "/mods/%s.ko", mod[i].name);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	const char *how = !strcmp(mod[i].name, "drm_aurora") ? "g13_g14_support=1" :	/* M1 and M2. It has no meaning for the others */
		!strcmp(mod[i].name, "test_power") ? "ac_online=on usb_online=off battery_status=full battery_capacity=100" :
		!strcmp(mod[i].name, "snd_aloop") ? LOOP :
		!strcmp(mod[i].name, "apple_sep") ? writes ? "keystore_only=1 sensor_check=1 shared_writes=1" : "keystore_only=1 sensor_check=1" : "";	/* Connects the sensor, reads no finger yet */
	long r = fd < 0 ? -1 : syscall(__NR_finit_module, fd, how, 0);
	if (fd >= 0)
		close(fd);
	if (r < 0 && errno != EEXIST)	/* Another group may have brought it */
		say("driver did not load: ", mod[i].name);
}

static int serve(char *name)
{
	int found = 0;
	char *nl = strchr(name, '\n');
	if (nl)
		*nl = 0;
	for (int i = 0; i < mods; i++) {
		if (mod[i].state)
			continue;
		for (char *a = mod[i].alias; *a;) {
			char *sp = strchr(a, ' ');
			if (sp)
				*sp = 0;
			int hit = match(a, name);
			if (sp)
				*sp = ' ';
			if (hit) {
				load(i);
				found = 1;
				break;
			}
			if (!sp)
				break;
			a = sp + 1;
		}
	}
	return found;
}

struct entry { unsigned long ino, off; unsigned short len; unsigned char type; char name[]; };

static int walk(const char *dir, int depth)
{
	char path[512], *b;
	int found = 0, fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	long n;
	if (fd < 0)
		return 0;
	b = malloc(8192);
	while ((n = syscall(__NR_getdents64, fd, b, 8192)) > 0)
		for (long i = 0; i < n; i += ((struct entry *)(b + i))->len) {
			struct entry *e = (void *)(b + i);
			if (e->name[0] == '.')
				continue;
			snprintf(path, sizeof path, "%s/%s", dir, e->name);
			if (e->type == 4 && depth < 24)
				found |= walk(path, depth + 1);
			else if (!strcmp(e->name, "modalias")) {
				char *s = slurp(path, NULL);
				if (s && *s)
					found |= serve(s);
				free(s);
			}
		}
	free(b);
	close(fd);
	return found;
}

static void drivers(void)
{
	char *must = slurp("/mods/always", NULL);
	for (int i = 0; must && i < mods; i++) {
		size_t n = strlen(mod[i].name);
		for (char *p = must; (p = strstr(p, mod[i].name)); p += n)
			if ((p == must || p[-1] == '\n') && (p[n] == '\n' || !p[n]))
				load(i);
	}
	for (int i = 0; i < 12 && walk("/sys/devices", 0); i++)
		usleep(100000);
}

/* Android's setup does not go on without a battery. This one stands in only when the real one did not come up */
static void battery(void)
{
	for (int tries = 0; tries < 30; tries++, usleep(100000)) {
		char b[2048], path[600];
		int fd = open("/sys/class/power_supply", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		long n = fd < 0 ? 0 : syscall(__NR_getdents64, fd, b, sizeof b);
		if (fd >= 0)
			close(fd);
		for (long i = 0; i < n; i += ((struct entry *)(b + i))->len) {
			struct entry *e = (void *)(b + i);
			snprintf(path, sizeof path, "/sys/class/power_supply/%s/type", e->name);
			char *s = e->name[0] == '.' ? NULL : slurp(path, NULL);
			int yes = s && !strncmp(s, "Battery", 7);
			free(s);
			if (yes)
				return say("battery: ", e->name);
		}
	}
	say("battery: not readable, shown as full", "");
	int i = named("test_power");
	if (i >= 0)
		load(i);
}

/* Drivers that have not been tried on this Mac yet, one after the other when Android is up. mods/try: group, its drivers.
 * What is being loaded is on the disk before it happens. A group that stopped the Mac twice is left out from then on. */
static struct { char *name, *list; int fails, good, radio; } group[16];	/* good: it ran before. radio: 1 and has a device, 2 and has none, 0 not known */
static int groups;
static unsigned stamp = 2166136261u;	/* Other drivers, other trials */

static void trials(void)
{
	char *p = slurp("/mods/try", NULL), *order = slurp("/mods/order", NULL);
	for (char *c = p; c && *c; c++)
		stamp = (stamp ^ (unsigned char)*c) * 16777619u;
	for (char *c = order; c && *c; c++)
		stamp = (stamp ^ (unsigned char)*c) * 16777619u;
	free(order);
	while (p && *p && groups < 16) {
		char *end = strchr(p, '\n'), *sp = strchr(p, ' ');
		if (!end || !sp || sp > end)
			break;
		*end = *sp = 0;
		group[groups].name = p, group[groups++].list = sp + 1;
		for (char *a = sp + 1, *n; a; a = n) {
			if ((n = strchr(a, ' ')))
				*n = 0;
			int i = named(a);
			if (i >= 0)
				mod[i].state = 2;	/* Not when its device shows up */
			if (n)
				*n++ = ' ';
		}
		p = end + 1;
	}
}

/* The first display driver never got to the panel here. An answer from then says nothing about this one */
static const char *kept(int i)
{
	return strcmp(group[i].name, "display") ? group[i].name : "display-2";
}

static int called(const char *name)
{
	for (int i = 0; i < groups; i++)
		if (!strcmp(group[i].name, name))
			return i;
	return -1;
}

/* fails of a group that never ran before: 2 and it is left out. One that did run is loaded early, and only a start that brings
 * Android up counts as a good one: a driver that stops the Mac some seconds later is found that way, too. After two bad starts (2)
 * it is tried alone when Android is up (3). If that went well, it gets one more early start (4). When that is bad again (5), it is
 * loaded late from then on (6 while it loads). */
static int out(int i)
{
	return group[i].good ? group[i].fails == 3 || group[i].fails > 5 : group[i].fails > 1;
}

static int soon(int i)
{
	return group[i].good ? group[i].fails < 2 || group[i].fails == 4 : !group[i].fails && !strcmp(group[i].name, "graphics");	/* The GPU also at the very first start, so that the desktop has it at once */
}

/* The Secure Enclave is left alone until somebody wants Touch ID. Deep sleep needs its driver as well and asks for it, see enclave() */
static int wanted(int i)
{
	return strcmp(group[i].name, "fingerprint") || group[i].radio == 1;
}

static int switching;	/* This process brings the answer for Touch ID */
static void keep(int fd)
{
	static char b[4096];
	int n = 0;
	lseek(fd, 0, SEEK_SET);
	if (read(fd, b, sizeof b) != sizeof b)
		return;
	/* The switch of Touch ID can be pressed while the trials still run. Only the switch itself changes it */
	int touch = called("fingerprint");
	b[2047] = 0;
	char *at = switching || touch < 0 ? NULL : strstr(b, "\nfingerprint ");
	if (at && strlen(at) >= 18)
		group[touch].radio = at[17] == '1';
	memset(b, 0, 2048);	/* The name of the file is behind it */
	n = snprintf(b, 2000, "drivers %x\n", stamp);
	for (int i = 0; i < groups; i++)
		n += snprintf(b + n, 2000 - n, "%s %d %d %d\n", kept(i), group[i].fails, group[i].good, group[i].radio);
	lseek(fd, 0, SEEK_SET);
	write(fd, b, sizeof b);
	fsync(fd);
}

static int recall(const char *node)
{
	static char b[4096];
	char want[40];
	int fd = open(node, O_RDWR | O_CLOEXEC);
	if (fd < 0 || read(fd, b, sizeof b) != sizeof b)
		return say("no room to remember trials", ""), -1;
	b[2047] = 0;
	snprintf(want, sizeof want, "drivers %x\n", stamp);
	int same = !strncmp(b, want, strlen(want));	/* After an update what ran stays, and what failed gets another try */
	for (int i = 0; i < groups && !strncmp(b, "drivers ", 8); i++) {
		char line[40];
		snprintf(line, sizeof line, "\n%s ", kept(i));
		char *at = strstr(b, line);
		if (at && strlen(at += strlen(line)) >= 5)
			group[i].fails = at[0] - '0', group[i].good = at[2] == '1', group[i].radio = at[4] - '0';
		if (at && !same)
			group[i].fails = 0, group[i].radio = group[i].radio == 1;
	}
	return fd;
}

/* The display driver takes the picture over from the start firmware. Only a person can see whether it is there: somebody who
 * gets through Google's setup, or who says so in My Mac, see own-setup.sh. That is kept in "radio". Until then it has two
 * starts, before Android draws, and then stays out. */
static int screen(int i)
{
	return !strcmp(group[i].name, "display");
}

/* The monitors on the USB-C ports are part of the display driver, so they wait for the same question. After one bad start
 * with them the display driver goes on alone. */
static int monitors;

/* The radios that are not Apple's own one. Their drivers stay out on every other Mac */
static int broadcom(void)
{
	static int known = -1;
	char b[2048], path[600];
	int fd = known < 0 ? open("/sys/bus/pci/devices", O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
	long n = fd < 0 ? 0 : syscall(__NR_getdents64, fd, b, sizeof b);
	if (fd < 0)
		return known > 0;
	close(fd);
	known = 0;
	for (long i = 0; i < n; i += ((struct entry *)(b + i))->len) {
		snprintf(path, sizeof path, "/sys/bus/pci/devices/%s/vendor", ((struct entry *)(b + i))->name);
		char *s = ((struct entry *)(b + i))->name[0] == '.' ? NULL : slurp(path, NULL);
		known |= s && !strncmp(s, "0x14e4", 6);
		free(s);
	}
	return known;
}

/* M5 Pro and M5 Max have the same radio as the M5 behind another bridge, and drivers of their own for it. Both pairs ask for the same numbers.
 * M1, M2 and M3 send their sound another way than what came after them */
static int ours(const char *name)
{
	static const char *const early[] = {"apple,t8103", "apple,t8112", "apple,t8122", "apple,t600", "apple,t602", "apple,t603"};
	static int big = -1, old, late;
	if (big < 0) {
		size_t n = 0;
		char *s = slurp("/proc/device-tree/compatible", &n);
		big = 0;
		for (size_t i = 0; s && i < n; i += strlen(s + i) + 1)
			for (size_t k = 0; k < sizeof early / sizeof *early; k++)
				old |= !strncmp(s + i, early[k], strlen(early[k]));
		for (size_t i = 0; s && i < n; i += strlen(s + i) + 1)
			big |= !strcmp(s + i, "apple,t6050"), late |= !strcmp(s + i, "apple,t6050") || !strcmp(s + i, "apple,t8142") || !strcmp(s + i, "apple,t8152");
		free(s);
	}
	if (!strncmp(name, "brcm", 4) || !strcmp(name, "hci_bcm4377"))
		return broadcom();
	if (strstr(name, "centauri"))
		return !strstr(name, "_t6050") == !big;
	if (!strcmp(name, "snd_soc_apple_mca") || !strncmp(name, "snd_soc_cs42l", 13) && strcmp(name, "snd_soc_cs42l84") || !strcmp(name, "snd_soc_tas2770"))
		return old;
	if (!strcmp(name, "snd_soc_aop") || !strcmp(name, "snd_soc_t8152_aop_audio"))	/* The microphones */
		return !strcmp(name, "snd_soc_aop") == !late;
	return 1;
}

static void load_group(int i)
{
	writes = !strcmp(group[i].name, "fingerprint") && group[i].radio == 1;
	for (char *a = group[i].list, *n; a && *a; a = n) {
		if ((n = strchr(a, ' ')))
			*n++ = 0;
		int m = named(a);
		if (m >= 0 && ours(a))
			mod[m].state = 0, trying = 1, load(m), trying = 0;
	}
	group[i].list = "";
}

/* Until this has run, the ports wait: either for the display driver, or for the word that there is none for them */
static void ports(const char *node)
{
	int fd = recall(node), d = called("display"), m = called("monitors");
	monitors = fd >= 0 && d >= 0 && m >= 0 && group[d].good && group[d].radio == 1 && group[d].fails < 2 && group[m].good && !group[m].fails;
	if (monitors) {
		group[m].fails = 1;
		keep(fd);
		load_group(m);
		say("monitors: ", group[m].radio ? "loaded" : "loaded, waits for an answer");
	} else if ((m = named("own_monitors")) >= 0)
		load(m);
	close(fd);
}

static void answer(const char *node, char c)
{
	if (c > '7') {	/* Touch ID on or off, from the next start */
		int fd = recall(node), i = called("fingerprint"), on = c == '8';
		if (fd >= 0 && i >= 0 && group[i].radio != on) {
			group[i].radio = on, switching = 1;
			keep(fd);
			say("Touch ID from the next start: ", on ? "on" : "off");
		}
		close(fd);
		return;
	}
	int fd = recall(node), i = called(c > '4' ? "monitors" : "display");
	if (c > '4')
		c -= 3;
	if (fd >= 0 && i >= 0) {
		group[i].good = c != '4';
		group[i].radio = c == '2';
		group[i].fails = c != '4' ? 0 : screen(i) ? 2 : 1;
		keep(fd);
		say(group[i].name, c == '2' ? ": stays" : c == '3' ? ": at the next start" : ": stays out from the next start");
	}
	close(fd);
}

/* early: only what ran at an earlier start and the GPU, before Android asks for it */
static void trial(const char *node, int early)
{
	static int done;
	int fd = done ? -1 : recall(node);
	if (fd < 0)
		return;
	for (int i = 0; !early && i < groups; i++)
		if (!screen(i) && strcmp(group[i].name, "monitors") && !*group[i].list) {	/* Android is up with what was loaded early */
			group[i].fails = 0, group[i].good = 1;
			keep(fd);
			say("still running after: ", group[i].name);
		}
	for (int k = 0; k < groups; k++) {
		int i = early ? groups - 1 - k : k;	/* The GPU is the last to be tried, and the first that Android waits for */
		if (!strcmp(group[i].name, "monitors")) {
			if (!early && monitors && group[i].radio)
				group[i].fails = 0, keep(fd);
			continue;
		}
		if (!wanted(i) || (early && !screen(i) && !soon(i)))
			continue;
		if (!early && screen(i)) {
			int fails = group[i].fails;
			if (group[i].radio)	/* Android has started with it, or without it after two bad starts */
				group[i].fails = fails > 1 && *group[i].list ? fails : 0;
			keep(fd);
			continue;
		}
		if (screen(i) ? group[i].fails >= 2 : out(i)) {
			say("left out, it stopped the Mac before: ", group[i].name);
			continue;
		}
		if (!*group[i].list)
			continue;
		group[i].fails++;
		keep(fd);
		say(early ? "loading: " : "trying: ", group[i].name);
		load_group(i);
		if (screen(i)) {
			say("display: ", group[i].radio ? "loaded" : "loaded, waits for an answer");
			continue;
		}
		if (early) {	/* It counts as a bad start until Android is up */
			sleep(1);
			continue;
		}
		sleep(5);
		group[i].fails = group[i].fails == 3 && group[i].good ? 4 : group[i].fails == 6 ? 5 : 0, group[i].good = 1;
		keep(fd);
		say("still running after: ", group[i].name);
	}
	/* The controller needs some seconds, so only a start that Android has finished tells whether there is one */
	for (int i = 0; !early && i < groups; i++) {
		struct stat st;
		if (strcmp(group[i].name, "bluetooth") || *group[i].list)
			continue;
		group[i].radio = 2;
		for (int t = 0; t < 20 && group[i].radio == 2; t++)
			if (stat("/sys/class/bluetooth/hci0", &st))
				usleep(500000);
			else
				group[i].radio = 1;
		keep(fd);
		say("Bluetooth controller: ", group[i].radio == 1 ? "there" : "missing");
	}
	done = !early;
	close(fd);
	if (early)
		say("early drivers done", "");
}

/* own-sleep.sh, before a deep sleep. The driver only reads then, see load() */
static void enclave(const char *node)
{
	int fd = recall(node), i = called("fingerprint");
	if (fd >= 0 && i >= 0 && *group[i].list) {
		if (out(i))
			say("left out, it stopped the Mac before: ", group[i].name);
		else {
			int before = group[i].fails;
			group[i].fails++;
			keep(fd);
			load_group(i);
			sleep(5);
			group[i].fails = before > 1 ? before : 0, group[i].good = 1;
			keep(fd);
			say("the Secure Enclave is there for deep sleep", "");
		}
	}
	close(fd);
}

/* Trackpad, keyboard and everything that is plugged in later: the kernel tells of each new device */
static void later(const char *node)
{
	static char b[16384];
	struct sockaddr_nl a = {.nl_family = 16, .nl_groups = 1};
	int big = 1 << 20, fd;
	if (fork())
		return;
	setsid();
	syscall(__NR_unshare, 0x20000);	/* Its own view: the first files stay in place for it */
	fd = syscall(__NR_socket, 16, 2, NETLINK_KOBJECT_UEVENT);
	syscall(__NR_setsockopt, fd, 1, 33, &big, sizeof big);
	if (fd < 0 || syscall(__NR_bind, fd, &a, sizeof a) < 0) {
		say("no news of later devices", "");
		_exit(1);
	}
	ports(node);
	for (int i = 0; i < 12 && walk("/sys/devices", 0); i++)
		usleep(100000);
	sleep(2);	/* The files for the devices are there with Android's disk */
	trial(node, 1);
	for (;;) {
		ssize_t n = read(fd, b, sizeof b - 1);
		if (n < 0 && errno == ENOBUFS)
			walk("/sys/devices", 0);	/* Some news were lost */
		if (n < 0)
			continue;
		b[n] = 0;
		for (char *t = b; t < b + n; t += strlen(t) + 1)
			if (!strncmp(t, "MODALIAS=", 9))
				serve(t + 9);
			else if (!strcmp(t, "SYNTH_ARG_HACKBOOK=1"))	/* own-setup.sh: Android has started */
				trial(node, 0);
			else if (!strcmp(t, "SYNTH_ARG_HACKBOOK=0"))
				enclave(node);
			else if (!strncmp(t, "SYNTH_ARG_HACKBOOK=", 19) && t[19] > '1' && t[19] <= '9')	/* My Mac */
				answer(node, t[19]);
	}
}

static int control;

static struct dm_ioctl *order(int cmd, void *b, size_t size, const char *name, unsigned flags)
{
	struct dm_ioctl *d = b;
	d->version[0] = 4;
	d->data_size = size;
	d->data_start = sizeof *d;
	d->flags = flags;
	strlcpy(d->name, name, sizeof d->name);
	return ioctl(control, cmd, d) < 0 ? NULL : d;
}

struct part { char disk[64]; int count; struct { unsigned long at, sectors; } run[4000]; unsigned long sectors; };

/* The sectors of a file, in order */
static int runs(struct part *p, const char *path)
{
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC), bs = 0;
	if (fd < 0 || fstat(fd, &st) || ioctl(fd, FIGETBSZ, &bs) < 0 || bs < 512)
		return fd < 0 ? 0 : -1;
	for (unsigned long i = 0, n = st.st_size / bs; i < n; i++) {
		unsigned b = i;
		if (ioctl(fd, FIBMAP, &b) < 0 || !b)
			return close(fd), -1;
		unsigned long at = (unsigned long)b * (bs / 512);
		if (p->count && p->run[p->count - 1].at + p->run[p->count - 1].sectors == at)
			p->run[p->count - 1].sectors += bs / 512;
		else {
			if (p->count == 4000)
				return close(fd), -1;
			p->run[p->count].at = at;
			p->run[p->count++].sectors = bs / 512;
		}
		p->sectors += bs / 512;
	}
	close(fd);
	return 1;
}

static int device(struct part *p, const char *name, int writable, char *node)
{
	size_t one = sizeof(struct dm_target_spec) + 96, size = sizeof(struct dm_ioctl) + p->count * one;
	char *b = calloc(1, size + 4096);
	unsigned long at = 0;
	struct dm_ioctl *d = order(DM_DEV_CREATE, b, 4096, name, 0);
	if (!d)
		return 0;
	unsigned long long dev = d->dev;
	memset(b, 0, size + 4096);
	for (int i = 0; i < p->count; i++) {
		struct dm_target_spec *t = (void *)(b + sizeof *d + i * one);
		t->sector_start = at;
		t->length = p->run[i].sectors;
		t->next = one;
		strlcpy(t->target_type, "linear", sizeof t->target_type);
		snprintf((char *)(t + 1), 96, "%s %lu", p->disk, p->run[i].at);
		at += p->run[i].sectors;
	}
	((struct dm_ioctl *)b)->target_count = p->count;
	if (!order(DM_TABLE_LOAD, b, size, name, writable ? 0 : DM_READONLY_FLAG))
		return 0;
	memset(b, 0, 4096);
	if (!order(DM_DEV_SUSPEND, b, 4096, name, writable ? 0 : DM_READONLY_FLAG))
		return 0;
	free(b);
	snprintf(node, 40, "/dev/dm-%u", (unsigned)((dev & 0xff) | ((dev >> 12) & 0xfff00)));
	return 1;
}

static struct { const char *name; int write, whole; struct part p; char node[40]; } file[] = {
	{"system"}, {"vendor"}, {"product"}, {"system_ext"}, {"changes"}, {"userdata", 1, 1}, {"metadata", 1}, {"misc", 1}, {"journal", 1},
	{"update-a", 1}, {"update-b", 1},	/* May be missing: Setup makes them, see update() */
};
#define FILES (int)(sizeof file / sizeof *file)
#define JOURNAL (FILES - 3)
#define OPTIONAL(i) ((i) > JOURNAL)

static int partition(const char *disk)
{
	char path[128];
	if (mount(disk, "/fat", "vfat", MS_RDONLY | MS_NOATIME, "iocharset=utf8"))
		return 0;
	int fd = open(FOLDER "system.img", O_RDONLY);
	if (fd < 0)
		return umount2("/fat", 0), 0;
	close(fd);
	for (int i = 0; i < FILES; i++) {
		int r = 0;
		if (file[i].whole)
			continue;
		strlcpy(file[i].p.disk, disk, sizeof file[i].p.disk);
		snprintf(path, sizeof path, FOLDER "%s.img", file[i].name);
		r = runs(&file[i].p, path);
		for (int k = 1; r > 0 && k < 9; k++) {	/* A FAT file ends at 4 GB, a longer one goes on in name-1.img */
			snprintf(path, sizeof path, FOLDER "%s-%d.img", file[i].name, k);
			int more = runs(&file[i].p, path);
			if (more < 0)
				r = -1;
			if (more <= 0)
				break;
		}
		if (!r && OPTIONAL(i))
			continue;
		if (r <= 0)
			stop("a system file is missing or damaged: ", file[i].name);
	}
	if (umount2("/fat", 0))
		stop("the partition did not close", disk);
	return 1;
}

/* The user's files have a partition of their own. Setup writes its unique ID into the start words, and only that one is used */
static void data(struct part *p)
{
	char want[80] = "PARTUUID=", *words = slurp("/proc/cmdline", NULL), *at = words ? strstr(words, "own.data=") : NULL;
	if (!at || strlen(at) < 45)
		stop("the start words name no data partition", "");
	for (int i = 0; i < 36; i++)	/* The kernel writes it in small letters */
		want[9 + i] = at[9 + i] >= 'A' && at[9 + i] <= 'F' ? at[9 + i] + 32 : at[9 + i];
	want[45] = 0;
	DIR *d = opendir("/sys/class/block");
	struct dirent e, *r;
	while (d && !readdir_r(d, &e, &r) && r) {
		char path[320];
		if (e.d_name[0] == '.')
			continue;
		snprintf(path, sizeof path, "/sys/class/block/%s/uevent", e.d_name);
		char *s = slurp(path, NULL), *hit = s ? strstr(s, want) : NULL;
		if (!hit || (hit[45] && hit[45] != '\n') || p->count) {
			if (hit && p->count)
				stop("two partitions have the same ID", "");
			free(s);
			continue;
		}
		free(s);
		snprintf(path, sizeof path, "/sys/class/block/%s/size", e.d_name);
		s = slurp(path, NULL);
		snprintf(p->disk, sizeof p->disk, "/dev/%.50s", e.d_name);
		p->run[0].sectors = p->sectors = s ? strtoul(s, NULL, 10) & ~7ul : 0;
		p->count = 1;
		free(s);
	}
	if (d)
		closedir(d);
	free(words);
	if (!p->count || p->sectors < 1 << 20)
		stop("the data partition was not found", want);
	say("your files are on ", p->disk);
}

static void find(void)
{
	for (int tries = 0; tries < 120; tries++) {
		DIR *d = opendir("/sys/class/block");
		struct dirent e, *r;
		while (d && !readdir_r(d, &e, &r) && r) {
			char dev[80];
			if (e.d_name[0] == '.' || !strncmp(e.d_name, "loop", 4) || !strncmp(e.d_name, "ram", 3) || !strncmp(e.d_name, "zram", 4) || !strncmp(e.d_name, "dm-", 3))
				continue;
			snprintf(dev, sizeof dev, "/dev/%s", e.d_name);
			if (partition(dev)) {
				say("system files found on ", dev);
				closedir(d);
				return;
			}
		}
		if (d)
			closedir(d);
		if (tries == 20)
			say("still looking for the disk", "");
		walk("/sys/devices", 0);
		usleep(500000);
	}
	stop("no partition has the system files", FOLDER);
}

/* Everything the kernel and Android report goes into the file journal.img, block after block */
static void journal(const char *node, unsigned long sectors)
{
	if (fork())
		return;
	setsid();
	static char b[16384];
	int in = open("/dev/kmsg", O_RDONLY | O_NONBLOCK), out = open(node, O_WRONLY);
	unsigned long at = 4096, end = sectors * 512;	/* the first block names the file */
	size_t have = 0;
	time_t last = 0;
	for (unsigned long clear = at; clear + sizeof b <= end; clear += sizeof b) {	/* What an earlier start said */
		lseek(out, clear, SEEK_SET);
		write(out, b, sizeof b);
	}
	for (int quiet = 0; in >= 0 && out >= 0 && at + sizeof b <= end;) {
		char rec[2048], *text;
		ssize_t n = read(in, rec, sizeof rec - 1);
		if (n > 0) {
			rec[n] = 0;
			text = strchr(rec, '\n');
			n = text ? text - rec + 1 : n;
			for (ssize_t i = 0; i < n; i++) {
				b[have++] = rec[i];
				if (have == sizeof b) {
					lseek(out, at, SEEK_SET);
					write(out, b, sizeof b);
					at += sizeof b;
					have = 0;
					memset(b, 0, sizeof b);
					if (time(NULL) != last) {	/* It has to be there after a sudden stop, too */
						fsync(out);
						last = time(NULL);
					}
				}
			}
			quiet = 0;
			continue;
		}
		if (n < 0 && errno == EPIPE)
			continue;
		if (have && quiet++ == 0) {
			memset(b + have, 0, sizeof b - have);
			lseek(out, at, SEEK_SET);
			write(out, b, sizeof b);
			fsync(out);
		}
		usleep(200000);
	}
	_exit(0);
}

static void put(const char *what, const char *where, const char *type, unsigned long flags, const char *opt)
{
	mkdir(where, 0755);
	if (mount(what, where, type, flags, opt))
		stop("did not mount: ", where);
}

static const char *node(const char *name)
{
	for (int i = 0; i < FILES; i++)
		if (!strcmp(file[i].name, name))
			return file[i].node;
	return "";
}

/* An update that came from the app My Mac (system/mac.c wrote it, setup/update.py made it) is one more layer over ours.
 * There are two places, so that a new one never overwrites the one in use. The last block of each says what is in it:
 * "HACKBOOK-UPDATE number version size sha256 kernel", and at 2048 how often it was started and whether Android came up.
 * What did not come up twice is not used again, and the one before it or the system from Setup starts. */
static char fresh[8];	/* "/update" when there is one */

static char kernel[40] = "none", ran[160] = "none\n";	/* For mac.c: what runs, or what was given up */

static int word(char **at, char *to, size_t size)
{
	char *s = *at, *e = s;
	while (*e > ' ')
		e++;
	size_t n = e - s;
	if (!n || n >= size)
		return 0;
	memcpy(to, s, n);
	to[n] = 0;
	*at = *e == ' ' ? e + 1 : e;
	return 1;
}

static void update(void)
{
	char *id = slurp("/kernel", NULL);
	if (id)
		strlcpy(kernel, id, sizeof kernel);
	for (char *s = kernel; *s; s++)
		if (*s <= ' ')
			*s = 0;
	struct { long number; unsigned long at, size; char version[24], sum[65], kernel[40]; unsigned char b[4096]; int fd, ok; } u[2];
	for (int i = 0; i < 2; i++) {
		int f = JOURNAL + 1 + i;
		char n[24], s[24], *at = (char *)u[i].b + sizeof "HACKBOOK-UPDATE " - 1;
		memset(&u[i], 0, sizeof u[i]);
		u[i].fd = file[f].p.count ? open(file[f].node, O_RDWR | O_CLOEXEC) : -1;
		u[i].at = file[f].p.sectors * 512 - 4096;
		if (u[i].fd < 0 || lseek(u[i].fd, u[i].at, SEEK_SET) < 0 || read(u[i].fd, u[i].b, 4096) != 4096 || memcmp(u[i].b, "HACKBOOK-UPDATE ", 16))
			continue;
		u[i].b[2047] = 0;
		if (!word(&at, n, sizeof n) || !word(&at, u[i].version, sizeof u[i].version) || !word(&at, s, sizeof s) || !word(&at, u[i].sum, sizeof u[i].sum) || !word(&at, u[i].kernel, sizeof u[i].kernel))
			continue;
		u[i].number = atol(n);
		u[i].size = strtoul(s, NULL, 10);
		u[i].ok = u[i].number > 0 && u[i].size >= 4096 && u[i].size <= u[i].at && !strcmp(u[i].kernel, kernel);
	}
	int first = u[1].ok && (!u[0].ok || u[1].number > u[0].number);
	for (int k = 0; k < 2; k++) {
		int i = first ^ k, f = JOURNAL + 1 + i;
		char sum[65];
		if (!u[i].ok)
			continue;
		if (u[i].b[2049] != 1) {
			if (u[i].b[2048] >= 2) {
				say("update given up: ", u[i].version);
				snprintf(ran, sizeof ran, "undone %s\n", u[i].version);
				continue;
			}
			sha256(file[f].node, u[i].size, sum);
			if (strcmp(sum, u[i].sum)) {
				say("update is damaged: ", u[i].version);
				snprintf(ran, sizeof ran, "undone %s\n", u[i].version);
				continue;
			}
			u[i].b[2048]++;
			if (lseek(u[i].fd, u[i].at, SEEK_SET) < 0 || write(u[i].fd, u[i].b, 4096) != 4096 || fsync(u[i].fd))
				continue;	/* Without a count there would be no way back */
		}
		mkdir("/update", 0755);
		if (mount(file[f].node, "/update", "erofs", MS_RDONLY, NULL)) {
			say("update did not open: ", u[i].version);
			continue;
		}
		strlcpy(fresh, "/update", sizeof fresh);
		say("update: ", u[i].version);
		if (!strncmp(ran, "none", 4))
			snprintf(ran, sizeof ran, "running %s %c\n", u[i].version, 'a' + i);
		else	/* The one before runs again */
			snprintf(ran + strlen(ran), sizeof ran - strlen(ran), "running %s %c\n", u[i].version, 'a' + i);
		break;
	}
	for (int i = 0; i < 2; i++)
		if (u[i].fd >= 0)
			close(u[i].fd);
}

static void layer(const char *name)
{
	char base[64], from[3][64], to[64], opt[300];
	struct stat st;
	int n = 0;
	snprintf(base, sizeof base, "/base/%s", name);
	snprintf(to, sizeof to, "/root/%s", name);
	if (*fresh) {
		snprintf(from[n], sizeof from[n], "/update/%s", name);
		n += !stat(from[n], &st);
	}
	snprintf(from[n], sizeof from[n], "/changes/%s", name);
	n += !stat(from[n], &st);
	if (!n)
		return put(node(name), to, "erofs", MS_RDONLY, NULL);
	put(node(name), base, "erofs", MS_RDONLY, NULL);
	snprintf(opt, sizeof opt, "lowerdir=%s%s%s:%s", from[0], n > 1 ? ":" : "", n > 1 ? from[1] : "", base);
	put("overlay", to, "overlay", MS_RDONLY, opt);
}

/* Setup puts one file there, with the name of this Mac's board in it */
static int trackpad(void)
{
	char b[1024];
	int fd = open("/lib/firmware/apple", O_RDONLY | O_DIRECTORY | O_CLOEXEC), yes = 0;
	long n = fd < 0 ? 0 : syscall(__NR_getdents64, fd, b, sizeof b);
	if (fd >= 0)
		close(fd);
	for (long i = 0; i < n; i += ((struct entry *)(b + i))->len)
		yes |= !strncmp(((struct entry *)(b + i))->name, "tpmtfw-", 7);
	return yes;
}

int main(void)
{
	char *env[] = {"PATH=/product/bin:/apex/com.android.runtime/bin:/system/bin:/system/xbin:/odm/bin:/vendor/bin", "INIT_STARTED_AT=1", NULL};
	char *arg[] = {"/system/bin/init", "selinux_setup", NULL};
	umask(0);
	mkdir("/dev", 0755), mkdir("/proc", 0755), mkdir("/sys", 0755), mkdir("/fat", 0755), mkdir("/base", 0755), mkdir("/root", 0755);
	mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, "mode=0755");
	mount("proc", "/proc", "proc", 0, "hidepid=2,gid=3009");
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	say("start", trackpad() ? "" : ", no program for the trackpad");
	table();
	trials();
	drivers();
	battery();
	say("drivers are loaded", "");
	find();
	for (int i = 0; i < FILES; i++)
		if (file[i].whole)
			data(&file[i].p);
	control = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
	if (control < 0)
		stop("the device mapper is missing", "");
	for (int i = 0; i < FILES; i++)
		if (file[i].p.count && !device(&file[i].p, file[i].name, file[i].write, file[i].node))
			stop("no device for ", file[i].name);
	/* Before anything is written: is this really our own file? */
	for (int i = 0; i < FILES; i++) {
		unsigned char h[4096] = {0};
		if (OPTIONAL(i))
			continue;
		int fd = open(file[i].node, O_RDONLY | O_CLOEXEC);
		if (fd < 0 || read(fd, h, sizeof h) != sizeof h)
			stop("cannot read ", file[i].name);
		close(fd);
		int ext4 = !strcmp(file[i].name, "userdata") || !strcmp(file[i].name, "metadata");
		int ok = !file[i].write ? !memcmp(h + 1024, "\xe2\xe1\xf5\xe0", 4) : ext4 ? h[1080] == 0x53 && h[1081] == 0xef : 1;
		if (!strcmp(file[i].name, "misc") || !strcmp(file[i].name, "journal"))
			ok = !memcmp(h + 2048, "HACKBOOK-OWN", 13) || !memcmp(h + 4064, "HACKBOOK-OWN", 13);
		if (file[i].whole && !ok) {	/* Setup leaves it empty, and Android makes its file system at the first start */
			ok = 1;
			for (int k = 0; k < (int)sizeof h; k++)
				ok &= !h[k];
		}
		if (!ok)
			stop("not the expected content: ", file[i].name);
	}
	journal(node("journal"), file[JOURNAL].p.sectors);

	later(node("journal"));
	put(node("system"), "/root", "erofs", MS_RDONLY, NULL);
	put(node("changes"), "/changes", "erofs", MS_RDONLY, NULL);
	update();
	layer("vendor"), layer("product"), layer("system_ext");
	put("overlay", "/root/system/etc/init", "overlay", MS_RDONLY, *fresh ? "lowerdir=/update/system/etc/init:/changes/system/etc/init:/root/system/etc/init" : "lowerdir=/changes/system/etc/init:/root/system/etc/init");
	if (!mount(*fresh ? "/update/vendor_dlkm" : "/changes/vendor_dlkm", "/root/vendor_dlkm", NULL, MS_BIND | MS_RDONLY, NULL))
		say("own driver folder is in place", "");
	struct stat st;
	dev_t dm = stat("/dev/mapper/control", &st) ? 0 : st.st_rdev, block[FILES];
	for (int i = 0; i < FILES; i++)
		block[i] = stat(file[i].node, &st) ? 0 : st.st_rdev;
	/* Bluetooth is only announced when its driver ran at an earlier start and did not turn out to have no controller; without one Android would stumble over it */
	int memory = recall(node("journal"));
	if (memory >= 0)
		close(memory);
	for (int i = 0; i < groups; i++)
		if (!strcmp(group[i].name, "bluetooth") && group[i].good && group[i].radio != 2 && !out(i) && !mount("/root/vendor/etc/own/bluetooth.xml", "/root/vendor/etc/permissions/own.xml", NULL, MS_BIND, NULL))
			say("Bluetooth is announced", "");
	int touch = called("fingerprint");	/* Touch ID, only when it was switched on in My Mac */
	if (touch >= 0 && group[touch].radio == 1 && !out(touch) && !mount("/root/vendor/etc/own/finger.xml", "/root/vendor/etc/permissions/own-finger.xml", NULL, MS_BIND, NULL) &&
			!mount("/root/vendor/etc/own/finger-manifest.xml", "/root/vendor/etc/vintf/manifest/own-video.xml", NULL, MS_BIND, NULL))
		say("Touch ID is announced", "");
	umount2("/dev", 2);
	put("tmpfs", "/root/dev", "tmpfs", MS_NOSUID, "mode=0755");
	put("devpts", "/root/dev/pts", "devpts", 0, NULL);
	mkdir("/root/dev/socket", 0755);
	mkdir("/root/dev/dm-user", 0755);
	mknod("/root/dev/kmsg", S_IFCHR | 0600, makedev(1, 11));
	mknod("/root/dev/device-mapper", S_IFCHR | 0600, dm);
	mkdir("/root/dev/block", 0755), mkdir("/root/dev/block/mapper", 0755);
	for (int i = 0; i < FILES; i++) {
		char from[64], to[64];
		if (!file[i].p.count)
			continue;
		snprintf(from, sizeof from, "/root/dev/block/mapper/%s", file[i].name);
		snprintf(to, sizeof to, "/dev/block/dm-%d", i);
		symlink(to, from);
		snprintf(from, sizeof from, "/root/dev/block/dm-%d", i);
		mknod(from, S_IFBLK | 0600, block[i]);
	}
	int note = open("/root/dev/own-update", O_WRONLY | O_CREAT, 0600);	/* For mac.c */
	if (note >= 0) {
		dprintf(note, "kernel %s\n%s", kernel, ran);
		close(note);
	}
	mknod("/root/dev/null", S_IFCHR | 0666, makedev(1, 3));
	mknod("/root/dev/wlan", S_IFCHR | 0666, makedev(1, 3));	/* The Wi-Fi service writes ON and OFF for a Qualcomm driver here */
	mknod("/root/dev/random", S_IFCHR | 0666, makedev(1, 8));
	mknod("/root/dev/urandom", S_IFCHR | 0666, makedev(1, 9));
	mknod("/root/dev/ptmx", S_IFCHR | 0666, makedev(5, 2));
	put("tmpfs", "/root/mnt", "tmpfs", MS_NOEXEC | MS_NOSUID | MS_NODEV, "mode=0755,uid=0,gid=1000");
	mkdir("/root/mnt/vendor", 0755), mkdir("/root/mnt/product", 0755), mkdir("/root/mnt/vendor/persist", 0771);
	put("tmpfs", "/root/debug_ramdisk", "tmpfs", MS_NOEXEC | MS_NOSUID | MS_NODEV, "mode=0755,uid=0,gid=0");
	put("tmpfs", "/root/second_stage_resources", "tmpfs", MS_NOEXEC | MS_NOSUID | MS_NODEV, "mode=0755,uid=0,gid=0");
	mount("selinuxfs", "/sys/fs/selinux", "selinuxfs", 0, NULL);
	mount("/proc", "/root/proc", NULL, MS_MOVE, NULL);
	mount("/sys", "/root/sys", NULL, MS_MOVE, NULL);
	if (chdir("/root") || mount(".", "/", NULL, MS_MOVE, NULL) || chroot(".") || chdir("/"))
		stop("the new root did not take over", "");
	int fd = open("/dev/null", O_RDWR);
	dup2(fd, 0), dup2(fd, 1), dup2(fd, 2);
	say("Android starts now", "");
	execve(arg[0], arg, env);
	for (;;)
		sleep(60);
}
