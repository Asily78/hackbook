// SPDX-License-Identifier: GPL-2.0-only
/*
 * Keeps the USB-C ports to data and power for this start. The boot loader hands over the two display processors for
 * external monitors, and the ports wait for the display driver because of them. init.c loads this module when they are not
 * to be used: they leave the device tree, and the ports go on without them.
 */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

static struct of_changeset change;
static struct platform_device *done;

/* It belongs to the tree from now on, also when this module is gone, so nothing in it points back here */
static struct property *off(void)
{
	struct property *p = kzalloc(sizeof(*p), GFP_KERNEL);

	if (!p)
		return NULL;
	p->name = kstrdup("status", GFP_KERNEL);
	p->value = kstrdup("disabled", GFP_KERNEL);
	p->length = sizeof("disabled");
	if (p->name && p->value)
		return p;
	kfree(p->name);
	kfree(p->value);
	kfree(p);
	return NULL;
}

static int leave(struct device_node *np)
{
	struct property *p;

	if (!of_device_is_available(np))
		return 0;
	p = off();
	return p ? of_changeset_update_property(&change, np, p) : -ENOMEM;
}

static int nothing(struct platform_device *pdev)
{
	return 0;
}

static struct platform_driver driver = {.driver = {.name = "own-monitors"}};

static int __init own_monitors_init(void)
{
	struct device_node *np, *routes;
	int ret = 0, found = 0;

	of_changeset_init(&change);
	for_each_compatible_node(np, NULL, "apple,t8142-dcpext") {
		if (!of_device_is_available(np))
			continue;
		found++;
		routes = of_get_child_by_name(np, "typec-routes");
		if (routes) {
			for_each_child_of_node_scoped(routes, route)
				ret = ret ?: leave(route);
			of_node_put(routes);
		}
		ret = ret ?: leave(np);
	}
	ret = ret ?: of_changeset_apply(&change);
	if (ret) {
		of_changeset_destroy(&change);
		return ret;
	}
	pr_info("own_monitors: %d display processors left out\n", found);
	/* A driver that finds its device lets everything that waits try again */
	done = platform_create_bundle(&driver, nothing, NULL, 0, NULL, 0);
	if (IS_ERR(done)) {	/* This module goes away again, so its changes do, too */
		of_changeset_revert(&change);
		of_changeset_destroy(&change);
	}
	return PTR_ERR_OR_ZERO(done);
}
module_init(own_monitors_init);

MODULE_DESCRIPTION("Leaves the external display processors out of this start");
MODULE_LICENSE("GPL");
