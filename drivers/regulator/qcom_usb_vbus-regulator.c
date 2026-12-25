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

#define PM4125_VBOOST_EN		0x50
#define PM4125_VBOOST_SEL		0x52
#define PM4125_VBOOST_CFG_MASK		GENMASK(1, 0)
#define PM4125_VBOOST_CFG		0x56
#define PM4125_VBOOST_EN_SRC_CFG	BIT(0)

struct qcom_usb_vbus_reg_data {
	u16 cmd_otg;
	u16 otg_cfg;
	u8  otg_en_src_cfg;
	u16 csel_reg;
	u8 csel_mask;
	const unsigned int *curr_table;
	unsigned int n_current_limits;
	u16 vsel_reg;
	u8 vsel_mask;
	const unsigned int *volt_table;
	unsigned int n_voltages;
	const struct regulator_ops *ops;
};

static const unsigned int curr_table[] = {
	500000, 1000000, 1500000, 2000000, 2500000, 3000000,
};

static const unsigned int pm660_curr_table[] = {
	250000, 500000, 750000, 1000000, 1250000, 1500000, 1750000, 2000000,
};

static const unsigned int pm4125_vboost_table[] = {
	4250000, 4500000, 4750000, 5000000,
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

static const struct qcom_usb_vbus_reg_data pm8150b_data = {
	.cmd_otg = CMD_OTG,
	.otg_cfg = OTG_CFG,
	.otg_en_src_cfg = OTG_EN_SRC_CFG,
	.csel_reg = OTG_CURRENT_LIMIT_CFG,
	.csel_mask = OTG_CURRENT_LIMIT_MASK,
	.curr_table = curr_table,
	.n_current_limits = ARRAY_SIZE(curr_table),
	.ops = &qcom_usb_vbus_reg_ops,
};

static const struct qcom_usb_vbus_reg_data pm660_data = {
	.cmd_otg = CMD_OTG,
	.otg_cfg = OTG_CFG,
	.otg_en_src_cfg = OTG_EN_SRC_CFG,
	.csel_reg = OTG_CURRENT_LIMIT_CFG,
	.csel_mask = OTG_CURRENT_LIMIT_MASK,
	.curr_table = pm660_curr_table,
	.n_current_limits = ARRAY_SIZE(pm660_curr_table),
	.ops = &qcom_pm660_usb_vbus_reg_ops,
};

static const struct regulator_ops qcom_usb_vbus_pm4125_reg_ops = {
	.enable = regulator_enable_regmap,
	.disable = regulator_disable_regmap,
	.is_enabled = regulator_is_enabled_regmap,
	.get_voltage_sel = regulator_get_voltage_sel_regmap,
	.set_voltage_sel = regulator_set_voltage_sel_regmap,
	.list_voltage = regulator_list_voltage_table,
};

static const struct qcom_usb_vbus_reg_data pm4125_data = {
	.cmd_otg = PM4125_VBOOST_EN,
	.otg_cfg = PM4125_VBOOST_CFG,
	.otg_en_src_cfg = PM4125_VBOOST_EN_SRC_CFG,
	.vsel_reg = PM4125_VBOOST_SEL,
	.vsel_mask = PM4125_VBOOST_CFG_MASK,
	.volt_table = pm4125_vboost_table,
	.n_voltages = ARRAY_SIZE(pm4125_vboost_table),
	.ops = &qcom_usb_vbus_pm4125_reg_ops,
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
	const struct qcom_usb_vbus_reg_data *data;
	struct regulator_dev *rdev;
	struct regulator_desc *rdesc;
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

	data = of_device_get_match_data(dev);
	if (!data)
		return -EINVAL;

	regmap = dev_get_regmap(dev->parent, NULL);
	if (!regmap) {
		dev_err(dev, "Failed to get regmap\n");
		return -ENOENT;
	}

	rdesc = devm_kzalloc(dev, sizeof(*rdesc), GFP_KERNEL);
	if (!rdesc)
		return -ENOMEM;

	rdesc->name = "usb_vbus";
	rdesc->ops = data->ops;
	rdesc->owner = THIS_MODULE;
	rdesc->type = REGULATOR_VOLTAGE;
	rdesc->enable_reg = base + data->cmd_otg;
	rdesc->enable_mask = OTG_EN;

	if (data->curr_table) {
		rdesc->curr_table = data->curr_table;
		rdesc->n_current_limits = data->n_current_limits;
		rdesc->csel_reg = base + data->csel_reg;
		rdesc->csel_mask = data->csel_mask;
	}

	if (data->volt_table) {
		rdesc->volt_table = data->volt_table;
		rdesc->n_voltages = data->n_voltages;
		rdesc->vsel_reg = base + data->vsel_reg;
		rdesc->vsel_mask = data->vsel_mask;
	}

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
	regmap_update_bits(regmap, base + data->otg_cfg, data->otg_en_src_cfg, 0);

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
	{ .compatible = "qcom,pm8150b-vbus-reg", .data = &pm8150b_data },
	{ .compatible = "qcom,pm660-vbus-reg",   .data = &pm660_data },
	{ .compatible = "qcom,pm4125-vbus-reg",  .data = &pm4125_data },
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
