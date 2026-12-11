// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH manufacturing data proc entries (/proc/productid, /proc/bt_mac, /proc/wifi_mac)
 * Forward-ported from 4.19 CAF driver to Linux 6.18 proc_ops.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>

#define FIH_MFD_DATA_LEN       64
#define FIH_MFD_NAME_PID       "productid"
#define FIH_MFD_NAME_BT_MAC    "bt_mac"
#define FIH_MFD_NAME_WIFI_MAC  "wifi_mac"

static char productid[FIH_MFD_DATA_LEN];
static char bt_mac[FIH_MFD_DATA_LEN];
static char wifi_mac[FIH_MFD_DATA_LEN];

static int fih_mfd_proc_read_productid(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", productid);
	return 0;
}

static int fih_mfd_proc_open_productid(struct inode *inode, struct file *file)
{
	return single_open(file, fih_mfd_proc_read_productid, NULL);
}

static const struct proc_ops fih_mfd_fops_productid = {
	.proc_open    = fih_mfd_proc_open_productid,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_mfd_proc_read_bt_mac(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", bt_mac);
	return 0;
}

static int fih_mfd_proc_open_bt_mac(struct inode *inode, struct file *file)
{
	return single_open(file, fih_mfd_proc_read_bt_mac, NULL);
}

static const struct proc_ops fih_mfd_fops_bt_mac = {
	.proc_open    = fih_mfd_proc_open_bt_mac,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_mfd_proc_read_wifi_mac(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", wifi_mac);
	return 0;
}

static int fih_mfd_proc_open_wifi_mac(struct inode *inode, struct file *file)
{
	return single_open(file, fih_mfd_proc_read_wifi_mac, NULL);
}

static const struct proc_ops fih_mfd_fops_wifi_mac = {
	.proc_open    = fih_mfd_proc_open_wifi_mac,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static void fih_mfd_property(struct platform_device *pdev)
{
	const char *p_chr;

	if (of_property_read_string(pdev->dev.of_node, "fih-mfd,productid", &p_chr)) {
		pr_info("%s:%d, productid not specified\n", __func__, __LINE__);
	} else {
		strscpy(productid, p_chr, sizeof(productid));
		pr_info("%s: productid = %s\n", __func__, productid);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-mfd,bt_mac", &p_chr)) {
		pr_info("%s:%d, bt_mac not specified\n", __func__, __LINE__);
	} else {
		strscpy(bt_mac, p_chr, sizeof(bt_mac));
		pr_info("%s: bt_mac = %s\n", __func__, bt_mac);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-mfd,wifi_mac", &p_chr)) {
		pr_info("%s:%d, wifi_mac not specified\n", __func__, __LINE__);
	} else {
		strscpy(wifi_mac, p_chr, sizeof(wifi_mac));
		pr_info("%s: wifi_mac = %s\n", __func__, wifi_mac);
	}
}

static int fih_mfd_probe(struct platform_device *pdev)
{
	if (!pdev || !pdev->dev.of_node) {
		pr_err("%s: Unable to load device node\n", __func__);
		return -ENODEV;
	}

	fih_mfd_property(pdev);

	proc_create(FIH_MFD_NAME_PID, 0, NULL, &fih_mfd_fops_productid);
	proc_create(FIH_MFD_NAME_BT_MAC, 0, NULL, &fih_mfd_fops_bt_mac);
	proc_create(FIH_MFD_NAME_WIFI_MAC, 0, NULL, &fih_mfd_fops_wifi_mac);

	return 0;
}

static void fih_mfd_remove(struct platform_device *pdev)
{
	remove_proc_entry(FIH_MFD_NAME_PID, NULL);
	remove_proc_entry(FIH_MFD_NAME_BT_MAC, NULL);
	remove_proc_entry(FIH_MFD_NAME_WIFI_MAC, NULL);
}

static const struct of_device_id fih_mfd_dt_match[] = {
	{ .compatible = "fih_mfd" },
	{}
};
MODULE_DEVICE_TABLE(of, fih_mfd_dt_match);

static struct platform_driver fih_mfd_driver = {
	.probe    = fih_mfd_probe,
	.remove   = fih_mfd_remove,
	.driver   = {
		.name           = "fih_mfd",
		.of_match_table = fih_mfd_dt_match,
	},
};
module_platform_driver(fih_mfd_driver);

MODULE_DESCRIPTION("FIH manufacturing data proc driver");
MODULE_LICENSE("GPL");
