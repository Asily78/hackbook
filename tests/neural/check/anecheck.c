// SPDX-License-Identifier: GPL-2.0-only
/* Would the driver take the programs in neural.bin? The checks of its LOAD that need no engine. sh run.sh */
#include <linux/module.h>
#include <linux/slab.h>
#include "ane_h16_hwx.h"
#include "ane_h16_program.h"

asm(".pushsection .rodata\n.balign 8\nneural: .incbin \"" NEURAL "\"\nneural_end:\n.popsection");
extern const u8 neural[], neural_end[];
struct model { u32 program, table[4], in, out, millions; u64 right; };

static int __init check(void)
{
	const u8 *b = neural + 16;
	int bad = 0;

	for (int k = 0; k < *(const u32 *)(neural + 8); k++) {
		const struct model *m = (const void *)b;
		const u8 *program = (const u8 *)(m + 1);
		const void *aux[ANE_H16_AUX_COUNT];
		size_t size[ANE_H16_AUX_COUNT];
		struct ane_h16_hwx_snapshot s = {};
		struct ane_h16_hwx *h = kzalloc(sizeof(*h), GFP_KERNEL);
		struct ane_h16_process_binding *binds = kcalloc(ANE_H16_SURFACES_MAX + 1, sizeof(*binds), GFP_KERNEL);
		unsigned int count = 0;
		int r[5] = { 1, 1, 1, 1, 1 };

		b = program + ALIGN(m->program, 8);
		for (int i = 0; i < 4; i++) {
			aux[i] = b;
			size[i] = m->table[i];
			b += ALIGN(m->table[i], 8);
		}
		r[0] = ane_h16_hwx_validate(program, m->program, h);
		r[1] = ane_h16_hwx_snapshot_create(program, m->program, &s);
		if (!r[0] && !r[1]) {
			r[2] = ane_h16_fixed_sections_validate(h, aux, size);
			r[3] = ane_h16_process_bindings(h, aux[0], size[0], binds, &count, binds + ANE_H16_SURFACES_MAX);
			if (!r[3])
				r[4] = ane_h16_operation_validate(&s, h, aux[1], size[1], binds, count, binds + ANE_H16_SURFACES_MAX);
			for (int i = 0; i < h->surface_count; i++)
				pr_info("anecheck: surface %d direction %u, %llu bytes, answer %u\n", i, h->surfaces[i].direction, binds[i].bytes, h->surfaces[i].direction == 1 ? m->in : m->out);
		}
		pr_info("anecheck: network %d: program %d, copy %d, fixed tables %d, buffers %d, operation %d\n", k + 1, r[0], r[1], r[2], r[3], r[4]);
		bad |= r[0] | r[1] | r[2] | r[3] | r[4];
		ane_h16_hwx_snapshot_destroy(&s);
		kfree(binds);
		kfree(h);
	}
	pr_info("anecheck: %s\n", bad ? "FAIL" : b == neural_end ? "PASS" : "FAIL, wrong size");
	return -ENODEV;
}
module_init(check);
MODULE_DESCRIPTION("Checks compiled programs for the Neural Engine");
MODULE_LICENSE("GPL");
