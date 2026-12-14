/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __SUBSYS_RESTART_H
#define __SUBSYS_RESTART_H

#include <linux/platform_device.h>
#include <soc/qcom/msm_subsystem_compat.h>
#include <soc/qcom/subsystem_notif.h>

#define SUBSYS_MODEM	"modem"

static inline void *subsystem_get(const char *name)
{
	return NULL;
}

static inline void *subsystem_get_with_fwname(const char *name,
						const char *fw_name)
{
	return NULL;
}

static inline void subsystem_put(void *subsystem)
{
}

struct subsys_device;

static inline int subsystem_restart_dev(struct subsys_device *dev)
{
	return 0;
}

#endif
