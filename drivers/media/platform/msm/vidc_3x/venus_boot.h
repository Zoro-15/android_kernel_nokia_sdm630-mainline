/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2014, 2019-2020, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
/*
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 * Linux 6.18 TZ PAS loader entrypoints.
 */
#ifndef __VENUS_BOOT_H__
#define __VENUS_BOOT_H__

#include "msm_vidc_resources.h"

int venus_boot_init(struct msm_vidc_platform_resources *res,
		struct context_bank_info *cb);
void venus_boot_deinit(void);
int venus_boot_load_fw(struct msm_vidc_platform_resources *res);
void venus_boot_unload_fw(struct msm_vidc_platform_resources *res);

#endif /* __VENUS_BOOT_H__ */
