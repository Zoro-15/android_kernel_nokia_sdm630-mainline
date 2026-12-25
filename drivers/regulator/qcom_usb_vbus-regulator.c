// SPDX-License-Identifier: GPL-2.0-only
//
// Qualcomm PMIC VBUS output regulator driver
//
// Copyright (c) 2020, The Linux Foundation. All rights reserved.

#include <linux/module.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regmap.h>

#define CMD_OTG				0x40
#define OTG_EN				BIT(0)
#define OTG_CURRENT_LIMIT_CFG		0x52
#define OTG_CURRENT_LIMIT_MASK		GENMASK(2, 0)
#define OTG_CFG				0x53
#define OTG_EN_SRC_CFG			BIT(1)
#define OTG_ENG_OTG_CFG			0xC0
#define ENG_BUCKBOOST_HALT1_8_MODE	BIT(0)
#define SEC_ACCESS_OFFSET		0xD0
#define SEC_ACCESS_MAGIC		0xA5

struct qcom_usb_vbus_data {
	const unsigned int *curr_table;
	unsigned int n_current_limits;
	const struct regulator_ops *ops;
};

static const unsigned int pm8150b_curr_table[] = {
	500000, 1000000, 1500000, 2000000, 2500000, 3000000,
};

static const unsigned int pm660_curr_table[] = {
	250000, 500000, 750000, 1000000, 1250000, 1500000, 1750000, 2000000,
};

static int qcom_pm660_otg_eng_update(struct regulator_dev *rdev,
				     u32 base, unsigned int val)
{
	int ret;

	ret = regmap_write(rdev->regmap, base + SEC_ACCESS_OFFSET,
			   SEC_ACCESS_MAGIC);
	if (ret < 0)
		return ret;

	return regmap_update_bits(rdev->regmap, base + OTG_ENG_OTG_CFG,
				  ENG_BUCKBOOST_HALT1_8_MODE, val);
}

static int qcom_pm660_usb_vbus_enable(struct regulator_dev *rdev)
{
	u32 base = rdev->desc->enable_reg - CMD_OTG;
	int ret;

	ret = qcom_pm660_otg_eng_update(rdev, base,
					ENG_BUCKBOOST_HALT1_8_MODE);
	if (ret < 0)
		return ret;

	ret = regulator_enable_regmap(rdev);
	if (ret < 0)
		qcom_pm660_otg_eng_update(rdev, base, 0);

	return ret;
}

static int qcom_pm660_usb_vbus_disable(struct regulator_dev *rdev)
{
	u32 base = rdev->desc->enable_reg - CMD_OTG;
	int ret;

	ret = regulator_disable_regmap(rdev);
	if (ret < 0)
		return ret;

	return qcom_pm660_otg_eng_update(rdev, base, 0);
}

static const struct regulator_ops qcom_usb_vbus_reg_ops = {
	.enable = regulator_enable_regmap,
	.disable = regulator_disable_regmap,
	.is_enabled = regulator_is_enabled_regmap,
	.get_current_limit = regulator_get_current_limit_regmap,
	.set_current_limit = regulator_set_current_limit_regmap,
};

static const struct regulator_ops qcom_pm660_usb_vbus_reg_ops = {
	.enable = qcom_pm660_usb_vbus_enable,
	.disable = qcom_pm660_usb_vbus_disable,
	.is_enabled = regulator_is_enabled_regmap,
	.get_current_limit = regulator_get_current_limit_regmap,
	.set_current_limit = regulator_set_current_limit_regmap,
};

static const struct qcom_usb_vbus_data pm8150b_vbus_data = {
	.curr_table = pm8150b_curr_table,
	.n_current_limits = ARRAY_SIZE(pm8150b_curr_table),
	.ops = &qcom_usb_vbus_reg_ops,
};

static const struct qcom_usb_vbus_data pm660_vbus_data = {
	.curr_table = pm660_curr_table,
	.n_current_limits = ARRAY_SIZE(pm660_curr_table),
	.ops = &qcom_pm660_usb_vbus_reg_ops,
};

static const struct regulator_desc qcom_usb_vbus_rdesc_template = {
	.name = "usb_vbus",
	.ops = &qcom_usb_vbus_reg_ops,
	.owner = THIS_MODULE,
	.type = REGULATOR_VOLTAGE,
};

static irqreturn_t qcom_usb_vbus_oc_isr(int irq, void *data)
{
	struct regulator_dev *rdev = data;

	dev_err(rdev_get_dev(rdev), "USB OTG VBUS overcurrent/fault detected\n");
	regulator_notifier_call_chain(rdev, REGULATOR_EVENT_OVER_CURRENT, NULL);
	return IRQ_HANDLED;
}

static int qcom_usb_vbus_regulator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	const struct qcom_usb_vbus_data *data;
	struct regulator_desc *rdesc;
	struct regulator_dev *rdev;
	struct regmap *regmap;
	struct regulator_config config = { };
	struct regulator_init_data *init_data;
	int ret;
	u32 base;

	data = of_device_get_match_data(dev);
	if (!data)
		return -ENODEV;

	ret = of_property_read_u32(dev->of_node, "reg", &base);
	if (ret < 0) {
		dev_err(dev, "no base address found\n");
		return ret;
	}

	regmap = dev_get_regmap(dev->parent, NULL);
	if (!regmap) {
		dev_err(dev, "Failed to get regmap\n");
		return -ENOENT;
	}

	rdesc = devm_kmemdup(dev, &qcom_usb_vbus_rdesc_template,
			     sizeof(*rdesc), GFP_KERNEL);
	if (!rdesc)
		return -ENOMEM;

	rdesc->ops = data->ops;
	rdesc->curr_table = data->curr_table;
	rdesc->n_current_limits = data->n_current_limits;
	rdesc->enable_reg = base + CMD_OTG;
	rdesc->enable_mask = OTG_EN;
	rdesc->csel_reg = base + OTG_CURRENT_LIMIT_CFG;
	rdesc->csel_mask = OTG_CURRENT_LIMIT_MASK;

	init_data = of_get_regulator_init_data(dev, dev->of_node, rdesc);
	if (!init_data)
		return -ENOMEM;

	config.dev = dev;
	config.init_data = init_data;
	config.of_node = dev->of_node;
	config.regmap = regmap;

	rdev = devm_regulator_register(dev, rdesc, &config);
	if (IS_ERR(rdev)) {
		ret = PTR_ERR(rdev);
		dev_err(dev, "not able to register vbus reg %d\n", ret);
		return ret;
	}

	/* Disable HW logic for VBUS enable */
	regmap_update_bits(regmap, base + OTG_CFG, OTG_EN_SRC_CFG, 0);

	ret = platform_get_irq_byname_optional(pdev, "otg-overcurrent");
	if (ret >= 0) {
		ret = devm_request_threaded_irq(dev, ret, NULL,
						qcom_usb_vbus_oc_isr,
						IRQF_ONESHOT,
						"otg-overcurrent", rdev);
		if (ret < 0)
			return ret;
	}

	ret = platform_get_irq_byname_optional(pdev, "otg-fail");
	if (ret >= 0) {
		ret = devm_request_threaded_irq(dev, ret, NULL,
						qcom_usb_vbus_oc_isr,
						IRQF_ONESHOT,
						"otg-fail", rdev);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static const struct of_device_id qcom_usb_vbus_regulator_match[] = {
	{ .compatible = "qcom,pm8150b-vbus-reg", .data = &pm8150b_vbus_data },
	{ .compatible = "qcom,pm660-vbus-reg", .data = &pm660_vbus_data },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_usb_vbus_regulator_match);

static struct platform_driver qcom_usb_vbus_regulator_driver = {
	.driver		= {
		.name	= "qcom-usb-vbus-regulator",
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
		.of_match_table = qcom_usb_vbus_regulator_match,
	},
	.probe		= qcom_usb_vbus_regulator_probe,
};
module_platform_driver(qcom_usb_vbus_regulator_driver);

MODULE_DESCRIPTION("Qualcomm USB vbus regulator driver");
MODULE_LICENSE("GPL v2");
