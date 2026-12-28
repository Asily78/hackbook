// SPDX-License-Identifier: GPL-2.0-only
/*
 * The USB camera that own-camera puts on the virtual host controller is a program on this machine. While the machine goes to
 * sleep the program stands still and cannot answer, and the controller refuses to sleep with a device on it. There is no
 * hardware behind either of them, so both are left out of sleep.
 *
 * The controller also says that it only reaches the first 4 GB of memory, like any device that says nothing about it. A Mac has
 * no memory there, and then no picture finds a place to be received. A program reaches all of it.
 */
#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/usb.h>
#include <linux/usb/hcd.h>

static int own_camera_seen(struct notifier_block *nb, unsigned long what, void *data)
{
	struct usb_device *udev = data;
	struct device *controller;

	if (what != USB_DEVICE_ADD)
		return NOTIFY_DONE;
	controller = udev->bus->controller;
	if (strcmp(dev_driver_string(controller), "vhci_hcd"))
		return NOTIFY_DONE;

	if (dma_coerce_mask_and_coherent(udev->bus->sysdev, DMA_BIT_MASK(64)))
		dev_warn(controller, "no memory for pictures\n");
	dev_pm_syscore_device(controller, true);
	dev_pm_syscore_device(&udev->dev, true);
	usb_disable_autosuspend(udev);
	for (int i = 0; udev->actconfig && i < udev->actconfig->desc.bNumInterfaces; i++)
		dev_pm_syscore_device(&udev->actconfig->interface[i]->dev, true);
	return NOTIFY_OK;
}

static struct notifier_block own_camera_nb = { .notifier_call = own_camera_seen };

static int __init own_camera_init(void)
{
	usb_register_notify(&own_camera_nb);
	return 0;
}
module_init(own_camera_init);

static void __exit own_camera_exit(void)
{
	usb_unregister_notify(&own_camera_nb);
}
module_exit(own_camera_exit);

MODULE_DESCRIPTION("What the camera of own-camera needs from the kernel");
MODULE_LICENSE("GPL");
