// SPDX-License-Identifier: GPL-2.0-only
/*
 * The keyboard light: one level, set by the system. Android only finds a light that
 * belongs to a keyboard, and the light of the MacBook hangs on a timer chip of its own. This gives the built-in
 * keyboard its light back and passes the level on to the LED with the trigger "own-keylight".
 */
#include <linux/hid.h>
#include <linux/input.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/slab.h>

struct light {
	struct input_handle handle;
	struct led_classdev led;
	struct work_struct work;
	char name[48];
};

static unsigned int level;	/* What the LED gets */
static struct led_trigger trigger;

/* Eyes see small steps in the dark, so the low levels lie closer together */
static void set(struct led_classdev *led, enum led_brightness b)
{
	WRITE_ONCE(level, b ? max(1u, DIV_ROUND_UP((unsigned int)b * b, 255)) : 0);
	led_trigger_event(&trigger, level);
}

static int joined(struct led_classdev *led)
{
	if (led->brightness_set == set)	/* Our own light would call itself without end */
		return -EINVAL;
	led_set_brightness(led, READ_ONCE(level));
	return 0;
}

static struct led_trigger trigger = {.name = "own-keylight", .activate = joined};

static void add(struct work_struct *w)
{
	struct light *l = container_of(w, struct light, work);

	if (led_classdev_register(l->handle.dev->dev.parent, &l->led))
		l->led.dev = NULL;	/* It holds an error then */
}

static bool built_in(struct input_handler *handler, struct input_dev *dev)
{
	return dev->id.bustype == BUS_HOST && test_bit(KEY_SPACE, dev->keybit) && dev->dev.parent;
}

static int connect(struct input_handler *handler, struct input_dev *dev, const struct input_device_id *id)
{
	struct light *l = kzalloc(sizeof(*l), GFP_KERNEL);
	int ret;

	if (!l)
		return -ENOMEM;
	l->handle.dev = dev;
	l->handle.handler = handler;
	l->handle.name = "own-keylight";
	snprintf(l->name, sizeof(l->name), "%s:white:kbd_backlight", dev_name(&dev->dev));
	l->led.name = l->name;
	l->led.max_brightness = 255;
	l->led.brightness_set = set;
	l->led.flags = LED_CORE_SUSPENDRESUME;
	INIT_WORK(&l->work, add);
	ret = input_register_handle(&l->handle);
	if (ret)
		kfree(l);
	else
		schedule_work(&l->work);	/* Not under the lock of the input devices */
	return ret;
}

static void disconnect(struct input_handle *handle)
{
	struct light *l = container_of(handle, struct light, handle);

	cancel_work_sync(&l->work);
	if (l->led.dev)
		led_classdev_unregister(&l->led);
	input_unregister_handle(handle);
	kfree(l);
}

static const struct input_device_id ids[] = {
	{ .flags = INPUT_DEVICE_ID_MATCH_EVBIT, .evbit = { BIT_MASK(EV_KEY) } },
	{ }
};

static struct input_handler handler = {
	.match = built_in, .connect = connect, .disconnect = disconnect, .name = "own-keylight", .id_table = ids,
};

static int __init start(void)
{
	int ret = led_trigger_register(&trigger);

	if (ret)
		return ret;
	ret = input_register_handler(&handler);
	if (ret)
		led_trigger_unregister(&trigger);
	return ret;
}

static void __exit stop(void)
{
	input_unregister_handler(&handler);
	led_trigger_unregister(&trigger);
}
module_init(start);
module_exit(stop);
MODULE_DESCRIPTION("Keyboard light of the MacBook for Android");
MODULE_LICENSE("GPL");
