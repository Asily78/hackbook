// SPDX-License-Identifier: GPL-3.0-or-later
/* Android's Bluetooth service wants a serial port with a controller behind it. This gives it one: what it says goes to
 * the kernel's driver through the user channel, whole packets only, and the answers come back the same way. */
struct address { unsigned short family, device, channel; };

static void say(const char *a, int n)
{
	char b[120];
	int len = snprintf(b, sizeof b, "<4>hackbook: bluetooth: %s %d\n", a, n), fd = open("/dev/kmsg", O_WRONLY);
	write(fd, b, len);
	close(fd);
}

#ifdef FAKE	/* Test only: a controller that agrees with everything */
static void fake(void)
{
	int fd;
	/* The real one is ready after Android has already asked twice */
	sleep(20);
	int early = open("/dev/hvc5", O_RDWR | O_NOCTTY);
	write(early, "\x01\x03\x0c\x00", 4), write(early, "\x01\x03\x0c\x00", 4);
	close(early);
	while ((fd = open("/dev/vhci", O_RDWR)) < 0)
		sleep(1);
	static unsigned char in[2048], out[300];
	write(fd, "\xff\x00", 2);
	for (ssize_t n; (n = read(fd, in, sizeof in)) >= 0;) {
		if (n < 4 || in[0] != 1)
			continue;
		unsigned op = in[1] | in[2] << 8, len = 0;
		struct pollfd more = {fd, POLLIN, 0};
		if (op == 0x0c03 && poll(&more, 1, 50) > 0)
			say("fake controller, more came before the answer to a reset", 0);
		unsigned char *p = out + 7;
		memset(out, 0, sizeof out);
		switch (op) {
		case 0x1001: memcpy(p, "\x0c\x00\x00\x0c\x4c\x00\x00\x00", len = 8); break;
		case 0x1002: memset(p, 0xff, len = 64); break;
		case 0x1003: memset(p, 0xff, len = 8); break;
		case 0x1004: p[0] = in[4], p[1] = 2, memset(p + 2, 0xff, 8), len = 10; break;
		case 0x1005: memcpy(p, "\xfd\x03\x40\x08\x00\x08\x00", len = 7); break;
		case 0x1009: memcpy(p, "\x01\x02\x03\x04\x05\x06", len = 6); break;
		case 0x2002: memcpy(p, "\xfb\x00\x08", len = 3); break;
		case 0x2060: memcpy(p, "\xfb\x00\x08\xfb\x00\x08", len = 6); break;
		case 0x2003: memset(p, 0x3f, len = 8); break;
		case 0x201c: memset(p, 0xff, len = 8); break;
		case 0x200f: case 0x202a: case 0x203b: p[0] = 8, len = 1; break;
		case 0x203a: p[0] = 31, len = 2; break;
		case 0x2023: case 0x202f: memcpy(p, "\xfb\x00\x48\x08\xfb\x00\x48\x08", len = 8); break;
		case 0x0c03: break;
		default: len = 64;
		}
		if (op >> 10 == 0x3f)	/* Knows none of a maker's own commands */
			len = 0, out[6] = 1;
		out[0] = 4, out[1] = 0x0e, out[2] = 4 + len, out[3] = 1, out[4] = in[1], out[5] = in[2];
		say("fake controller, command", op);
		write(fd, out, 7 + len);
	}
}
#endif

int main(void)
{
#ifdef FAKE
	if (!fork())
		fake();
#endif
	int unlock = 0, number = 0, port = open("/dev/ptmx", O_RDWR), slave;
	char name[40];
	ioctl(port, TIOCSPTLCK, &unlock);
	ioctl(port, TIOCGPTN, &number);
	snprintf(name, sizeof name, "/dev/pts/%d", number);
	struct termios raw = {.c_cflag = 0x1cb2};	/* 115200, 8 bits, nothing else */
	raw.c_cc[6] = 1;
	if (port < 0 || (slave = open(name, O_RDWR | O_NOCTTY)) < 0)	/* Stays open, so that the port never hangs up */
		return say("no serial port", errno), 1;
	ioctl(slave, TCSETS, &raw);
	if (chown(name, 1002, 1002) || chmod(name, 0660))	/* Only for Android's Bluetooth service: the keys of paired devices go through here */
		return say("the port could not be given away", errno), 1;
	unlink("/dev/hvc5");
	symlink(name, "/dev/hvc5");
	int radio;
	for (int told = 0;; sleep(1)) {
		struct address a = {31, 0, 1};
		radio = syscall(__NR_socket, 31, 3, 1);
		if (radio >= 0 && !syscall(__NR_bind, radio, &a, sizeof a))
			break;
		if (radio >= 0 && !told++)
			say("waiting for the controller", errno);
		if (radio >= 0)
			close(radio);
	}
	static unsigned char b[8192];
	size_t have = 0;
	/* Android asked while there was no controller, gave up and asked again. Only its last reset counts: the controller of the N1
	 * stops for good when a second one comes before it has answered the first */
	struct pollfd early = {port, POLLIN, 0};
	while (have < sizeof b && poll(&early, 1, 0) > 0 && early.revents & POLLIN) {
		ssize_t n = read(port, b + have, sizeof b - have);
		if (n <= 0)
			break;
		have += n;
	}
	for (size_t at = have; at-- > 1;)
		if (at + 4 <= have && !memcmp(b + at, "\x01\x03\x0c\x00", 4)) {
			memmove(b, b + at, have -= at);
			break;
		}
	say("connected, bytes waiting:", have);
	for (int asked = 0;;) {
		struct pollfd p[] = {{port, POLLIN, 0}, {radio, POLLIN, 0}};
		if (poll(p, 2, have && !asked++ ? 0 : -1) < 0)	/* Once without waiting, for what was there before */
			continue;
		if (p[1].revents) {
			static unsigned char in[4096];
			ssize_t n = read(radio, in, sizeof in);
			if (n <= 0)
				return say("the controller went away", errno), 1;
			for (ssize_t at = 0; at < n;) {
				ssize_t w = write(port, in + at, n - at);
				if (w < 0)
					break;
				at += w;
			}
		}
		if (p[0].revents & POLLIN || have) {
			ssize_t n = p[0].revents & POLLIN ? read(port, b + have, sizeof b - have) : 0;
			if (n > 0)
				have += n;
			for (;;) {	/* 1 command, 2 data, 3 voice, 5 LE audio */
				size_t head = b[0] == 2 || b[0] == 5 ? 5 : 4, len;
				if (have < head)
					break;
				len = head + (head == 5 ? (b[3] | b[4] << 8) & (b[0] == 5 ? 0x3fff : 0xffff) : b[3]);
				if (len > sizeof b || !b[0] || b[0] > 5) {
					say("lost the start of a packet", b[0]);
					have = 0;
					break;
				}
				if (have < len)
					break;
				if (write(radio, b, len) < 0)
					say("not sent", errno);
				memmove(b, b + len, have -= len);
			}
		}
	}
}
