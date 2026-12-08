// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2011-2013, The Linux Foundation. All rights reserved.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define NODE_NAME	"fih_info_management"
#define PP_NAME_SIZE	125

static char pp_name[PP_NAME_SIZE];
static struct device_node *fih_dt_node;

static int fih_dt_proc_open(struct seq_file *m, void *v)
{
	const char *ret_data;

	if (!fih_dt_node || strlen(pp_name) <= 1) {
		seq_puts(m, "error pp\n");
		return 0;
	}

	ret_data = of_get_property(fih_dt_node, pp_name, NULL);
	if (!ret_data)
		seq_puts(m, "error pp\n");
	else
		seq_printf(m, "%s=%s\n", pp_name, ret_data);

	return 0;
}

static ssize_t fih_dt_proc_write(struct file *file, const char __user *buffer,
				 size_t count, loff_t *data)
{
	const char *ret_data;

	if (!fih_dt_node)
		return -ENODEV;

	if (count <= 2 || count >= PP_NAME_SIZE) {
		pr_info("input node invalid\n");
		return -EINVAL;
	}

	if (copy_from_user(pp_name, buffer, count)) {
		pr_info("copy_from_user fail\n");
		return -EFAULT;
	}

	pp_name[count - 1] = '\0';
	ret_data = of_get_property(fih_dt_node, pp_name, NULL);

	if (!ret_data)
		pr_err("value = NULL\n");
	else
		pr_err("value = %s\n", ret_data);

	return count;
}

static int fih_dt_seq_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_dt_proc_open, NULL);
}

static const struct proc_ops dtinfo_new_file_ops = {
	.proc_open    = fih_dt_seq_proc_open,
	.proc_read    = seq_read,
	.proc_write   = fih_dt_proc_write,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int __init fih_dt_init(void)
{
	struct proc_dir_entry *entry;
	struct device_node *root;

	root = of_find_node_by_path("/");
	if (root) {
		fih_dt_node = of_find_node_by_name(root, NODE_NAME);
		of_node_put(root);
	}
	if (!fih_dt_node) {
		pr_info("fih_dt_node is NULL\n");
		return -ENODEV;
	}

	entry = proc_create("dt_info", 0644, NULL, &dtinfo_new_file_ops);
	if (!entry) {
		pr_info("fih_dt_init : unable to create /proc entry\n");
		of_node_put(fih_dt_node);
		fih_dt_node = NULL;
		return -ENOMEM;
	}

	memset(pp_name, 0, PP_NAME_SIZE);
	pr_info("fih_dt loaded\n");
	return 0;
}

static void __exit fih_dt_exit(void)
{
	remove_proc_entry("dt_info", NULL);
	of_node_put(fih_dt_node);
	fih_dt_node = NULL;
	pr_info("dt_info module is unloaded\n");
}

late_initcall(fih_dt_init);
module_exit(fih_dt_exit);
MODULE_AUTHOR("IdaChiang");
MODULE_DESCRIPTION("FIH Device Tree Information");
MODULE_LICENSE("GPL");
