// SPDX-License-Identifier: GPL-2.0-only
/* Test only: a trackpad and a keyboard like those of the Mac. What is written to /dev/padtest comes from the trackpad,
 * as one frame per write; a single byte is a key of the keyboard. */
#include <linux/hid.h>
#include <linux/input.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/platform_device.h>

static struct hid_device *pad;
static struct input_dev *keys, *lid;
static struct platform_device *home, *board;
static const u8 desc[] = {5, 1, 9, 2, 0xa1, 1, 0x85, 2, 5, 9, 0x19, 1, 0x29, 3, 0x15, 0, 0x25, 1, 0x95, 8, 0x75, 1, 0x81, 2,
	5, 1, 9, 0x30, 9, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 8, 0x95, 2, 0x81, 6, 0xc0};

static int parse(struct hid_device *h) { return hid_parse_report(h, desc, sizeof(desc)); }
static int start(struct hid_device *h) { return 0; }
static void stop(struct hid_device *h) { }
static int request(struct hid_device *h, unsigned char number, __u8 *b, size_t len, unsigned char type, int what)
{
	static const u8 size[] = {0xd9, 0xa2, 0x2f, 0, 0, 0xf0, 0x1c, 0, 0, 0xf4, 0xe8, 0x38, 0xff, 0x64, 0x19, 0xe8, 0x1c};

	if (number != 0xd9 || what != HID_REQ_GET_REPORT || len < sizeof(size))
		return -EIO;
	memcpy(b, size, sizeof(size));
	return sizeof(size);
}
static const struct hid_ll_driver ll = {.parse = parse, .start = start, .stop = stop, .open = start, .close = stop, .raw_request = request};

static ssize_t frame(struct file *f, const char __user *from, size_t n, loff_t *at)
{
	u8 *b;

	if (n > 1024)
		return -EINVAL;
	b = memdup_user(from, n);
	if (IS_ERR(b))
		return PTR_ERR(b);
	if (n == 1) {
		input_report_key(keys, b[0], 1);
		input_sync(keys);
		input_report_key(keys, b[0], 0);
		input_sync(keys);
	} else {
		hid_input_report(pad, HID_INPUT_REPORT, b, n, 1);
	}
	kfree(b);
	return n;
}
static const struct file_operations ops = {.owner = THIS_MODULE, .write = frame};
static struct miscdevice dev = {.minor = MISC_DYNAMIC_MINOR, .name = "padtest", .fops = &ops, .mode = 0666};

static int __init padtest_init(void)
{
	home = platform_device_register_simple("padtest", -1, NULL, 0);
	board = platform_device_register_simple("keytest", -1, NULL, 0);	/* A device of its own, as in the Mac */
	keys = input_allocate_device();
	keys->name = "Test keyboard";
	keys->id.bustype = BUS_HOST;
	keys->dev.parent = &board->dev;
	input_set_capability(keys, EV_KEY, KEY_KBDILLUMUP);
	input_set_capability(keys, EV_KEY, KEY_KBDILLUMDOWN);
	for (int i = 1; i < 120; i++)
		input_set_capability(keys, EV_KEY, i);
	if (input_register_device(keys))
		return -ENODEV;
	lid = input_allocate_device();	/* Open */
	lid->name = "Test lid";
	lid->id.bustype = BUS_HOST;
	input_set_capability(lid, EV_SW, SW_LID);
	if (input_register_device(lid))
		return -ENODEV;
	pad = hid_allocate_device();
	if (IS_ERR(pad))
		return PTR_ERR(pad);
	pad->ll_driver = &ll;
	pad->bus = BUS_HOST;
	pad->vendor = 0x05ac;
	pad->product = 0x0359;
	pad->type = HID_TYPE_SPI_MOUSE;
	pad->dev.parent = &home->dev;
	strscpy(pad->name, "Apple MTP multi-touch", sizeof(pad->name));
	misc_register(&dev);
	return hid_add_device(pad);
}
module_init(padtest_init);
MODULE_DESCRIPTION("Test only: a pretended trackpad");
MODULE_LICENSE("GPL");
