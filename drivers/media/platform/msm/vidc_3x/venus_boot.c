// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014-2016, 2018, 2020 The Linux Foundation. All rights reserved.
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
 * Linux 6.18 TrustZone PAS firmware loader using qcom_mdt_load + qcom_scm_pas.
 */

#define VIDC_DBG_LABEL "venus_boot"

#include <linux/firmware.h>
#include <linux/firmware/qcom/qcom_scm.h>
#include <linux/io.h>
#include <linux/of_address.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/soc/qcom/mdt_loader.h>
#include "msm_vidc_debug.h"
#include "venus_boot.h"

#define VENUS_PAS_ID		9
#define VENUS_DEFAULT_FW_NAME	"venus.mdt"

static bool venus_fw_loaded;

int venus_boot_init(struct msm_vidc_platform_resources *res,
		struct context_bank_info *cb)
{
	return 0;
}

void venus_boot_deinit(void)
{
}

int venus_boot_load_fw(struct msm_vidc_platform_resources *res)
{
	struct device *dev = &res->pdev->dev;
	struct device_node *np;
	struct resource r;
	const struct firmware *mdt = NULL;
	const char *fw_name = VENUS_DEFAULT_FW_NAME;
	void *mem_va = NULL;
	phys_addr_t mem_phys;
	size_t mem_size;
	ssize_t fw_size;
	int rc;

	if (venus_fw_loaded)
		return 0;

	of_property_read_string(dev->of_node, "firmware-name", &fw_name);

	np = of_parse_phandle(dev->of_node, "memory-region", 0);
	if (!np) {
		dprintk(VIDC_ERR, "Missing memory-region phandle for Venus FW\n");
		return -ENODEV;
	}

	rc = of_address_to_resource(np, 0, &r);
	of_node_put(np);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to resolve Venus memory-region: %d\n",
			rc);
		return rc;
	}

	mem_phys = r.start;
	mem_size = resource_size(&r);

	rc = request_firmware(&mdt, fw_name, dev);
	if (rc) {
		dprintk(VIDC_ERR, "Failed to request firmware %s: %d\n",
			fw_name, rc);
		return rc;
	}

	fw_size = qcom_mdt_get_size(mdt);
	if (fw_size < 0) {
		rc = fw_size;
		dprintk(VIDC_ERR, "Invalid MDT firmware %s: %d\n", fw_name, rc);
		goto err_release_fw;
	}

	if (fw_size > mem_size) {
		dprintk(VIDC_ERR, "FW size %zd exceeds region %zu\n",
			fw_size, mem_size);
		rc = -EINVAL;
		goto err_release_fw;
	}

	mem_va = memremap(mem_phys, mem_size, MEMREMAP_WC);
	if (!mem_va) {
		dprintk(VIDC_ERR, "Failed to memremap %pa (%zu B)\n",
			&mem_phys, mem_size);
		rc = -ENOMEM;
		goto err_release_fw;
	}

	rc = qcom_mdt_load(dev, mdt, fw_name, VENUS_PAS_ID,
			mem_va, mem_phys, mem_size, NULL);
	memunmap(mem_va);
	release_firmware(mdt);
	if (rc) {
		dprintk(VIDC_ERR, "qcom_mdt_load(%s) failed: %d\n",
			fw_name, rc);
		return rc;
	}

	rc = qcom_scm_pas_auth_and_reset(VENUS_PAS_ID);
	if (rc) {
		dprintk(VIDC_ERR, "qcom_scm_pas_auth_and_reset failed: %d\n",
			rc);
		return rc;
	}

	res->firmware_base = mem_phys;
	venus_fw_loaded = true;
	dprintk(VIDC_INFO, "Venus firmware %s booted via TZ PAS\n", fw_name);
	return 0;

err_release_fw:
	release_firmware(mdt);
	return rc;
}

void venus_boot_unload_fw(struct msm_vidc_platform_resources *res)
{
	if (!venus_fw_loaded)
		return;

	qcom_scm_pas_shutdown(VENUS_PAS_ID);
	venus_fw_loaded = false;
	dprintk(VIDC_INFO, "Venus firmware shut down\n");
}
