// SPDX-License-Identifier: GPL-3.0-or-later
/* Test only: fingers on the pretended trackpad, 125 frames a second. padplay move|tap|two|click|right|scroll|palm|type */
static int fd;
static unsigned char f[38 + 30 * 5];
static int button;
static void put(int at, int v) { f[at] = v; f[at + 1] = v >> 8; }
static void finger(int i, int id, int state, int kind, int x, int y, int size, int force)
{
	int r = 38 + 30 * i;
	memset(f + r, 0, 30);
	f[r] = id, f[r + 1] = state, f[r + 2] = kind;
	put(r + 4, x), put(r + 6, y), put(r + 12, size * 2), put(r + 14, size * 2), put(r + 18, size), put(r + 20, size * 9 / 10), put(r + 26, force);
}
static void send(int n)
{
	f[0] = 0x75, f[22] = n, f[23] = button;
	if (write(fd, f, 38 + 30 * n) < 0) printf("write %d\n", errno);
	struct timespec t = {0, 8000000};
	syscall(__NR_nanosleep, &t, 0);
}
/* n fingers from x,y by dx,dy in steps, landing and lifting as the real one does */
static void stroke(int n, int x, int y, int dx, int dy, int steps, int size, int force, int kind)
{
	static int id = 1;
	id = id % 200 + 5;
	for (int s = -1; s <= steps; s++) {
		int p = s < 0 ? 0 : s;
		for (int i = 0; i < n; i++)
			finger(i, id + i, s < 0 ? 3 : s == steps ? 5 : 4, kind, x + i * 1800 + dx * p / steps, y + dy * p / steps, s < 1 ? size / 2 : size, force);
		send(n);
	}
	for (int i = 0; i < n; i++) finger(i, id + i, 7, kind, x, y, 0, 0);
	send(n);
	send(0);
}
int main(int c, char **v)
{
	fd = open("/dev/padtest", O_WRONLY);
	if (fd < 0) { printf("open %d\n", errno); return 1; }
	for (int i = 1; i < c; i++) {
		char *a = v[i];
		if (!strcmp(a, "move")) stroke(1, 0, 3500, 2000, 1000, 40, 550, 45, 2);
		if (!strcmp(a, "back")) stroke(1, 2000, 4500, -2000, -1000, 40, 550, 45, 2);
		if (!strcmp(a, "slow")) stroke(1, 0, 3500, 300, 0, 60, 550, 45, 2);	/* 3 mm in half a second */
		if (!strcmp(a, "press")) for (int s = 0; s < 70; s++) {	/* A click that rolls 0.3 mm, and the finger stays */
			button = s > 20 && s < 45;
			finger(0, 240, s ? s == 69 ? 5 : 4 : 3, 2, s < 15 ? 0 : s < 30 ? (s - 15) * 2 : 30, 3500 - (s > 15 && s < 25 ? s - 15 : 0), button ? 640 : 550, button ? 260 : 45);
			send(1);
			if (s == 69) button = 0, send(0);
		}
		if (!strcmp(a, "tap")) stroke(1, 0, 3500, 10, 10, 9, 450, 40, 2);
		if (!strcmp(a, "two")) stroke(2, 0, 3500, 10, 10, 9, 450, 40, 2);
		if (!strcmp(a, "scroll")) stroke(2, 0, 2500, 0, 2500, 40, 500, 45, 2);
		if (!strcmp(a, "click") || !strcmp(a, "right")) { int n = *a == 'r' ? 2 : 1; for (int s = 0; s < 50; s++) { button = s > 20 && s < 35; for (int k = 0; k < n; k++) finger(k, 230 + k, s ? 4 : 3, 2, k * 1800, 3500, 560, button ? 260 : 45); send(n); } button = 0; send(0); }
		if (!strcmp(a, "palm")) { stroke(1, 5000, 1500, 60, 40, 60, 1400, 300, 7); stroke(1, 5000, 1500, 60, 40, 9, 1400, 90, 7); }
		if (!strcmp(a, "lighter")) write(fd, "\xe6", 1);
		if (!strcmp(a, "darker")) write(fd, "\xe5", 1);
		if (!strcmp(a, "type")) { for (int k = 0; k < 6; k++) { write(fd, "\x2a", 1); send(0); } stroke(1, 0, 1500, 10, 10, 9, 450, 40, 2); }
		struct timespec t = {0, 700000000};
		syscall(__NR_nanosleep, &t, 0);
	}
	return 0;
}
