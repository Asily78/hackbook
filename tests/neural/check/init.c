/* The only program of the test: loads the modules and turns the machine off */
#include <sys/reboot.h>
int main(void)
{
	static const char *const m[] = {"ane_fw_pages", "ane_h16_hwx", "ane_h16_preload", "ane_h16_load", "ane_h16_program", "anecheck"};
	for (unsigned int i = 0; i < 6; i++) {
		char p[64];
		snprintf(p, sizeof p, "/%s.ko", m[i]);
		int f = open(p, O_RDONLY);
		if (syscall(__NR_finit_module, f, "", 0) && i < 5)
			printf("%s did not load %d\n", m[i], errno);
	}
	reboot(RB_POWER_OFF);
	return 0;
}
