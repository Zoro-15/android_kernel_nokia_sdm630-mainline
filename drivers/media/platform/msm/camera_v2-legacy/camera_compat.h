/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Linux 7.3 compatibility header for the msm-4.19 camera_v2-legacy and
 * vl53L0 drivers. Force-included only by camera_v2-legacy/Makefile and
 * vl53L0/Makefile so UAPI media headers stay untouched.
 */
#ifndef _CAMERA_COMPAT_H
#define _CAMERA_COMPAT_H

#include <linux/clk/qcom.h>
#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/ktime.h>
#include <linux/msm_kgsl.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/time32.h>
#include <linux/time64.h>
#include <linux/timekeeping.h>
#include <asm/cacheflush.h>
#include <media/v4l2-dev.h>

#define strlcpy(dst, src, size)		strscpy((dst), (src), (size))

/* Legacy time types used by unchanged UAPI/compat msmb_*.h headers */
#define timeval				__kernel_old_timeval
#define timespec			timespec64
#define compat_timeval			old_timeval32
#define get_monotonic_boottime(ts)	ktime_get_boottime_ts64(ts)

static inline void do_gettimeofday(struct __kernel_old_timeval *tv)
{
	struct timespec64 ts;

	ktime_get_real_ts64(&ts);
	tv->tv_sec = ts.tv_sec;
	tv->tv_usec = ts.tv_nsec / NSEC_PER_USEC;
}

#define dmac_flush_range(s, e) \
	dcache_clean_inval_poc((unsigned long)(s), (unsigned long)(e))

/* Legacy GPIO array struct used by include/soc/qcom/camera2.h */
struct gpio {
	unsigned int gpio;
	unsigned long flags;
	const char *label;
};

static inline void gpio_free_array(const struct gpio *array, size_t num)
{
	while (num--)
		gpio_free((array++)->gpio);
}

static const char * const cam_named_gpio_con_ids[] = {
	"mclk",
	"cam-reset",
	"vdig",
};

static const char * const cam_named_gpio_props[] = {
	"mclk-gpios",
	"cam-reset-gpios",
	"vdig-gpios",
};

static inline int of_gpio_count(const struct device_node *np)
{
	int n = of_count_phandle_with_args(np, "gpios", "#gpio-cells");
	int i, named = 0;

	if (n > 0)
		return n;

	for (i = 0; i < ARRAY_SIZE(cam_named_gpio_props); i++) {
		if (of_property_present(np, cam_named_gpio_props[i]))
			named++;
	}

	return named;
}

/*
 * Return the Linux GPIO number without holding the line. For named shared
 * camera GPIOs (mclk/cam-reset/vdig), resolve via gpiod_get() so Linux 7.3's
 * gpio-shared-proxy arbitrates access between eeprom and sensor nodes.
 */
static inline int of_get_gpio(const struct device_node *np, int index)
{
	struct of_phandle_args args;
	struct gpio_device *gdev;
	struct gpio_chip *gc;
	int ret, offset;

	if (of_count_phandle_with_args(np, "gpios", "#gpio-cells") <= 0) {
		struct platform_device *pdev;
		struct gpio_desc *desc;
		int i, seen = 0;

		for (i = 0; i < ARRAY_SIZE(cam_named_gpio_props); i++) {
			if (!of_property_present(np, cam_named_gpio_props[i]))
				continue;
			if (seen++ == index)
				break;
		}
		if (i >= ARRAY_SIZE(cam_named_gpio_props))
			return -ENOENT;

		pdev = of_find_device_by_node((struct device_node *)np);
		if (!pdev)
			return -EPROBE_DEFER;

		desc = gpiod_get(&pdev->dev, cam_named_gpio_con_ids[i],
				 GPIOD_ASIS);
		if (IS_ERR(desc)) {
			ret = PTR_ERR(desc);
			put_device(&pdev->dev);
			return ret;
		}

		ret = desc_to_gpio(desc);
		gpiod_put(desc);
		put_device(&pdev->dev);
		return ret;
	}

	ret = of_parse_phandle_with_args(np, "gpios", "#gpio-cells",
					 index, &args);
	if (ret)
		return ret;

	gdev = gpio_device_find_by_fwnode(of_fwnode_handle(args.np));
	if (!gdev) {
		of_node_put(args.np);
		return -EPROBE_DEFER;
	}

	gc = gpio_device_get_chip(gdev);
	offset = gc->of_xlate ? gc->of_xlate(gc, &args, NULL) : args.args[0];
	ret = offset < 0 ? offset : gc->base + offset;
	gpio_device_put(gdev);
	of_node_put(args.np);
	return ret;
}

/* V4L2 and IOMMU constants dropped upstream */
#define VFL_TYPE_GRABBER		VFL_TYPE_VIDEO
#define DOMAIN_ATTR_FAULT_MODEL_NO_STALL	0

#ifndef V4L2_PIX_FMT_SBGGR10DPCM6
#define V4L2_PIX_FMT_SBGGR10DPCM6	v4l2_fourcc('b', 'B', 'A', '6')
#define V4L2_PIX_FMT_SGBRG10DPCM6	v4l2_fourcc('b', 'G', 'A', '6')
#define V4L2_PIX_FMT_SGRBG10DPCM6	v4l2_fourcc('B', 'D', '1', '6')
#define V4L2_PIX_FMT_SRGGB10DPCM6	v4l2_fourcc('b', 'R', 'A', '6')
#endif

#endif /* _CAMERA_COMPAT_H */
