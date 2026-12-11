// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH DRAM info proc entries (/proc/AllHWList/draminfo, dramtest_result)
 * Forward-ported from 4.19 CAF driver to Linux 6.18 proc_ops.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>

#define FIH_PROC_DIR          "AllHWList"
#define FIH_DDR_PROC_PATH     "draminfo"
#define FIH_DDRTEST_PROC_PATH "dramtest_result"

static char draminfo[32];
static char dramtest[8];
static struct proc_dir_entry *proc_parent;

static int fih_ddr_proc_read_info(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", draminfo);
	return 0;
}

static int fih_ddr_proc_open_info(struct inode *inode, struct file *file)
{
	return single_open(file, fih_ddr_proc_read_info, NULL);
}

static const struct proc_ops fih_ddr_fops_info = {
	.proc_open    = fih_ddr_proc_open_info,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_ddr_proc_read_test(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", dramtest);
	return 0;
}

static int fih_ddr_proc_open_test(struct inode *inode, struct file *file)
{
	return single_open(file, fih_ddr_proc_read_test, NULL);
}

static const struct proc_ops fih_ddr_fops_test = {
	.proc_open    = fih_ddr_proc_open_test,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static void fih_ddr_property(struct platform_device *pdev)
{
	const char *p_chr;

	if (of_property_read_string(pdev->dev.of_node, "fih-ddr,draminfo", &p_chr)) {
		pr_info("%s:%d, draminfo not specified\n", __func__, __LINE__);
	} else {
		strscpy(draminfo, p_chr, sizeof(draminfo));
		pr_info("%s: draminfo = %s\n", __func__, draminfo);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-ddr,dramtest", &p_chr)) {
		pr_info("%s:%d, dramtest not specified\n", __func__, __LINE__);
	} else {
		if (strcmp(p_chr, "fail") == 0)
			snprintf(dramtest, sizeof(dramtest), "1");
		else
			snprintf(dramtest, sizeof(dramtest), "0");
		pr_info("%s: dramtest = %s\n", __func__, dramtest);
	}
}

static int fih_ddr_probe(struct platform_device *pdev)
{
	if (!pdev || !pdev->dev.of_node) {
		pr_err("%s: Unable to load device node\n", __func__);
		return -ENODEV;
	}

	fih_ddr_property(pdev);

	proc_parent = proc_mkdir(FIH_PROC_DIR, NULL);
	if (!proc_parent) {
		pr_err("fail to create proc/%s\n", FIH_PROC_DIR);
		return -ENOMEM;
	}

	if (!proc_create(FIH_DDR_PROC_PATH, 0, proc_parent, &fih_ddr_fops_info)) {
		pr_err("fail to create proc/%s/%s\n", FIH_PROC_DIR, FIH_DDR_PROC_PATH);
		remove_proc_entry(FIH_PROC_DIR, NULL);
		proc_parent = NULL;
		return -ENOMEM;
	}

	if (!proc_create(FIH_DDRTEST_PROC_PATH, 0, proc_parent, &fih_ddr_fops_test)) {
		pr_err("fail to create proc/%s/%s\n", FIH_PROC_DIR, FIH_DDRTEST_PROC_PATH);
		remove_proc_entry(FIH_DDR_PROC_PATH, proc_parent);
		remove_proc_entry(FIH_PROC_DIR, NULL);
		proc_parent = NULL;
		return -ENOMEM;
	}

	return 0;
}

static void fih_ddr_remove(struct platform_device *pdev)
{
	if (!proc_parent)
		return;

	remove_proc_entry(FIH_DDRTEST_PROC_PATH, proc_parent);
	remove_proc_entry(FIH_DDR_PROC_PATH, proc_parent);
	remove_proc_entry(FIH_PROC_DIR, NULL);
	proc_parent = NULL;
}

static const struct of_device_id fih_ddr_dt_match[] = {
	{ .compatible = "fih_ddr" },
	{}
};
MODULE_DEVICE_TABLE(of, fih_ddr_dt_match);

static struct platform_driver fih_ddr_driver = {
	.probe = fih_ddr_probe,
	.remove = fih_ddr_remove,
	.driver = {
		.name = "fih_ddr",
		.of_match_table = fih_ddr_dt_match,
	},
};
module_platform_driver(fih_ddr_driver);

MODULE_DESCRIPTION("FIH DRAM info proc driver");
MODULE_LICENSE("GPL");
