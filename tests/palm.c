/* Runs the rules of the trackpad on the Mac: a finger that presses hard stays a finger, a palm stays a palm.
   mkdir -p work/t/inc/linux; touch work/t/inc/linux/types.h work/t/inc/linux/string.h
   cc -w -Iwork/t/inc -Iwork/linux/drivers/hid tests/palm.c -o work/t/palm && work/t/palm */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "trackpad-click.h"
#include "trackpad-touch.h"
static PAD p; static CLICK k; static uint64_t ms; static int bad;
static void put(uint8_t *f, int v) { f[0] = v, f[1] = v >> 8; }
/* One frame with one contact. Is it still a finger? */
static int frame(int state, int kind, int size, int button)
{
	uint8_t f[68] = {0}, out[PAD_REPORT], *r = f + 38;
	CLICK_EVENT e;
	f[0] = 0x75, f[22] = 1, f[23] = button, r[0] = 5, r[1] = state, r[2] = kind;
	put(r + 4, 100), put(r + 6, 3500), put(r + 12, size * 2), put(r + 14, size * 2), put(r + 18, size), put(r + 20, size * 9 / 10), put(r + 26, 60);
	ms += 8;
	PadFrame(&p, &k, f, sizeof f, ms, ms * 10, out, &e);
	for (int s = 0; s < PAD_SLOTS; s++) if (p.slot[s].used && p.slot[s].id == 5) return !p.slot[s].palm;
	return -1;
}
static int run(int n, int state, int kind, int size, int button) { int a = 1; while (n--) a = frame(state, kind, size, button); return a; }
static void fresh(void) { PadDefaults(&p); p.palms = 1; ms += 5000; frame(3, 2, 300, 0); }
static void check(const char *what, int is, int want) { printf("%s %s\n", is == want ? "ok  " : "FAIL", what); bad |= is != want; }
int main(void)
{
	fresh(); run(40, 4, 2, 550, 0); run(4, 4, 2, 1300, 0); run(20, 4, 2, 1700, 1); check("a finger that presses hard", run(20, 4, 2, 700, 0), 1);
	fresh(); run(6, 4, 2, 550, 0); run(20, 4, 7, 1500, 1); check("a quick press with a flat thumb", run(20, 4, 2, 700, 0), 1);
	fresh(); check("a palm lands", run(20, 4, 7, 1400, 0), 0);
	fresh(); run(3, 4, 2, 600, 0); check("a palm that lands softly", run(20, 4, 2, 1400, 0), 0);
	fresh(); run(60, 4, 2, 600, 0); check("a finger that becomes a whole hand", run(20, 4, 2, 1700, 0), 0);
	fresh(); run(10, 4, 7, 1400, 0); check("a palm that presses", run(20, 4, 7, 1400, 1), 0);
	fresh(); run(60, 4, 2, 600, 1); check("a hand on a pressed trackpad", run(20, 4, 7, 2300, 1), 0);
	return bad;
}
