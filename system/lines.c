// SPDX-License-Identifier: GPL-3.0-or-later
/* Standard input to the kernel's list, one message per line. The list refuses what is longer than about 1000 letters. */
static void *memmem(const char *a, size_t n, const char *b, size_t m)
{
	for (; n >= m; a++, n--)
		if (!memcmp(a, b, m))
			return (void *)a;
	return NULL;
}

static int skip(const char *s, size_t len)
{
	/* Where an error came from matters only when a program ended by it */
	return memmem(s, len, ": \tat ", 6) && !memmem(s, len, "AndroidRuntime", 14) && !memmem(s, len, "DEBUG", 5);
}

/* The same message again and again, only with other numbers in it, would push everything else out */
static int often(const char *s, size_t len)
{
	static struct { unsigned what; int count; long since; } seen[64];
	unsigned h = 5381;
	struct timespec t;
	for (size_t i = 0; i < len; i++)
		if (s[i] < '0' || s[i] > '9')
			h = h * 33 ^ (unsigned char)s[i];
	clock_gettime(CLOCK_MONOTONIC, &t);
	if (seen[h % 64].what != h || t.tv_sec - seen[h % 64].since >= 60) {
		seen[h % 64].what = h;
		seen[h % 64].count = 0;
		seen[h % 64].since = t.tv_sec;
	}
	return ++seen[h % 64].count > 20;
}

int main(void)
{
	static char b[65536];
	size_t have = 0;
	int out = open("/dev/kmsg", O_WRONLY);
	for (ssize_t n; (n = read(0, b + have, sizeof b - have)) > 0;) {
		char *at = b, *end;
		have += n;
		while ((end = memchr(at, '\n', b + have - at)) || (at == b && have == sizeof b)) {
			size_t len = (end ? end : b + have) - at;
			if (!skip(at, len) && !often(at, len))
				write(out, at, len > 900 ? 900 : len);
			at = end ? end + 1 : b + have;
		}
		have = b + have - at;
		memmove(b, at, have);
	}
	return 0;
}
