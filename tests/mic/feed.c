// SPDX-License-Identifier: GPL-3.0-or-later
// Plays a counter into the loop that stands for the microphones in tests/mac, in the format of the real ones: feed SECONDS
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
enum { RATE = 48000, CHANNELS = 3, PERIOD = 480 };
static void set(struct snd_pcm_hw_params *p, int what, unsigned v)
{
	struct snd_interval *i = &p->intervals[what - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
	i->min = i->max = v; i->integer = 1;
}
static void pick(struct snd_pcm_hw_params *p, int what, unsigned bit)
{
	struct snd_mask *m = &p->masks[what - SNDRV_PCM_HW_PARAM_FIRST_MASK];
	memset(m->bits, 0, sizeof m->bits); m->bits[bit / 32] = 1u << bit % 32;
}
int main(int c, char **v)
{
	int f = open("/dev/snd/pcmC0D1p", O_RDWR);
	struct snd_pcm_hw_params p; memset(&p, 0xff, sizeof p);
	p.flags = 0; p.rmask = ~0u; p.cmask = 0; p.info = ~0u;
	for (int i = 0; i < SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL + 1; i++) { memset(&p.intervals[i], 0, sizeof p.intervals[i]); p.intervals[i].max = UINT_MAX; }
	pick(&p, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED); pick(&p, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_FLOAT_LE);
	pick(&p, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
	set(&p, SNDRV_PCM_HW_PARAM_RATE, RATE); set(&p, SNDRV_PCM_HW_PARAM_CHANNELS, CHANNELS);
	set(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PERIOD); set(&p, SNDRV_PCM_HW_PARAM_PERIODS, 16);
	if (f < 0 || ioctl(f, SNDRV_PCM_IOCTL_HW_PARAMS, &p) || ioctl(f, SNDRV_PCM_IOCTL_PREPARE)) { perror("feed"); return 1; }
	static float b[PERIOD][CHANNELS]; unsigned n = 0;
	for (int i = 0; i < atoi(v[1]) * RATE / PERIOD; i++) {
		for (int k = 0; k < PERIOD; k++, n++) for (int j = 0; j < CHANNELS; j++) b[k][j] = (float)(n % (1 << 20) + 1) / (1 << 21);	// Never 0: that is what Android inserts
		struct snd_xferi x = { .buf = b, .frames = PERIOD };
		if (ioctl(f, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x)) { if (errno != EPIPE) { perror("feed"); return 1; } ioctl(f, SNDRV_PCM_IOCTL_PREPARE); }
	}
}
