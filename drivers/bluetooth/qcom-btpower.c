// SPDX-License-Identifier: GPL-2.0-only
/*
 * Bare minimum qcom WCN3990 Bluetooth power control driver
 * legacy vendor.qti.bluetooth@1.0 needs /dev/btpower
 *
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */

#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/uaccess.h>

#define BT_CMD_SLIM_TEST		0xbfac
#define BT_CMD_PWR_CTRL			0xbfad
#define BT_CMD_CHIPSET_VERS		0xbfae
#define BT_CMD_CHECK_SW_CTRL		0xbfb0
#define BT_CMD_GETVAL_POWER_SRCS	0xbfb1

#define BT_POWER_SRCS_COUNT		12

struct qcom_btpower {
	struct device *dev;
	struct regulator_bulk_data *vregs;
	int num_vregs;
	struct mutex lock;
	int pwr_state;
	int soc_id;
	struct miscdevice miscdev;
};

static struct qcom_btpower *g_btpower;

struct qcom_btpower_vreg {
	const char *name;
	int min_uV;
	int max_uV;
	int load_uA;
};

static const struct qcom_btpower_vreg wcn3990_vregs[] = {
	{ "vddio",  1800000, 1950000,  15000 },
	{ "vddxo",  1800000, 1900000,  80000 },
	{ "vddrf",  1304000, 1370000, 300000 },
	{ "vddch0", 3312000, 3400000, 450000 },
};

static int qcom_btpower_set(struct qcom_btpower *btp, int enable)
{
	int i, ret;

	if (enable == 1) {
		for (i = 0; i < btp->num_vregs; i++) {
			const struct qcom_btpower_vreg *spec = &wcn3990_vregs[i];
			struct regulator *reg = btp->vregs[i].consumer;

			if (spec->min_uV && spec->max_uV) {
				ret = regulator_set_voltage(reg, spec->min_uV,
							    spec->max_uV);
				if (ret) {
					dev_err(btp->dev,
						"failed to set voltage on %s: %d\n",
						spec->name, ret);
					goto err_disable;
				}
			}

			if (spec->load_uA) {
				ret = regulator_set_load(reg, spec->load_uA);
				if (ret) {
					dev_err(btp->dev,
						"failed to set load on %s: %d\n",
						spec->name, ret);
					goto err_disable;
				}
			}

			ret = regulator_enable(reg);
			if (ret) {
				dev_err(btp->dev, "failed to enable %s: %d\n",
					spec->name, ret);
				regulator_set_load(reg, 0);
				goto err_disable;
			}
		}
		msleep(20);
	} else if (enable == 0) {
		for (i = btp->num_vregs - 1; i >= 0; i--) {
			struct regulator *reg = btp->vregs[i].consumer;

			regulator_disable(reg);
			regulator_set_load(reg, 0);
		}
	}

	return 0;

err_disable:
	while (--i >= 0) {
		struct regulator *reg = btp->vregs[i].consumer;

		regulator_disable(reg);
		regulator_set_load(reg, 0);
	}
	return ret;
}

static long qcom_btpower_ioctl(struct file *file, unsigned int cmd,
			       unsigned long arg)
{
	struct qcom_btpower *btp = g_btpower;
	int ret = 0;

	if (!btp)
		return -ENODEV;

	mutex_lock(&btp->lock);

	switch (cmd) {
	case BT_CMD_SLIM_TEST:
		ret = 0;
		break;
	case BT_CMD_PWR_CTRL: {
		int pwr_ctrl = (int)arg;

		if (btp->pwr_state != pwr_ctrl) {
			if (pwr_ctrl == 0 || pwr_ctrl == 1) {
				ret = qcom_btpower_set(btp, pwr_ctrl);
				if (!ret)
					btp->pwr_state = pwr_ctrl;
			} else if (pwr_ctrl == 2) {
				/* Retention mode: keep supplies enabled */
				btp->pwr_state = pwr_ctrl;
			}
		}
		break;
	}
	case BT_CMD_CHIPSET_VERS:
		btp->soc_id = (int)arg;
		break;
	case BT_CMD_CHECK_SW_CTRL:
		ret = 0;
		break;
	case BT_CMD_GETVAL_POWER_SRCS: {
		int status[BT_POWER_SRCS_COUNT] = { 0 };

		if (copy_to_user((void __user *)arg, status, sizeof(status)))
			ret = -EFAULT;
		break;
	}
	default:
		ret = -EINVAL;
		break;
	}

	mutex_unlock(&btp->lock);
	return ret;
}

static const struct file_operations qcom_btpower_fops = {
	.owner		= THIS_MODULE,
	.unlocked_ioctl	= qcom_btpower_ioctl,
	.compat_ioctl	= qcom_btpower_ioctl,
};

static int qcom_btpower_probe(struct platform_device *pdev)
{
	struct qcom_btpower *btp;
	int i, ret;

	btp = devm_kzalloc(&pdev->dev, sizeof(*btp), GFP_KERNEL);
	if (!btp)
		return -ENOMEM;

	btp->dev = &pdev->dev;
	mutex_init(&btp->lock);

	btp->num_vregs = ARRAY_SIZE(wcn3990_vregs);
	btp->vregs = devm_kcalloc(&pdev->dev, btp->num_vregs,
				  sizeof(*btp->vregs), GFP_KERNEL);
	if (!btp->vregs)
		return -ENOMEM;

	for (i = 0; i < btp->num_vregs; i++)
		btp->vregs[i].supply = wcn3990_vregs[i].name;

	ret = devm_regulator_bulk_get(&pdev->dev, btp->num_vregs, btp->vregs);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "failed to get BT regulators\n");

	btp->miscdev.minor = MISC_DYNAMIC_MINOR;
	btp->miscdev.name = "btpower";
	btp->miscdev.fops = &qcom_btpower_fops;

	ret = misc_register(&btp->miscdev);
	if (ret) {
		dev_err(&pdev->dev, "failed to register /dev/btpower: %d\n", ret);
		return ret;
	}

	g_btpower = btp;
	platform_set_drvdata(pdev, btp);
	dev_info(&pdev->dev, "registered /dev/btpower for WCN3990\n");

	return 0;
}

static void qcom_btpower_remove(struct platform_device *pdev)
{
	struct qcom_btpower *btp = platform_get_drvdata(pdev);

	g_btpower = NULL;
	misc_deregister(&btp->miscdev);
	if (btp->pwr_state)
		qcom_btpower_set(btp, 0);
}

static const struct of_device_id qcom_btpower_of_match[] = {
	{ .compatible = "qca,wcn3990" },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_btpower_of_match);

static struct platform_driver qcom_btpower_driver = {
	.probe = qcom_btpower_probe,
	.remove = qcom_btpower_remove,
	.driver = {
		.name = "qcom-btpower",
		.of_match_table = qcom_btpower_of_match,
	},
};
module_platform_driver(qcom_btpower_driver);

MODULE_DESCRIPTION("Bare minimum Qualcomm WCN3990 legacy driver");
MODULE_LICENSE("GPL");
