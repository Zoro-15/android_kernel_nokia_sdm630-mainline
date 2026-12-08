// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2011-2013, The Linux Foundation. All rights reserved.
 */

#include <linux/delay.h>
#include <linux/debugfs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>

#if defined(CONFIG_DEBUG_FS)

#define FIH_DT_DEBUG_MAX_DEPTH 64

static void print_device_tree_nodename(struct device_node *node, int depth)
{
	struct device_node *child;
	char indent[255];
	int indent_len;

	if (!node || depth >= FIH_DT_DEBUG_MAX_DEPTH)
		return;

	indent_len = min_t(int, depth * 3, sizeof(indent) - 1);
	memset(indent, ' ', indent_len);
	indent[indent_len] = '\0';

	for_each_child_of_node(node, child) {
		pr_info("%s name = %s (%s)\n", indent, child->name, child->full_name);
		print_device_tree_nodename(child, depth + 1);
	}
}

static void print_child_node(struct device_node *node, int depth)
{
	struct device_node *child;
	struct property *properties;
	char indent[255];
	int indent_len;

	if (!node || depth >= FIH_DT_DEBUG_MAX_DEPTH)
		return;

	indent_len = min_t(int, depth * 3, sizeof(indent) - 1);
	memset(indent, ' ', indent_len);
	indent[indent_len] = '\0';

	for_each_child_of_node(node, child) {
		pr_info("%s{ name = %s (%s)\n", indent, child->name, child->full_name);
		pr_info("%s  type = %s\n", indent,
			(const char *)of_get_property(child, "device_type", NULL) ?: "<none>");

		for (properties = child->properties; properties != NULL;
		     properties = properties->next) {
			pr_info("%s  %s (%d)\n", indent,
				properties->name, properties->length);
		}

		print_child_node(child, depth + 1);
		pr_info("%s}\n", indent);
	}
}

static void print_device_tree_node(struct device_node *node)
{
	struct property *properties;

	if (!node)
		return;

	pr_info("{ name = %s (%s)\n", node->name, node->full_name);
	pr_info("  type = %s\n",
		(const char *)of_get_property(node, "device_type", NULL) ?: "<none>");

	for (properties = node->properties; properties != NULL;
	     properties = properties->next) {
		pr_info("  %s (%d)\n", properties->name, properties->length);
	}
	print_child_node(node, 1);
	pr_info("}\n");
}

static int parse_node_and_prop(const char __user *buf, size_t count,
			       char *node_name, size_t buf_size,
			       struct device_node **out_node, const char **out_prop)
{
	char *sep;

	if (count == 0 || count >= buf_size)
		return -EINVAL;
	if (copy_from_user(node_name, buf, count))
		return -EFAULT;

	node_name[count - 1] = '\0';
	sep = strchr(node_name, ':');
	if (!sep || sep[1] == '\0')
		return -EINVAL;

	*sep = '\0';
	*out_prop = sep + 1;
	*out_node = of_find_node_by_path(node_name);
	if (!*out_node)
		return -ENOENT;

	return 0;
}

static ssize_t dump_all_tree_name(struct file *file, char __user *ubuf,
				  size_t count, loff_t *ppos)
{
	struct device_node *root = of_find_node_by_path("/");

	if (root) {
		print_device_tree_nodename(root, 0);
		of_node_put(root);
	}
	return 0;
}

static ssize_t find_pro_by_name_write(struct file *file, const char __user *buf,
				      size_t count, loff_t *ppos)
{
	struct device_node *root;
	struct device_node *test_node = NULL;
	char node_name[125];

	if (count == 0 || count >= sizeof(node_name))
		return -EINVAL;
	if (copy_from_user(node_name, buf, count))
		return -EFAULT;
	node_name[count - 1] = '\0';

	root = of_find_node_by_path("/");
	if (root) {
		test_node = of_find_node_by_name(root, node_name);
		of_node_put(root);
	}
	if (test_node) {
		print_device_tree_node(test_node);
		of_node_put(test_node);
	} else {
		pr_info("not find\n");
	}

	return count;
}

static ssize_t find_pro_by_path_write(struct file *file, const char __user *buf,
				      size_t count, loff_t *ppos)
{
	struct device_node *test_node;
	char node_name[125];

	if (count == 0 || count >= sizeof(node_name))
		return -EINVAL;
	if (copy_from_user(node_name, buf, count))
		return -EFAULT;
	node_name[count - 1] = '\0';

	test_node = of_find_node_by_path(node_name);
	if (test_node) {
		print_device_tree_node(test_node);
		of_node_put(test_node);
	} else {
		pr_info("not find\n");
	}

	return count;
}

static ssize_t pp_of_u32_write(struct file *file, const char __user *buf,
			       size_t count, loff_t *ppos)
{
	struct device_node *test_node = NULL;
	const char *prop_name = NULL;
	char node_name[125];
	u32 tmp;
	int ret;

	ret = parse_node_and_prop(buf, count, node_name, sizeof(node_name),
				  &test_node, &prop_name);
	if (ret)
		return ret == -ENOENT ? count : ret;

	ret = of_property_read_u32(test_node, prop_name, &tmp);
	of_node_put(test_node);
	if (ret)
		pr_info("Unable to read\n");
	else
		pr_info("value = 0x%x\n", tmp);

	return count;
}

static ssize_t pp_of_string_write(struct file *file, const char __user *buf,
				  size_t count, loff_t *ppos)
{
	struct device_node *test_node = NULL;
	const char *prop_name = NULL;
	const char *data;
	char node_name[125];
	int ret;

	ret = parse_node_and_prop(buf, count, node_name, sizeof(node_name),
				  &test_node, &prop_name);
	if (ret)
		return ret == -ENOENT ? count : ret;

	data = of_get_property(test_node, prop_name, NULL);
	pr_info("value = %s\n", data ?: "<null>");
	of_node_put(test_node);

	return count;
}

static ssize_t pp_of_gpio_write(struct file *file, const char __user *buf,
				size_t count, loff_t *ppos)
{
	struct device_node *test_node = NULL;
	const char *prop_name = NULL;
	char node_name[125];
	int data;
	int ret;

	ret = parse_node_and_prop(buf, count, node_name, sizeof(node_name),
				  &test_node, &prop_name);
	if (ret)
		return ret == -ENOENT ? count : ret;

	data = of_get_named_gpio(test_node, prop_name, 0);
	of_node_put(test_node);
	pr_info("value = %d\n", data);

	return count;
}

static ssize_t pp_of_array_write(struct file *file, const char __user *buf,
				 size_t count, loff_t *ppos)
{
	struct device_node *test_node = NULL;
	const char *prop_name = NULL;
	const char *data;
	char node_name[125];
	int i, len = 0;
	int ret;

	ret = parse_node_and_prop(buf, count, node_name, sizeof(node_name),
				  &test_node, &prop_name);
	if (ret)
		return ret == -ENOENT ? count : ret;

	data = of_get_property(test_node, prop_name, &len);
	if (data) {
		pr_info("value =");
		for (i = 0; i < len; i++) {
			pr_cont(" 0x%x", (unsigned char)data[i]);
			if (i != 0 && i % 12 == 0)
				pr_cont("\n");
		}
		pr_cont("\n");
	}
	of_node_put(test_node);

	return count;
}

static ssize_t pp_of_point_write(struct file *file, const char __user *buf,
				 size_t count, loff_t *ppos)
{
	struct device_node *test_node = NULL;
	struct device_node *find_np;
	const char *prop_name = NULL;
	char node_name[125];
	int ret;

	ret = parse_node_and_prop(buf, count, node_name, sizeof(node_name),
				  &test_node, &prop_name);
	if (ret)
		return ret == -ENOENT ? count : ret;

	find_np = of_parse_phandle(test_node, prop_name, 0);
	of_node_put(test_node);
	if (find_np) {
		print_device_tree_node(find_np);
		of_node_put(find_np);
	}

	return count;
}

static const struct file_operations dump_all_tree_ops = {
	.read = dump_all_tree_name,
};
static const struct file_operations find_pro_by_name_ops = {
	.write = find_pro_by_name_write,
};
static const struct file_operations find_pro_by_path_ops = {
	.write = find_pro_by_path_write,
};
static const struct file_operations pp_of_u32_ops = {
	.write = pp_of_u32_write,
};
static const struct file_operations pp_of_string_ops = {
	.write = pp_of_string_write,
};
static const struct file_operations pp_of_gpio_ops = {
	.write = pp_of_gpio_write,
};
static const struct file_operations pp_of_array_ops = {
	.write = pp_of_array_write,
};
static const struct file_operations pp_of_point_ops = {
	.write = pp_of_point_write,
};

static struct dentry *dt_ctrl_dent;

static void device_tree_debugfs_init(void)
{
	static const struct {
		const char *name;
		const struct file_operations *fops;
	} entries[] = {
		{ "dump_all_tree", &dump_all_tree_ops },
		{ "find_pp_by_name", &find_pro_by_name_ops },
		{ "find_pp_by_path", &find_pro_by_path_ops },
		{ "pp_of_u32", &pp_of_u32_ops },
		{ "pp_of_string", &pp_of_string_ops },
		{ "pp_of_gpio", &pp_of_gpio_ops },
		{ "pp_of_array", &pp_of_array_ops },
		{ "pp_of_point", &pp_of_point_ops },
	};
	int i;

	dt_ctrl_dent = debugfs_create_dir("device_tree_info", NULL);
	if (IS_ERR(dt_ctrl_dent)) {
		dt_ctrl_dent = NULL;
		return;
	}

	for (i = 0; i < ARRAY_SIZE(entries); i++)
		debugfs_create_file(entries[i].name, 0600, dt_ctrl_dent,
				    NULL, entries[i].fops);
}

static void device_tree_debugfs_exit(void)
{
	debugfs_remove_recursive(dt_ctrl_dent);
	dt_ctrl_dent = NULL;
}

#else
static void device_tree_debugfs_init(void) { }
static void device_tree_debugfs_exit(void) { }
#endif

static int __init device_tree_info_init(void)
{
	device_tree_debugfs_init();
	return 0;
}
module_init(device_tree_info_init);

static void __exit device_tree_info_exit(void)
{
	device_tree_debugfs_exit();
}
module_exit(device_tree_info_exit);
MODULE_DESCRIPTION("FIH device tree debug driver");
MODULE_LICENSE("GPL v2");
