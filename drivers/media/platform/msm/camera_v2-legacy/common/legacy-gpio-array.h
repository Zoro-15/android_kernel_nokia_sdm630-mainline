/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _CAM_LEGACY_GPIO_ARRAY_H
#define _CAM_LEGACY_GPIO_ARRAY_H

#include <linux/errno.h>
#include <linux/gpio.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/types.h>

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
	size_t i;

	for (i = 0; i < num; i++, array++)
		gpio_free(array->gpio);
}

static inline int msm_legacy_of_gpio_count(const struct device_node *np)
{
	int cnt = of_count_phandle_with_args(np, "gpios", "#gpio-cells");

	return cnt < 0 ? 0 : cnt;
}

static inline int msm_legacy_of_get_gpio(const struct device_node *np, int index)
{
	return of_get_named_gpio(np, "gpios", index);
}

#endif /* _CAM_LEGACY_GPIO_ARRAY_H */
