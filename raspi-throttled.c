// SPDX-License-Identifier: GPL-2.0-only
#include <linux/bits.h>
#include <linux/device.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <soc/bcm2835/raspberrypi-firmware.h>

#define PROPERTY_RESPONSE_BIT	BIT(31)

static struct device *firmware_dev;

/* The caller holds firmware_dev's device lock through rpi_firmware_put(). */
static struct rpi_firmware *throttled_firmware_get(void)
{
	if (!device_is_bound(firmware_dev) ||
	    strcmp(firmware_dev->driver->name, "raspberrypi-firmware"))
		return NULL;

	return rpi_firmware_get(firmware_dev->of_node);
}

static ssize_t throttled_show(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	struct {
		struct rpi_firmware_property_tag_header header;
		u32 value;
	} query = {
		.header = {
			.tag = RPI_FIRMWARE_GET_THROTTLED,
			.buf_size = sizeof(u32),
		},
		.value = 0, /* Do not request clearing sticky bits. */
	};
	struct rpi_firmware *fw;
	int ret;

	/* Exclude firmware driver unbind while the mailbox is in use. */
	device_lock(firmware_dev);
	fw = throttled_firmware_get();
	if (!fw) {
		device_unlock(firmware_dev);
		return -ENODEV;
	}

	ret = rpi_firmware_property_list(fw, &query, sizeof(query));
	rpi_firmware_put(fw);
	device_unlock(firmware_dev);
	if (ret)
		return ret;

	/* A successful mailbox transaction may still ignore this tag. */
	if (query.header.tag != RPI_FIRMWARE_GET_THROTTLED)
		return -EIO;
	if (!(query.header.req_resp_size & PROPERTY_RESPONSE_BIT))
		return -EOPNOTSUPP;
	if ((query.header.req_resp_size & ~PROPERTY_RESPONSE_BIT) < sizeof(query.value))
		return -EIO;

	return sysfs_emit(buf, "0x%08x\n", query.value);
}

static struct kobj_attribute throttled_attr = __ATTR_RO(throttled);

static struct attribute *throttled_attrs[] = {
	&throttled_attr.attr,
	NULL,
};

static const struct attribute_group throttled_group = {
	.name = "raspi-throttled",
	.attrs = throttled_attrs,
};

static int __init raspi_throttled_init(void)
{
	struct platform_device *pdev;
	struct device_node *node;
	struct rpi_firmware *fw;
	int ret;

	node = rpi_firmware_find_node();
	if (!node)
		return -ENODEV;

	pdev = of_find_device_by_node(node);
	of_node_put(node);
	if (!pdev)
		return -ENODEV;

	firmware_dev = &pdev->dev;
	device_lock(firmware_dev);
	fw = throttled_firmware_get();
	if (!fw) {
		device_unlock(firmware_dev);
		ret = -ENODEV;
		goto put_device;
	}
	rpi_firmware_put(fw);
	device_unlock(firmware_dev);

	ret = sysfs_create_group(kernel_kobj, &throttled_group);
	if (!ret)
		return 0;

put_device:
	put_device(firmware_dev);
	return ret;
}

static void __exit raspi_throttled_exit(void)
{
	/* Wait for active show callbacks before dropping the device reference. */
	sysfs_remove_group(kernel_kobj, &throttled_group);
	put_device(firmware_dev);
}

module_init(raspi_throttled_init);
module_exit(raspi_throttled_exit);

MODULE_DESCRIPTION("Read-only Raspberry Pi firmware throttling status");
MODULE_LICENSE("GPL v2");
