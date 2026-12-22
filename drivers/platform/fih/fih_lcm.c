// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */
#include <linux/fih_proc.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include "fih_lcm.h"

int HDR_enable;

static char fih_awer_cnt[32] = "unknown";
static char fih_awer_status[32] = "unknown";

void fih_awer_cnt_set(char *info)
{
	strscpy(fih_awer_cnt, info, sizeof(fih_awer_cnt));
}
EXPORT_SYMBOL(fih_awer_cnt_set);

void fih_awer_status_set(char *info)
{
	strscpy(fih_awer_status, info, sizeof(fih_awer_status));
}
EXPORT_SYMBOL(fih_awer_status_set);

static int fih_awer_cnt_read_proc(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", fih_awer_cnt);
	return 0;
}

static int fih_awer_cnt_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_awer_cnt_read_proc, NULL);
}

static const struct proc_ops awer_cnt_operations = {
	.proc_open	= fih_awer_cnt_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_awer_status_read_proc(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", fih_awer_status);
	return 0;
}

static int fih_awer_status_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_awer_status_read_proc, NULL);
}

static const struct proc_ops awer_status_operations = {
	.proc_open	= fih_awer_status_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static struct proc_dir_entry *fih_lcm0_dir;

static int __init fih_lcm_init(void)
{
	struct proc_dir_entry *parent = fih_allhwlist_dir();

	if (!parent)
		return -ENOMEM;

	fih_lcm0_dir = proc_mkdir("LCM0", parent);
	if (!fih_lcm0_dir)
		return -ENOMEM;

	if (!proc_create("awer_cnt", 0444, fih_lcm0_dir, &awer_cnt_operations))
		pr_err("Unable to create /proc/AllHWList/LCM0/awer_cnt\n");

	if (!proc_create("awer_status", 0444, fih_lcm0_dir, &awer_status_operations))
		pr_err("Unable to create /proc/AllHWList/LCM0/awer_status\n");

	return 0;
}

static void __exit fih_lcm_exit(void)
{
	if (!fih_lcm0_dir)
		return;

	remove_proc_entry("awer_cnt", fih_lcm0_dir);
	remove_proc_entry("awer_status", fih_lcm0_dir);
	remove_proc_entry("LCM0", fih_allhwlist_dir());
}

late_initcall(fih_lcm_init);
module_exit(fih_lcm_exit);
