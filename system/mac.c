// SPDX-License-Identifier: GPL-3.0-or-later
/* What the app My Mac may not read or change by itself. It listens for this one app:
 * "get" answers with lines "name value", "set name value" changes one thing and remembers it for the next start,
 * "update size sum version kernel" and the bytes after it put an update beside the system, "undo" takes the last one back,
 * "log" gives the latest messages of the system, for a report the person wants to send,
 * "test" gives the video decoder and the Neural Engine their test work again and "restart" restarts. */
#include "sha.h"
#define APP "io.github.asily78.mymac "
#define KEPT "/data/vendor/own-mac"
#define SLEEP "/metadata/own-sleep"	/* See own-sleep.sh */

static char text[8192];

static void say(const char *a, const char *b)
{
	char line[200];
	int n = snprintf(line, sizeof line, "<4>hackbook: my mac: %s%s\n", a, b), fd = open("/dev/kmsg", O_WRONLY);
	write(fd, line, n);
	close(fd);
}

static int get(const char *path, char *b, size_t size)
{
	int fd = open(path, O_RDONLY), n = fd < 0 ? -1 : read(fd, b, size - 1);
	if (fd >= 0)
		close(fd);
	b[n > 0 ? n : 0] = 0;
	while (n > 0 && (b[n - 1] == '\n' || !b[n - 1]))
		b[--n] = 0;
	return n;
}

static int put(const char *path, const char *v)
{
	int fd = open(path, O_WRONLY), n = fd < 0 ? -1 : write(fd, v, strlen(v));
	if (fd >= 0)
		close(fd);
	return n > 0;
}

static long number(const char *path)
{
	char b[40];
	return get(path, b, sizeof b) > 0 ? atol(b) : -1;
}

static void tell(int to, const char *name, long v)
{
	char b[80];
	write(to, b, snprintf(b, sizeof b, "%s %ld\n", name, v));
}

/* Each entry of a folder whose name begins with "start" */
static int next(DIR *d, const char *start, char *name, size_t size)
{
	struct dirent e, *r;
	while (d && !readdir_r(d, &e, &r) && r)
		if (!strncmp(e.d_name, start, strlen(start)))
			return snprintf(name, size, "%s", e.d_name);
	return 0;
}

static void warmth(int to)
{
	char h[64], f[64], p[200], v[64];
	long cpu = -1, watt = -1, disk = -1, all = 0, n = 0;
	DIR *d = opendir("/sys/class/hwmon"), *in;
	while (next(d, "hwmon", h, sizeof h)) {
		snprintf(p, sizeof p, "/sys/class/hwmon/%s", h);
		for (in = opendir(p); next(in, "", f, sizeof f);) {
			char *end = strstr(f, "_label");
			if (!end)
				continue;
			snprintf(p, sizeof p, "/sys/class/hwmon/%s/%s", h, f);
			get(p, v, sizeof v);
			snprintf(p, sizeof p, "/sys/class/hwmon/%s/%.*s_input", h, (int)(end - f), f);
			long now = number(p);
			if (now <= 0)
				continue;
			if (!strncmp(v, "CPU", 3) && !strncmp(f, "temp", 4)) {
				if (now > cpu)
					cpu = now;
				all += now, n++;
			} else if (!strcmp(v, "Total System Power"))
				watt = now;
			else if (!strcmp(v, "NAND Flash Temperature"))
				disk = now;
		}
		if (in)
			closedir(in);
	}
	if (d)
		closedir(d);
	tell(to, "cpu.hottest", cpu);
	tell(to, "cpu.warm", n ? all / n : -1);
	tell(to, "disk.warm", disk);
	tell(to, "power", watt);
}

static void battery(int to)
{
	static const char *const names[] = {"capacity", "cycle_count", "charge_full", "charge_full_design", "power_now", "temp",
		"charge_control_end_threshold", "time_to_full_now", "time_to_empty_now"};
	char s[64], p[160], v[80];
	DIR *d = opendir("/sys/class/power_supply");
	while (next(d, "macsmc", s, sizeof s)) {
		snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", s);
		if (get(p, v, sizeof v) <= 0 || strcmp(v, "Battery"))
			continue;
		for (int i = 0; i < 9; i++) {
			snprintf(p, sizeof p, "/sys/class/power_supply/%s/%s", s, names[i]);
			long n = number(p);
			snprintf(v, sizeof v, "battery.%s", names[i]);
			tell(to, v, n);
		}
		snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", s);
		get(p, v, sizeof v);
		dprintf(to, "battery.status %s\n", v);
	}
	if (d)
		closedir(d);
}

/* What the last long sleep cost, and how deep sleep is: - when it was never tried */
static void asleep(int to)
{
	char v[80];
	if (get(SLEEP "/last", v, sizeof v) > 0)
		dprintf(to, "sleep.last %s\n", v);
	if (get("/sys/power/mem_sleep", v, sizeof v) > 0 && strstr(v, "deep"))
		dprintf(to, "sleep.deep %s\n", get(SLEEP "/deep", v, sizeof v) > 0 ? v : "-");
}

static void processor(int to)
{
	long fast = 0, most = 0, now;
	char p[120], b[400];
	int n = 0;
	for (int i = 0; i < 32; i++) {
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
		if ((now = number(p)) > fast)
			fast = now;
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
		if ((now = number(p)) > most)
			most = now;
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d", i);
		n += !access(p, F_OK);
	}
	tell(to, "cpu.count", n);
	tell(to, "cpu.khz", fast);
	tell(to, "cpu.most", most);
	if (get("/proc/stat", b, sizeof b) > 0) {
		unsigned long long all = 0, idle = 0, v;
		char *at = b + 3;
		for (int i = 0; i < 8; i++) {
			while (*at == ' ')
				at++;
			for (v = 0; *at >= '0' && *at <= '9'; at++)
				v = v * 10 + *at - '0';
			all += v;
			if (i == 3 || i == 4)
				idle += v;
		}
		dprintf(to, "cpu.all %llu\ncpu.idle %llu\n", all, idle);
	}
}

static int linked(const char *path, const char *what)
{
	char b[200];
	int n = readlink(path, b, sizeof b - 1);
	b[n > 0 ? n : 0] = 0;
	return !!strstr(b, what);
}

/* What own-chips.sh found out: the result, or how far it is */
static void chip(int to, const char *name)
{
	char p[80], b[400];
	snprintf(p, sizeof p, "/metadata/own-chips/%s.good", name);
	int good = get(p, b, sizeof b) > 0;
	if (!good) {
		snprintf(p, sizeof p, "/metadata/own-chips/%s.tries", name);
		int tries = number(p);
		snprintf(p, sizeof p, "/metadata/own-chips/%s.log", name);
		snprintf(b, sizeof b, tries >= 2 ? "stopped" : tries > 0 ? "testing" : !access(p, F_OK) ? "failed" : "waiting");
	}
	for (char *s = b; *s; s++)
		if (*s == '\n')
			*s = 0;
	dprintf(to, "driver.%s %d\nresult.%s %s\n", name, good, name, b);
}

static void drivers(int to)
{
	char n[64], p[160], cards[1500];
	int gpu = 0, screen = 0, motion = 0, monitors = 0;
	DIR *d = opendir("/sys/class/drm");
	while (next(d, "", n, sizeof n)) {
		snprintf(p, sizeof p, "/sys/class/drm/%s/device/driver", n);
		if (!strncmp(n, "renderD", 7) && (linked(p, "aurora") || linked(p, "agx")))
			gpu = 1;
		screen |= !!strstr(n, "-eDP-");
		snprintf(p, sizeof p, "/sys/class/drm/%s/status", n);
		if (strstr(n, "-DP-"))	/* 1: the ports can, 2: one is there */
			monitors = monitors == 2 || (get(p, cards, sizeof cards) > 0 && !strcmp(cards, "connected")) ? 2 : 1;
	}
	if (d)
		closedir(d);
	d = opendir("/sys/bus/iio/devices");
	motion = !!next(d, "iio:device", n, sizeof n);
	if (d)
		closedir(d);
	get("/proc/asound/cards", cards, sizeof cards);
	tell(to, "driver.gpu", gpu);
	tell(to, "driver.display", screen);
	tell(to, "driver.monitors", monitors);
	tell(to, "driver.backlight", (d = opendir("/sys/class/backlight")) && next(d, "a", n, sizeof n));
	if (d)
		closedir(d);
	tell(to, "driver.wifi", !access("/sys/class/net/wlan0", F_OK));
	tell(to, "driver.bluetooth", !access("/sys/class/bluetooth/hci0", F_OK));
	tell(to, "driver.sound", !!strstr(cards, "[AppleJ"));	/* The name is filled up with spaces */
	tell(to, "driver.speakers", !access("/sys/module/snd_soc_tas2764", F_OK) && !access("/vendor/etc/own/speaker.sgv", F_OK));
	tell(to, "driver.light", motion);
	tell(to, "driver.keys", !access("/sys/module/own_keylight", F_OK));
	d = opendir("/sys/class/video4linux");	/* What own-camera shows to Android */
	int camera = 0;
	while (next(d, "video", n, sizeof n)) {
		snprintf(p, sizeof p, "/sys/class/video4linux/%s/name", n);
		camera |= get(p, cards, sizeof cards) > 0 && !!strstr(cards, "Built-in Camera");
	}
	if (d)
		closedir(d);
	tell(to, "driver.camera", camera);
	int sensor = 0, enclave = !access("/sys/module/apple_sep", F_OK);	/* Touch ID: 1 when the enclave and its sensor answer, or when nobody has asked them yet */
	d = opendir("/sys/bus/platform/devices");
	while (next(d, "", n, sizeof n)) {
		snprintf(p, sizeof p, "/sys/bus/platform/devices/%s/diag/sensor", n);
		if (strstr(n, ".sep"))
			sensor |= !enclave || (get(p, cards, sizeof cards) > 0 && (!strncmp(cards, "bound", 5) || !strncmp(cards, "online", 6)));
	}
	if (d)
		closedir(d);
#ifdef FAKE
	sensor = 1;
#endif
	tell(to, "touch.sensor", sensor);
	tell(to, "driver.touch", !access("/dev/own-touch", F_OK));	/* From own-finger */
	tell(to, "driver.trackpad", !access("/sys/module/hid_magicmouse", F_OK));
	chip(to, "video"), chip(to, "neural");
}

/* The keys for the light under the keyboard, as if somebody had pressed them: Android keeps its own idea of the level */
static int press(int key)
{
	struct { long sec, usec; unsigned short type, code; int value; } e[4] = {{0, 0, 1, key, 1}, {0}, {0, 0, 1, key, 0}, {0}};
	char l[96], i[64], p[260];
	int done = 0;
	DIR *lights = opendir("/sys/class/leds"), *d;
	while (next(lights, "", l, sizeof l)) {
		if (!strstr(l, ":white:kbd_backlight"))
			continue;
		snprintf(p, sizeof p, "/sys/class/leds/%s/device/input", l);
		for (d = opendir(p); next(d, "input", i, sizeof i);) {
			char q[300], ev[40];
			snprintf(q, sizeof q, "%s/%s", p, i);
			DIR *in = opendir(q);
			while (next(in, "event", ev, sizeof ev)) {
				snprintf(q, sizeof q, "/dev/input/%s", ev);
				int fd = open(q, O_WRONLY);
				if (fd >= 0)
					done |= write(fd, e, sizeof e) > 0, close(fd);
			}
			if (in)
				closedir(in);
		}
		if (d)
			closedir(d);
	}
	if (lights)
		closedir(lights);
	return done;
}

static int speed(const char *v)	/* save, normal or full */
{
	char p[140], b[40];
	int done = 0;
	for (int i = 0; i < 32; i++) {
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
		long most = number(p);
		if (most <= 0)
			continue;
		snprintf(b, sizeof b, "%ld", *v == 's' ? most * 6 / 10 : most);
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", i);
		done |= put(p, b);
		snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_governor", i);
		put(p, *v == 'f' ? "performance" : "schedutil");
	}
	return done;
}

static const struct { const char *name, *values; } known[] = {	/* What may be asked for. Nothing else gets through */
	{"keys", " media standard "}, {"command", " command option "}, {"click", " normal light firm "}, {"limit", " 80 100 "},
	{"speed", " save normal full "}, {"light", " up down "}, {"display", " keep try off "}, {"monitors", " keep try off "},
	{"zoom", " 100 125 150 200 300 "}, {"touch", " on off "}, {"deep", " try off "}, {"protect", " on off "},
};

static void run(const char *a, const char *b, const char *c, const char *d);
static int early;	/* While what was chosen earlier is set again */

static int set(const char *name, const char *v)
{
	char p[160], s[64];
	if (!strcmp(name, "keys"))
		return put("/sys/module/hid_apple/parameters/fnmode", *v == 's' ? "2" : "1");
	if (!strcmp(name, "command"))
		return put("/sys/module/hid_apple/parameters/swap_opt_cmd", *v == 'o' ? "1" : "0");
	if (!strcmp(name, "click"))
		return put("/sys/module/hid_magicmouse/parameters/haptic_click_level", *v == 'n' ? "medium" : v) &&
			put("/sys/module/hid_magicmouse/parameters/haptic_press", *v == 'n' ? "0" : "1");
	if (!strcmp(name, "speed"))
		return speed(v);
	if (!strcmp(name, "light"))
		return press(*v == 'u' ? 230 : 229);
	if (!strcmp(name, "display") || !strcmp(name, "monitors")) {	/* See answer() in init.c */
		snprintf(p, sizeof p, "add 00000000-0000-4000-8000-000000000002 HACKBOOK=%d", (*v == 'k' ? 2 : *v == 't' ? 3 : 4) + 3 * (*name == 'm'));
		return put("/sys/class/mem/null/uevent", p);
	}
	if (!strcmp(name, "touch"))
		return put("/sys/class/mem/null/uevent", v[1] == 'n' ? "add 00000000-0000-4000-8000-000000000002 HACKBOOK=8" : "add 00000000-0000-4000-8000-000000000002 HACKBOOK=9");
	if (!strcmp(name, "deep")) {	/* own-sleep.sh looks every two seconds */
		int fd = *v == 't' ? open(SLEEP "/deep", O_WRONLY | O_CREAT | O_TRUNC, 0600) : -1, done = fd >= 0 && write(fd, "try\n", 4) == 4;
		if (fd >= 0)
			close(fd);
		return *v == 't' ? done : !unlink(SLEEP "/deep");
	}
	if (!strcmp(name, "protect")) {	/* own-protect.sh. At a start it waits for the desktop, so it runs beside */
		run("/system/bin/sh", "/vendor/bin/own-protect.sh", early && *v == 'o' && v[1] == 'n' ? "start" : v, NULL);
		return early || (get("/sys/fs/selinux/enforce", s, sizeof s) > 0 && *s == '1') == (v[1] == 'n');
	}
	if (!strcmp(name, "zoom"))
		return 1;	/* own-camera reads what is kept */
	int done = 0;
	DIR *d = opendir("/sys/class/power_supply");
	while (next(d, "macsmc", s, sizeof s)) {
		snprintf(p, sizeof p, "/sys/class/power_supply/%s/charge_control_end_threshold", s);
		done |= put(p, v);
	}
	if (d)
		closedir(d);
	return done;
}

static int allowed(const char *name, const char *v)
{
	char want[40];
	snprintf(want, sizeof want, " %s ", v);
	for (unsigned i = 0; i < sizeof known / sizeof *known; i++)
		if (!strcmp(known[i].name, name))
			return *v && !strchr(v, ' ') && strstr(known[i].values, want) ? i + 1 : 0;
	return 0;
}

static void path(char *p, size_t size, const char *name)
{
	snprintf(p, size, KEPT "/%s", name);
}

static void change(int to, char *name)
{
	char *v = strchr(name, ' '), p[80];
	if (v)
		*v++ = 0;
	if (!v || !allowed(name, v)) {
		dprintf(to, "no\n");
		return;
	}
	int done = set(name, v);
	if (done && strcmp(name, "light") && strcmp(name, "display") && strcmp(name, "monitors") && strcmp(name, "deep")) {
		path(p, sizeof p, name);
		int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
		if (fd >= 0) {
			write(fd, v, strlen(v));
			close(fd);
		}
	}
	dprintf(to, done ? "yes\n" : "no\n");
}

/* The two places for updates, see update() in init.c */
struct place { char node[40]; long number; unsigned long at; char version[24], kernel[40]; unsigned char b[4096]; int there, ok; };
static struct place places[2];
static char kernel[40], runs[24], gave[24], in;	/* in: the place the running update is in, 'a' or 'b' */

static int word(char **at, char *to, size_t size)
{
	size_t n = 0;
	while ((*at)[n] > ' ')
		n++;
	if (!n || n >= size)
		return 0;
	memcpy(to, *at, n);
	to[n] = 0;
	*at += n + ((*at)[n] == ' ');
	return 1;
}

static void look(void)
{
	char b[400], p[80], d[64], *s;
	*kernel = *runs = *gave = in = 0;
	if (get("/dev/own-update", b, sizeof b) > 0) {
		if ((s = strstr(b, "kernel ")))
			s += 7, word(&s, kernel, sizeof kernel);
		if ((s = strstr(b, "undone ")))
			s += 7, word(&s, gave, sizeof gave);
		if ((s = strstr(b, "running ")))
			s += 8, word(&s, runs, sizeof runs) && (in = *s);
	}
	memset(places, 0, sizeof places);
	DIR *all = opendir("/sys/block");
	while (next(all, "dm-", d, sizeof d)) {
		snprintf(p, sizeof p, "/sys/block/%s/dm/name", d);
		if (get(p, b, sizeof b) != 8 || strncmp(b, "update-", 7) || (b[7] != 'a' && b[7] != 'b'))
			continue;
		struct place *u = &places[b[7] - 'a'];
		snprintf(p, sizeof p, "/sys/block/%s/size", d);
		u->at = number(p) * 512 - 4096;
		snprintf(u->node, sizeof u->node, "/dev/block/%s", d);
		int fd = open(u->node, O_RDONLY | O_CLOEXEC);
		u->there = fd >= 0 && lseek(fd, u->at, SEEK_SET) >= 0 && read(fd, u->b, 4096) == 4096;
		if (fd >= 0)
			close(fd);
		char n[24], *at = (char *)u->b + sizeof "HACKBOOK-UPDATE " - 1, last = u->b[2047];
		u->b[2047] = 0;
		if (u->there && !memcmp(u->b, "HACKBOOK-UPDATE ", 16) && word(&at, n, sizeof n) && word(&at, u->version, sizeof u->version)) {
			char size[24], sum[65];
			u->number = atol(n);
			u->ok = word(&at, size, sizeof size) && word(&at, sum, sizeof sum) && word(&at, u->kernel, sizeof u->kernel) &&
				!strcmp(u->kernel, kernel) && (u->b[2049] == 1 || u->b[2048] < 2 || in == b[7]);	/* The one that runs now is fine, also when it took two starts */
		}
		u->b[2047] = last;
	}
	if (all)
		closedir(all);
}

static void updates(int to)
{
	char v[40];
	look();
	int i = places[1].ok && (!places[0].ok || places[1].number > places[0].number);
	dprintf(to, "update.kernel %s\n", kernel);
	if (get("/vendor/etc/own/version", v, sizeof v) > 0)
		dprintf(to, "update.version %s\n", v);
	if (get("/vendor/etc/own/mac", v, sizeof v) > 0)	/* Such as J813 27.3, from Setup */
		dprintf(to, "mac.model %s\n", v);
	if (*gave)
		dprintf(to, "update.undone %s\n", gave);
	tell(to, "update.space", places[0].there && places[1].there ? (long)(places[0].at < places[1].at ? places[0].at : places[1].at) : -1);
	if (in)
		dprintf(to, "update.running %s\n", runs);
	if (places[i].ok && 'a' + i != in)
		dprintf(to, "update.next %s\n", places[i].version);
	else if (!places[i].ok && in)
		dprintf(to, "update.next -\n");	/* The system from Setup */
}

static int note(struct place *u, const unsigned char *b)
{
	int fd = open(u->node, O_WRONLY | O_CLOEXEC);
	int done = fd >= 0 && lseek(fd, u->at, SEEK_SET) >= 0 && write(fd, b, 4096) == 4096 && !fsync(fd);
	if (fd >= 0)
		close(fd);
	return done;
}

static void put_update(int from, char *line, const char *more, size_t have)	/* More: what came together with the line */
{
	static unsigned char b[1 << 18], none[4096];
	char s[24], sum[65], version[24], name[40], real[65];
	look();
	if (!word(&line, s, sizeof s) || !word(&line, sum, sizeof sum) || !word(&line, version, sizeof version) || !word(&line, name, sizeof name)) {
		dprintf(from, "no words\n");
		return;
	}
	struct place *u = &places[in == 'a'];	/* Never the one in use */
	unsigned long size = strtoul(s, NULL, 10), at = 0;
	long number = places[0].number > places[1].number ? places[0].number : places[1].number;
	if (!u->there || size < 4096 || size > u->at || strcmp(name, kernel)) {
		dprintf(from, !u->there ? "no place\n" : strcmp(name, kernel) ? "no kernel\n" : "no size\n");
		return;
	}
	int fd = note(u, none) ? open(u->node, O_WRONLY | O_CLOEXEC) : -1, good = fd >= 0;
	memcpy(b, more, have);
	while (good && at < size) {
		if (!have && (ssize_t)(have = read(from, b, size - at < sizeof b ? size - at : sizeof b)) <= 0)
			break;
		if (have > size - at)
			break;
		good = write(fd, b, have) == (ssize_t)have;
		at += have;
		have = 0;
	}
	good = good && at == size && !fsync(fd);
	if (good) {
		syscall(__NR_fadvise64, fd, 0, 0, 4);	/* What is read now comes from the disk */
		sha256(u->node, size, real);
		good = !strcmp(real, sum);
	}
	if (fd >= 0)
		close(fd);
	memset(b, 0, 4096);
	snprintf((char *)b, 2000, "HACKBOOK-UPDATE %ld %s %lu %s %s\n", number + 1, version, size, sum, kernel);
	good = good && note(u, b);
	say(good ? "update is ready: " : "update did not arrive: ", version);
	dprintf(from, good ? "yes\n" : "no bytes\n");
}

static void undo(int to)
{
	static const unsigned char none[4096];
	look();
	int i = places[1].ok && (!places[0].ok || places[1].number > places[0].number);
	dprintf(to, places[i].ok && note(&places[i], none) ? "yes\n" : "no\n");
}

static int desktop(void)	/* The process that everything in Android hangs on */
{
	char n[64], p[90], b[64];
	int pid = 0;
	DIR *d = opendir("/proc");
	while (!pid && next(d, "", n, sizeof n)) {
		snprintf(p, sizeof p, "/proc/%s/cmdline", n);
		if (*n > '0' && *n <= '9' && get(p, b, sizeof b) > 0 && !strcmp(b, "system_server"))
			pid = atoi(n);
	}
	if (d)
		closedir(d);
	return pid;
}

static void keep(void)	/* The update is good when Android's desktop has run for 90 seconds without starting again */
{
	for (int was = 0, same = 0; same < 90; same += 5) {
		int now = desktop();
		if (!now || now != was)
			same = -5;
		was = now;
		sleep(5);
	}
	look();
	if (in != 'a' && in != 'b')
		return;
	struct place *u = &places[in - 'a'];
	if (u->ok && u->b[2049] != 1) {
		u->b[2048] = 0;
		u->b[2049] = 1;
		say(note(u, u->b) ? "update is good: " : "update could not be marked: ", u->version);
	}
}

static void run(const char *a, const char *b, const char *c, const char *d)
{
	char *const argv[] = {(char *)a, (char *)b, (char *)c, (char *)d, NULL};
	extern char **environ;
	int pid = fork();
	if (!pid) {
		execve(a, argv, environ);
		_exit(127);
	}
	waitpid(pid, NULL, 0);
}

/* Only the app itself may ask: its number is in Android's list of the packages */
static int friend(int fd)
{
	struct { int pid; unsigned uid, gid; } who = {0};
	unsigned len = sizeof who;
	int list = open("/data/system/packages.list", O_RDONLY), at = 0;
	static char b[262144];
	if (syscall(__NR_getsockopt, fd, 1, 17, &who, &len) || !who.pid)
		return 0;
	for (ssize_t n; at < (int)sizeof b - 1 && (n = read(list, b + at, sizeof b - 1 - at)) > 0; at += n)
		;
	close(list);
	b[at] = 0;
	char *line = !strncmp(b, APP, strlen(APP)) ? b : strstr(b, "\n" APP);
	return line && (unsigned)atol(strchr(line, ' ') + 1) == who.uid % 100000;
}

int main(void)
{
	struct { unsigned short family; char name[108]; } a = {1, "\0hackbook.mymac"};
	char p[80], v[80];
	int busy = 0;	/* Who works on something long */
	mkdir(KEPT, 0700);
	if (!fork())
		keep(), _exit(0);
	if (!fork()) {	/* What was chosen earlier. A driver may still be on its way */
		early = 1;
		for (unsigned i = 0; i < sizeof known / sizeof *known; i++) {
			path(p, sizeof p, known[i].name);
			if (get(p, v, sizeof v) > 0 && allowed(known[i].name, v))
				for (int t = 0; t < 20 && !set(known[i].name, v); t++)
					sleep(1);
		}
		_exit(0);
	}
	int s = syscall(__NR_socket, 1, 1 | 02000000, 0);
	if (s < 0 || syscall(__NR_bind, s, &a, 2 + 1 + strlen("hackbook.mymac")) || syscall(__NR_listen, s, 4))
		return say("no socket", ""), 1;
	say("ready", "");
	for (;;) {
		int c = syscall(__NR_accept4, s, NULL, NULL, 02000000);
		if (c < 0) {
			sleep(1);
			continue;
		}
		struct timeval t = {2, 0};
		syscall(__NR_setsockopt, c, 1, 20, &t, sizeof t);	/* Nobody keeps the others waiting */
		syscall(__NR_setsockopt, c, 1, 21, &t, sizeof t);
		for (int pid; (pid = waitpid(-1, NULL, WNOHANG)) > 0;)
			busy = pid == busy ? 0 : busy;
		ssize_t n = friend(c) ? read(c, text, sizeof text - 1) : 0;
		text[n > 0 ? n : 0] = 0;
		char *end = strchr(text, '\n');
		if (end)
			*end++ = 0;
		if (!strcmp(text, "get")) {
			battery(c), asleep(c), warmth(c), processor(c), drivers(c), updates(c);
			for (unsigned i = 0; i < sizeof known / sizeof *known; i++) {
				path(p, sizeof p, known[i].name);
				if (get(p, v, sizeof v) > 0)
					dprintf(c, "set.%s %s\n", known[i].name, v);
			}
		} else if (!strncmp(text, "set ", 4))
			change(c, text + 4);
		else if (busy && *text)
			dprintf(c, "no busy\n");
		else if (end && !strncmp(text, "update ", 7)) {
			if (!(busy = fork())) {
				t.tv_sec = 30;
				syscall(__NR_setsockopt, c, 1, 20, &t, sizeof t);
				put_update(c, text + 7, end, text + n - end);
				_exit(0);
			}
		} else if (!strcmp(text, "undo"))
			undo(c);
		else if (!strcmp(text, "test")) {
			if (!(busy = fork())) {
				static const char *const old[] = {"video.good", "video.log", "video.tries", "neural.good", "neural.log", "neural.tries", "apps.good", "apps.tries"};
				for (int i = 0; i < 8; i++)
					snprintf(p, sizeof p, "/metadata/own-chips/%s", old[i]), unlink(p);
				run("/system/bin/sh", "/vendor/bin/own-chips.sh", NULL, NULL);
				dprintf(c, "yes\n");
				_exit(0);
			}
		} else if (!strcmp(text, "log")) {
			if (!(busy = fork())) {
				static char all[1 << 20];
				long size = syscall(__NR_syslog, 3, all, (long)sizeof all);	/* Reads it and leaves it there */
				for (long at = 0, w; at < size && (w = write(c, all + at, size - at)) > 0; at += w)
					;
				_exit(0);
			}
		} else if (!strcmp(text, "restart")) {
			dprintf(c, "yes\n");
			if (!(busy = fork()))
				run("/system/bin/svc", "power", "reboot", NULL), _exit(0);
		}
		close(c);
	}
}
