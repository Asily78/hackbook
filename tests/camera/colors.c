// SPDX-License-Identifier: GPL-3.0-or-later
/* The colours of system/camera.c against the definitions of BT.709 and BT.601. sh tests/camera/colors.sh */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hd;
#include "colors.h"	/* Cut out of system/camera.c by colors.sh */

static int near(double want, int is) { want = want < 0 ? 0 : want > 255 ? 255 : want; return fabs(want - is) <= 1.01; }

int main(void)
{
	long bad = 0, all = 0;
	for (hd = 0; hd < 2; hd++)
		for (int y = 0; y < 256; y += 3)
			for (int u = 0; u < 256; u += 3)
				for (int v = 0; v < 256; v += 3) {
					double kr = hd ? .2126 : .299, kb = hd ? .0722 : .114, l = (y - 16) / 219., b = (u - 128) / 224., r = (v - 128) / 224.;
					double R = l + 2 * (1 - kr) * r, B = l + 2 * (1 - kb) * b, G = (l - kr * R - kb * B) / (1 - kr - kb), Y = .299 * R + .587 * G + .114 * B;
					unsigned char p[4 * 24];
					for (int i = 0; i < 24; i++)
						p[4 * i] = y, p[4 * i + 1] = u, p[4 * i + 2] = 255 - y, p[4 * i + 3] = v;
					colors(p, 24);
					for (int i = 0; i < 24; i++, all++)
						bad += !near(Y * 255, p[4 * i]) || !near((B - Y) / 1.772 * 255 + 128, p[4 * i + 1]) || !near((R - Y) / 1.402 * 255 + 128, p[4 * i + 3]);
				}
	/* A row of a real picture: every point is different */
	for (int n = 1; n < 2000; n++) {
		unsigned char p[4 * 100], q[4 * 100];
		int pairs = 1 + n % 100;
		hd = n & 1;
		for (int i = 0; i < 4 * pairs; i++)
			p[i] = q[i] = rand();
		colors(p, pairs);
		for (int i = 0; i < pairs; i++, all++) {
			colors(q + 4 * i, 1);
			bad += !!memcmp(p + 4 * i, q + 4 * i, 4);
		}
	}
	unsigned char w[4] = { 235, 128, 16, 128 };
	hd = 1;
	colors(w, 1);
	bad += w[0] != 255 || w[1] != 128 || w[2] != 0 || w[3] != 128;
	printf("%s: %ld of %ld are wrong\n", bad ? "FAIL" : "PASS", bad, all);
	return !!bad;
}
