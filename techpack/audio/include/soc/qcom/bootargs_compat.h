/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _TECHPACK_BOOTARGS_COMPAT_H
#define _TECHPACK_BOOTARGS_COMPAT_H

#include <linux/of.h>
#include <linux/string.h>

static inline const char *techpack_audio_bootargs(void)
{
	static char buf[2048];
	static bool initialized;

	if (!initialized) {
		struct device_node *chosen = of_find_node_by_path("/chosen");
		const char *args = NULL;

		if (chosen) {
			if (!of_property_read_string(chosen, "bootargs", &args) && args)
				strscpy(buf, args, sizeof(buf));
			of_node_put(chosen);
		}
		initialized = true;
	}
	return buf;
}

#endif /* _TECHPACK_BOOTARGS_COMPAT_H */
