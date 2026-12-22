// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH device info proc entries (/proc/devmodel, /proc/hwmodel, etc.)
 * Forward-ported from 4.19 CAF driver to Linux 6.18 proc_ops.
 *
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */

#include <linux/fih_proc.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>

static DEFINE_MUTEX(fih_allhwlist_lock);
static struct proc_dir_entry *fih_allhwlist_entry;

struct proc_dir_entry *fih_allhwlist_dir(void)
{
	mutex_lock(&fih_allhwlist_lock);
	if (!fih_allhwlist_entry)
		fih_allhwlist_entry = proc_mkdir("AllHWList", NULL);
	mutex_unlock(&fih_allhwlist_lock);
	return fih_allhwlist_entry;
}
EXPORT_SYMBOL(fih_allhwlist_dir);

static char devmodel[8];
static char baseband[8];
static char bandinfo[256];
static char hwmodel[8];
static char simslot[3];
static char fqcxmlpath[64];

static int fih_info_proc_show_devmodel(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", devmodel);
	return 0;
}

static int fih_info_proc_open_devmodel(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_devmodel, NULL);
}

static const struct proc_ops fih_info_fops_devmodel = {
	.proc_open    = fih_info_proc_open_devmodel,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_info_proc_show_baseband(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", baseband);
	return 0;
}

static int fih_info_proc_open_baseband(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_baseband, NULL);
}

static const struct proc_ops fih_info_fops_baseband = {
	.proc_open    = fih_info_proc_open_baseband,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_info_proc_show_bandinfo(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", bandinfo);
	return 0;
}

static int fih_info_proc_open_bandinfo(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_bandinfo, NULL);
}

static const struct proc_ops fih_info_fops_bandinfo = {
	.proc_open    = fih_info_proc_open_bandinfo,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_info_proc_show_hwmodel(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", hwmodel);
	return 0;
}

static int fih_info_proc_open_hwmodel(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_hwmodel, NULL);
}

static const struct proc_ops fih_info_fops_hwmodel = {
	.proc_open    = fih_info_proc_open_hwmodel,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_info_proc_show_simslot(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", simslot);
	return 0;
}

static int fih_info_proc_open_simslot(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_simslot, NULL);
}

static const struct proc_ops fih_info_fops_simslot = {
	.proc_open    = fih_info_proc_open_simslot,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_info_proc_show_fqcxmlpath(struct seq_file *m, void *v)
{
	seq_printf(m, "/system/etc/%s\n", fqcxmlpath);
	return 0;
}

static int fih_info_proc_open_fqcxmlpath(struct inode *inode, struct file *file)
{
	return single_open(file, fih_info_proc_show_fqcxmlpath, NULL);
}

static const struct proc_ops fih_info_fops_fqcxmlpath = {
	.proc_open    = fih_info_proc_open_fqcxmlpath,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static void fih_info_property(struct platform_device *pdev)
{
	const char *p_chr;

	if (of_property_read_string(pdev->dev.of_node, "fih-info,devmodel", &p_chr)) {
		pr_info("%s:%d, devmodel not specified\n", __func__, __LINE__);
	} else {
		strscpy(devmodel, p_chr, sizeof(devmodel));
		pr_info("%s: devmodel = %s\n", __func__, devmodel);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-info,baseband", &p_chr)) {
		pr_info("%s:%d, baseband not specified\n", __func__, __LINE__);
	} else {
		strscpy(baseband, p_chr, sizeof(baseband));
		pr_info("%s: baseband = %s\n", __func__, baseband);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-info,bandinfo", &p_chr)) {
		pr_info("%s:%d, bandinfo not specified\n", __func__, __LINE__);
	} else {
		strscpy(bandinfo, p_chr, sizeof(bandinfo));
		pr_info("%s: bandinfo = %s\n", __func__, bandinfo);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-info,hwmodel", &p_chr)) {
		pr_info("%s:%d, hwmodel not specified\n", __func__, __LINE__);
	} else {
		strscpy(hwmodel, p_chr, sizeof(hwmodel));
		pr_info("%s: hwmodel = %s\n", __func__, hwmodel);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-info,simslot", &p_chr)) {
		pr_info("%s:%d, simslot not specified\n", __func__, __LINE__);
	} else {
		strscpy(simslot, p_chr, sizeof(simslot));
		pr_info("%s: simslot = %s\n", __func__, simslot);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-info,fqcxmlpath", &p_chr)) {
		pr_info("%s:%d, fqcxmlpath not specified\n", __func__, __LINE__);
	} else {
		strscpy(fqcxmlpath, p_chr, sizeof(fqcxmlpath));
		pr_info("%s: fqcxmlpath = %s\n", __func__, fqcxmlpath);
	}
}

static int fih_info_probe(struct platform_device *pdev)
{
	if (!pdev || !pdev->dev.of_node) {
		pr_err("%s: Unable to load device node\n", __func__);
		return -ENODEV;
	}

	fih_info_property(pdev);

	proc_create("devmodel", 0, NULL, &fih_info_fops_devmodel);
	proc_create("baseband", 0, NULL, &fih_info_fops_baseband);
	proc_create("bandinfo", 0, NULL, &fih_info_fops_bandinfo);
	proc_create("hwmodel",  0, NULL, &fih_info_fops_hwmodel);
	proc_create("SIMSlot",  0, NULL, &fih_info_fops_simslot);
	proc_create("fqc_xml",  0, NULL, &fih_info_fops_fqcxmlpath);

	return 0;
}

static void fih_info_remove(struct platform_device *pdev)
{
	remove_proc_entry("bandinfo", NULL);
	remove_proc_entry("baseband", NULL);
	remove_proc_entry("devmodel", NULL);
	remove_proc_entry("hwmodel",  NULL);
	remove_proc_entry("SIMSlot",  NULL);
	remove_proc_entry("fqc_xml",  NULL);
}

static const struct of_device_id fih_info_dt_match[] = {
	{ .compatible = "fih_info" },
	{}
};
MODULE_DEVICE_TABLE(of, fih_info_dt_match);

static struct platform_driver fih_info_driver = {
	.probe = fih_info_probe,
	.remove = fih_info_remove,
	.driver = {
		.name = "fih_info",
		.of_match_table = fih_info_dt_match,
	},
};
module_platform_driver(fih_info_driver);

MODULE_DESCRIPTION("FIH device info proc driver");
MODULE_LICENSE("GPL");
