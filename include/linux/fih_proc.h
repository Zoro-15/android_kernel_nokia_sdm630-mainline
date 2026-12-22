/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Shared /proc/AllHWList directory helper for FIH platform drivers.
 *
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */

#ifndef __LINUX_FIH_PROC_H
#define __LINUX_FIH_PROC_H

#include <linux/proc_fs.h>

#if IS_ENABLED(CONFIG_FIH_INFO)
struct proc_dir_entry *fih_allhwlist_dir(void);
#else
static inline struct proc_dir_entry *fih_allhwlist_dir(void)
{
	return NULL;
}
#endif

#endif /* __LINUX_FIH_PROC_H */
