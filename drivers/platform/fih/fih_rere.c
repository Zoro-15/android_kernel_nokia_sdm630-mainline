// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH IMEM / PMIC PON restart reason helpers
 * Forward-ported from 4.19 CAF driver to Linux 6.18.
 */

#include <linux/bits.h>
#include <linux/io.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>

#include "fih_rere.h"

#define FIH_IMEM_RESTART_REASON_OFFSET	0x65c
#define PON_SOFT_RB_SPARE		0x8f
#define PON_GEN2_REASON_SHIFT		1

static int fih_rere_access_imem(bool write, unsigned int *val)
{
	struct device_node *np;
	struct regmap *imem;
	void __iomem *imem_addr;

	np = of_find_compatible_node(NULL, NULL, "qcom,msm-imem-restart_reason");
	if (np) {
		imem_addr = of_iomap(np, 0);
		of_node_put(np);
		if (!imem_addr)
			return -ENOMEM;

		if (write)
			writel(*val, imem_addr);
		else
			*val = readl(imem_addr);
		iounmap(imem_addr);
		return 0;
	}

	imem = syscon_regmap_lookup_by_compatible("qcom,sdm630-imem");
	if (IS_ERR(imem))
		return PTR_ERR(imem);

	if (write)
		return regmap_write(imem, FIH_IMEM_RESTART_REASON_OFFSET, *val);

	return regmap_read(imem, FIH_IMEM_RESTART_REASON_OFFSET, val);
}

static void fih_rere_write_pon_reason(unsigned int rere)
{
	struct device_node *np;
	struct platform_device *pon_pdev;
	struct regmap *pon_regmap;
	u32 baseaddr;

	np = of_find_compatible_node(NULL, NULL, "qcom,pm8998-pon");
	if (!np)
		return;

	if (of_property_read_u32(np, "reg", &baseaddr)) {
		of_node_put(np);
		return;
	}

	pon_pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pon_pdev)
		return;

	pon_regmap = dev_get_regmap(pon_pdev->dev.parent, NULL);
	if (pon_regmap)
		regmap_update_bits(pon_regmap, baseaddr + PON_SOFT_RB_SPARE,
				   GENMASK(7, PON_GEN2_REASON_SHIFT),
				   rere << PON_GEN2_REASON_SHIFT);

	put_device(&pon_pdev->dev);
}

unsigned int fih_rere_rd_imem(void)
{
	unsigned int val = 0;

	if (fih_rere_access_imem(false, &val))
		return 0;

	return val;
}
EXPORT_SYMBOL(fih_rere_rd_imem);

void fih_rere_wt_imem(unsigned int rere)
{
	unsigned int clear = 0;

	fih_rere_write_pon_reason(rere);
	fih_rere_access_imem(true, &clear);
}
EXPORT_SYMBOL(fih_rere_wt_imem);

MODULE_DESCRIPTION("FIH restart reason IMEM helpers");
MODULE_LICENSE("GPL");
