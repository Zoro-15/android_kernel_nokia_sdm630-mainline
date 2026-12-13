/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _SUBSYS_NOTIFIER_H
#define _SUBSYS_NOTIFIER_H

#include <linux/err.h>
#include <linux/notifier.h>
#include <soc/qcom/msm_subsystem_compat.h>

enum subsys_notif_type {
	SUBSYS_BEFORE_SHUTDOWN,
	SUBSYS_AFTER_SHUTDOWN,
	SUBSYS_BEFORE_POWERUP,
	SUBSYS_AFTER_POWERUP,
	SUBSYS_BEFORE_AUTH_AND_RESET,
	SUBSYS_RAMDUMP_NOTIFICATION,
	SUBSYS_POWERUP_FAILURE,
	SUBSYS_PROXY_VOTE,
	SUBSYS_PROXY_UNVOTE,
	SUBSYS_SOC_RESET,
	SUBSYS_NOTIF_TYPE_COUNT
};

#if IS_ENABLED(CONFIG_QCOM_SUBSYSTEM_COMPAT)
static inline void *subsys_notif_register_notifier(const char *subsys_name,
						   struct notifier_block *nb)
{
	return msm_subsys_notif_register_notifier(subsys_name, nb);
}

static inline int subsys_notif_unregister_notifier(void *subsys_handle,
						   struct notifier_block *nb)
{
	msm_subsys_notif_unregister_notifier(subsys_handle, nb);
	return 0;
}
#else
static inline void *subsys_notif_register_notifier(const char *subsys_name,
						   struct notifier_block *nb)
{
	return ERR_PTR(-ENODEV);
}

static inline int subsys_notif_unregister_notifier(void *subsys_handle,
						   struct notifier_block *nb)
{
	return -ENODEV;
}
#endif

#endif
