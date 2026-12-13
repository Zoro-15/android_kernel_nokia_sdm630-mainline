// SPDX-License-Identifier: GPL-2.0-only
/*
 * /dev/sensors for the Qualcomm sensor daemon (sensors.qti) on sdm630/660.
 *
 * Adapted from the timer part of drivers/sensors/sensors_ssc.c in the
 * downstream msm-4.9/4.19 kernel. Copyright (c) 2012-2018, The Linux Foundation.
 */

#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/ioctl.h>
#include <linux/math64.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <clocksource/arm_arch_timer.h>

#define DSPS_IOCTL_MAGIC		'd'
#define DSPS_IOCTL_READ_SLOW_TIMER	_IOR(DSPS_IOCTL_MAGIC, 3, unsigned int *)
#define DSPS_IOCTL_READ_SLOW_TIMER32	_IOR(DSPS_IOCTL_MAGIC, 3, compat_uptr_t)

/*
 * 19.2 MHz QTimer ticks to 32768 Hz: x * 32768 / 19200000 = (x << 4) / 0x249f.
 */
#define QTICK_DIV_FACTOR		0x249f

static u32 sns_read_qtimer(void)
{
	return (u32)div_u64(arch_timer_read_counter() << 4, QTICK_DIV_FACTOR);
}

static long sensors_ssc_ioctl(struct file *file, unsigned int cmd,
			      unsigned long arg)
{
	switch (cmd) {
	case DSPS_IOCTL_READ_SLOW_TIMER:
	case DSPS_IOCTL_READ_SLOW_TIMER32:
		return put_user(sns_read_qtimer(), (u32 __user *)arg);
	default:
		return -EINVAL;
	}
}

static long sensors_ssc_compat_ioctl(struct file *file, unsigned int cmd,
				     unsigned long arg)
{
	return sensors_ssc_ioctl(file, cmd, (unsigned long)compat_ptr(arg));
}

static const struct file_operations sensors_ssc_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= sensors_ssc_ioctl,
	.compat_ioctl	= sensors_ssc_compat_ioctl,
};

static struct miscdevice sensors_ssc_dev = {
	.minor	= MISC_DYNAMIC_MINOR,
	.name	= "sensors",
	.fops	= &sensors_ssc_fops,
};

module_misc_device(sensors_ssc_dev);

MODULE_DESCRIPTION("Qualcomm sensor daemon timer interface (/dev/sensors)");
MODULE_LICENSE("GPL");
