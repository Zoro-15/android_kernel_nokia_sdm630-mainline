// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH power-on/power-off/reboot reason proc entries
 * Forward-ported from 4.19 CAF driver to Linux 6.18 proc_ops.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#include "fih_pon.h"
#include "fih_poff.h"
#include "fih_rere.h"

static char pon[16];
static char poff[16];
static char rere[16];

static ssize_t fih_apr_proc_write_pon(struct file *file, const char __user *buffer,
				      size_t count, loff_t *ppos)
{
	char tmp[16];
	size_t size;

	size = min_t(size_t, count, sizeof(tmp) - 1);
	if (copy_from_user(tmp, buffer, size)) {
		pr_err("%s: copy_from_user fail\n", __func__);
		return -EFAULT;
	}
	tmp[size] = '\0';

	strscpy(pon, tmp, sizeof(pon));
	return count;
}

static int fih_apr_proc_read_pon(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", pon);
	return 0;
}

static int fih_apr_proc_open_pon(struct inode *inode, struct file *file)
{
	return single_open(file, fih_apr_proc_read_pon, NULL);
}

static const struct proc_ops fih_apr_fops_pon = {
	.proc_open    = fih_apr_proc_open_pon,
	.proc_read    = seq_read,
	.proc_write   = fih_apr_proc_write_pon,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_apr_proc_read_poff(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", poff);
	return 0;
}

static int fih_apr_proc_open_poff(struct inode *inode, struct file *file)
{
	return single_open(file, fih_apr_proc_read_poff, NULL);
}

static const struct proc_ops fih_apr_fops_poff = {
	.proc_open    = fih_apr_proc_open_poff,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int fih_apr_proc_read_rere(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", rere);
	return 0;
}

static int fih_apr_proc_open_rere(struct inode *inode, struct file *file)
{
	return single_open(file, fih_apr_proc_read_rere, NULL);
}

static const struct proc_ops fih_apr_fops_rere = {
	.proc_open    = fih_apr_proc_open_rere,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static void fih_apr_property(struct platform_device *pdev)
{
	const char *p_chr;

	if (of_property_read_string(pdev->dev.of_node, "fih-apr,poweroncause", &p_chr)) {
		pr_info("%s:%d, poweroncause not specified\n", __func__, __LINE__);
	} else {
		strscpy(pon, p_chr, sizeof(pon));
		pr_info("%s: poweroncause = %s\n", __func__, pon);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-apr,poweroffcause", &p_chr)) {
		pr_info("%s:%d, poweroffcause not specified\n", __func__, __LINE__);
	} else {
		strscpy(poff, p_chr, sizeof(poff));
		pr_info("%s: poweroffcause = %s\n", __func__, poff);
	}

	if (of_property_read_string(pdev->dev.of_node, "fih-apr,rebootreason", &p_chr)) {
		pr_info("%s:%d, rebootreason not specified\n", __func__, __LINE__);
	} else {
		strscpy(rere, p_chr, sizeof(rere));
		pr_info("%s: rebootreason = %s\n", __func__, rere);
	}
}

static void fih_apr_bbslog(void)
{
	unsigned long pn = 0, pf = 0, re = 0;

	if (pon[0] && kstrtoul(pon, 0, &pn))
		pn = 0;
	if (poff[0] && kstrtoul(poff, 0, &pf))
		pf = 0;
	if (rere[0] && kstrtoul(rere, 0, &re))
		re = 0;

	pr_info("%s: pon_=0x%08lx\n", __func__, pn);
	pr_info("%s: poff=0x%08lx\n", __func__, pf);
	pr_info("%s: rere=0x%08lx\n", __func__, re);

	if (pf & FIH_POFF_UVLO)
		pr_info("BBox::UEC;40::16;UNDER_VOLAGE\n");
	if (pf & FIH_POFF_OVLO)
		pr_info("BBox::UEC;40::17;OVER_VOLAGE\n");
	if ((pf & FIH_POFF_OTST3) || (re == FIH_RERE_OVER_TAMPERATURE))
		pr_info("BBox::UEC;40::18;OVER_TEMPERATURE\n");
	if (!(pn & FIH_PON_FIH_APR_MASK))
		pr_info("BBox::UEC;40::19;SHDN_USER\n");
	if (pn & FIH_PON_APR_SYSTEM_CRASH)
		pr_info("BBox::UEC;40::20;SYSTEM_CRASH\n");
	if ((pn & FIH_PON_PMIC_C_KPDPWR) && (pf & FIH_POFF_S3_RESET))
		pr_info("BBox::UEC;40::21;HARD_RESET\n");
	if (pn & FIH_PON_PMIC_C_SMPL)
		pr_info("BBox::UEC;40::22;SMPL\n");
	if (pf & FIH_POFF_UVLO)
		pr_info("BBox::UEC;40::23;UVLO\n");
	if (pn & FIH_PON_PMIC_W_GP2)
		pr_info("BBox::UEC;40::24;GP2\n");
	if (pn & FIH_PON_APR_KERNEL_PANIC)
		pr_info("BBox::UEC;40::25;KERNEL_PANIC\n");
	if (pn & FIH_PON_APR_UNKNOWN_RESET)
		pr_info("BBox::UEC;40::26;UNKNOWN_RESET\n");
	if (pn & FIH_PON_APR_MODEM_FATAL)
		pr_info("BBox::UEC;40::27;MODEM_FATAL\n");
}

static int fih_apr_probe(struct platform_device *pdev)
{
	if (!pdev || !pdev->dev.of_node) {
		pr_err("%s: Unable to load device node\n", __func__);
		return -ENODEV;
	}

	fih_apr_property(pdev);
	fih_apr_bbslog();

	proc_create("poweroncause", 0, NULL, &fih_apr_fops_pon);
	proc_create("poweroffcause", 0, NULL, &fih_apr_fops_poff);
	proc_create("rebootreason", 0, NULL, &fih_apr_fops_rere);

	return 0;
}

static void fih_apr_remove(struct platform_device *pdev)
{
	remove_proc_entry("poweroncause", NULL);
	remove_proc_entry("poweroffcause", NULL);
	remove_proc_entry("rebootreason", NULL);
}

static const struct of_device_id fih_apr_dt_match[] = {
	{ .compatible = "fih_apr" },
	{}
};
MODULE_DEVICE_TABLE(of, fih_apr_dt_match);

static struct platform_driver fih_apr_driver = {
	.probe = fih_apr_probe,
	.remove = fih_apr_remove,
	.driver = {
		.name = "fih_apr",
		.of_match_table = fih_apr_dt_match,
	},
};
module_platform_driver(fih_apr_driver);

MODULE_DESCRIPTION("FIH APR proc driver");
MODULE_LICENSE("GPL");
