/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Compatibility header for the msm-4.19 camera_v2-legacy stack on Linux 6.18.
 * Derived from moto-sdm660's audio_k612_compat.h (473a50e3a91b, 7deda1166ba0)
 * and updated for Linux 6.18 removed headers/helpers.
 * Force-included by camera_v2-legacy/Makefile and vl53L0/Makefile only.
 */
#ifndef _CAM_K618_COMPAT_H
#define _CAM_K618_COMPAT_H

#include <linux/kconfig.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/of_device.h>
#include <linux/compat.h>
#include <linux/uaccess.h>
#include <linux/platform_device.h>
#include <linux/gpio.h>
#include <linux/gpio/driver.h>
#include <linux/gpio/consumer.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pinctrl/pinctrl.h>
#include <linux/pm_qos.h>
#include <linux/time64.h>
#include <linux/ktime.h>
#include <linux/timekeeping.h>
#include <linux/strlcpy_compat.h>
#include <linux/dma-mapping.h>
#include <linux/dma-buf.h>
#include <linux/iosys-map.h>
#include <linux/clk.h>
#include <linux/clk/qcom.h>
#include <asm/cacheflush.h>
#include <media/v4l2-dev.h>

#ifndef VERIFY_WRITE
#define VERIFY_READ	0
#define VERIFY_WRITE	1
#endif

#ifndef kzfree
#define kzfree(p)	kfree_sensitive(p)
#endif

/* old time structures */
#define timeval		__kernel_old_timeval
#define timespec	timespec64
#define ktime_to_timespec(k)	ktime_to_timespec64(k)
#define getnstimeofday(ts)	ktime_get_real_ts64(ts)
#define do_gettimeofday(tv)	do { \
		struct timespec64 __ts; ktime_get_real_ts64(&__ts); \
		(tv)->tv_sec = __ts.tv_sec; \
		(tv)->tv_usec = __ts.tv_nsec / NSEC_PER_USEC; } while (0)

#define ktime_get_ts(ts)		ktime_get_ts64(ts)
#define ktime_get_real_ts(ts)		ktime_get_real_ts64(ts)
#define getrawmonotonic(ts)		ktime_get_raw_ts64(ts)
#define get_monotonic_boottime(ts)	ktime_get_boottime_ts64(ts)

#ifndef _AUDIO_COMPAT_TIMEVAL
#define _AUDIO_COMPAT_TIMEVAL
typedef s32 compat_time_t;
struct compat_timeval {
	compat_time_t	tv_sec;
	s32		tv_usec;
};
#endif

/* pm_qos (CPU DMA latency) became cpu_latency_qos */
#ifndef PM_QOS_CPU_DMA_LATENCY
#define PM_QOS_CPU_DMA_LATENCY	0
#endif

#define pm_qos_add_request(req, class, value)	cpu_latency_qos_add_request(req, value)
#define pm_qos_update_request(req, value)	cpu_latency_qos_update_request(req, value)
#define pm_qos_remove_request(req)		cpu_latency_qos_remove_request(req)
#define pm_qos_request_active(req)		cpu_latency_qos_request_active(req)
#define PM_QOS_REQ_AFFINE_CORES	0

/* msm-4.x DMA attributes that have no equivalent: ignored */
#ifndef DMA_ATTR_FORCE_NON_COHERENT_COMPAT
#define DMA_ATTR_FORCE_NON_COHERENT_COMPAT
#ifndef DMA_ATTR_EXEC_MAPPING
#define DMA_ATTR_EXEC_MAPPING		0
#endif
#define DMA_ATTR_FORCE_NON_COHERENT	0
#define DMA_ATTR_DELAYED_UNMAP		0
#define DMA_ATTR_SKIP_ZEROING		0
#define DMA_ATTR_IOMMU_USE_UPSTREAM_HINT	0
#define DMA_ATTR_FORCE_COHERENT		0
#endif

#define devm_ioremap_nocache(dev, off, size)	devm_ioremap(dev, off, size)
#define ioremap_nocache(off, size)		ioremap(off, size)

/* msm camera legacy kernel APIs */
#define dmac_flush_range(s, e)	dcache_clean_inval_poc((unsigned long)(s), (unsigned long)(e))

#ifndef _CAM_LEGACY_GPIO_ARRAY_COMPAT
#define _CAM_LEGACY_GPIO_ARRAY_COMPAT
struct gpio {
	unsigned gpio;
	unsigned long flags;
	const char *label;
};

static inline int gpio_request_array(const struct gpio *array, size_t num)
{
	size_t i;
	int err;

	for (i = 0; i < num; i++, array++) {
		err = gpio_request_one(array->gpio, array->flags, array->label);
		if (err)
			goto err_free;
	}
	return 0;

err_free:
	while (i--)
		gpio_free((--array)->gpio);
	return err;
}

static inline void gpio_free_array(const struct gpio *array, size_t num)
{
	while (num--)
		gpio_free((array++)->gpio);
}
#endif

#define VFL_TYPE_GRABBER	VFL_TYPE_VIDEO
#ifndef V4L2_PIX_FMT_SBGGR10DPCM6
#define V4L2_PIX_FMT_SBGGR10DPCM6 v4l2_fourcc('b', 'B', 'A', '6')
#define V4L2_PIX_FMT_SGBRG10DPCM6 v4l2_fourcc('b', 'G', 'A', '6')
#define V4L2_PIX_FMT_SGRBG10DPCM6 v4l2_fourcc('B', 'D', '1', '6')
#define V4L2_PIX_FMT_SRGGB10DPCM6 v4l2_fourcc('b', 'R', 'A', '6')
#endif
#define DOMAIN_ATTR_FAULT_MODEL_NO_STALL	0
struct iommu_domain;
static inline int iommu_domain_set_attr(struct iommu_domain *d, int attr, void *data) { return 0; }

static inline int of_gpio_count(const struct device_node *np)
{
	int n = of_count_phandle_with_args(np, "gpios", "#gpio-cells");

	return n < 0 ? 0 : n;
}

/*
 * msm-4.19 of_get_gpio() only returns the number of the GPIO without
 * requesting the line so shared sensor/actuator/eeprom/ir_cut lookups
 * do not fail with -EBUSY.
 */
static inline int of_get_gpio(const struct device_node *np, int index)
{
	struct of_phandle_args args;
	struct gpio_device *gdev;
	struct gpio_chip *gc;
	int ret, offset;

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

/* msm camera: KGSL frequency limits API (provided by kgsl_pwrctrl.c when CONFIG_QCOM_KGSL=y, else cam_stubs.c) */
#include <linux/msm_kgsl.h>

#endif
