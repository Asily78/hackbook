// SPDX-License-Identifier: GPL-3.0-or-later
/* The checksum of the first bytes of a file or a device, for init.c and mac.c */
static unsigned turn(unsigned x, int n)
{
	return x >> n | x << (32 - n);
}

static void sha256(const char *node, unsigned long size, char *hex)
{
	static unsigned k[64], h[8];
	enum { PIECE = 1 << 20 };
	static unsigned char b[PIECE + 64];
	for (unsigned n = 0, p = 2; n < 64; p++) {	/* The first bits behind the point of the roots of the first 64 primes */
		int prime = 1;
		for (unsigned d = 2; d * d <= p; d++)
			prime &= p % d != 0;
		if (!prime)
			continue;
		unsigned __int128 want = (unsigned __int128)p << 96;	/* cube root times 2^32 */
		unsigned long at = 0;
		for (int bit = 35; bit >= 0; bit--) {
			unsigned __int128 v = at | 1ul << bit;
			if (v * v * v <= want)
				at = v;
		}
		k[n] = at;
		if (n < 8) {
			at = 0;
			for (int bit = 35; bit >= 0; bit--) {
				unsigned __int128 v = at | 1ul << bit;
				if (v * v <= (unsigned __int128)p << 64)
					at = v;
			}
			h[n] = at;
		}
		n++;
	}
	int fd = open(node, O_RDONLY | O_CLOEXEC);
	unsigned long left = size;
	for (int end = 0; !end;) {
		size_t want = left < PIECE ? left : PIECE, have = 0;
		for (ssize_t n; have < want && (n = read(fd, b + have, want - have)) > 0;)
			have += n;
		if (have < want)
			break;	/* The sum will not fit */
		left -= have;
		if (have < PIECE) {	/* The last piece */
			size_t full = (have + 9 + 63) & ~63ul;
			memset(b + have, 0, full - have);
			b[have] = 0x80;
			for (int i = 0; i < 8; i++)
				b[full - 1 - i] = size * 8 >> 8 * i;
			have = full;
			end = 1;
		}
		for (size_t at = 0; at < have; at += 64) {
			unsigned w[64], s[8];
			for (int i = 0; i < 16; i++)
				w[i] = (unsigned)b[at + 4 * i] << 24 | b[at + 4 * i + 1] << 16 | b[at + 4 * i + 2] << 8 | b[at + 4 * i + 3];
			for (int i = 16; i < 64; i++)
				w[i] = w[i - 16] + w[i - 7] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3) + (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10);
			memcpy(s, h, sizeof s);
			for (int i = 0; i < 64; i++) {
				unsigned x = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
				unsigned y = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
				for (int j = 7; j; j--)
					s[j] = s[j - 1];
				s[4] += x;
				s[0] = x + y;
			}
			for (int i = 0; i < 8; i++)
				h[i] += s[i];
		}
	}
	close(fd);
	for (int i = 0; i < 8; i++)
		snprintf(hex + 8 * i, 9, "%08x", h[i]);
}
