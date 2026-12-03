// SPDX-License-Identifier: GPL-2.0-only
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include "fih_touch.h"

#define FIH_PROC_DIR			"AllHWList"
#define FIH_PROC_TOUCH_PATH		"AllHWList/Touch"
#define FIH_PROC_TP_SELF_TEST		"AllHWList/tp_self_test"
#define FIH_PROC_TP_IC_FW_VER		"AllHWList/tp_fw_ver"
#define FIH_PROC_TP_UPGRADE		"AllHWList/tp_upgrade"
#define FIH_PROC_TP_FILE_FW_FW		"AllHWList/tp_fwim_ver"
#define FIH_PROC_TP_VENDOR		"AllHWList/tp_vendor"
#define FIH_PROC_TP_DOUBLE_TAP		"AllHWList/tp_double_tap"
#define FIH_PROC_TP_ALT_RST		"AllHWList/tp_alt_rst"
#define FIH_PROC_TP_ALT_ST_COUNT	"AllHWList/tp_alt_st_count"
#define FIH_PROC_TP_ALT_ST_ENABLE	"AllHWList/tp_alt_st_enable"

struct fih_touch_cb touch_cb;
int tp_probe_success;
int gdouble_tap_enable;

static char fih_touch[32] = "unknown";

void fih_info_set_touch(char *info)
{
	pr_info("F@Touch Touch Firmware Set\n");
	strscpy(fih_touch, info, sizeof(fih_touch));
}

static int fih_touch_read_show(struct seq_file *m, void *v)
{
	seq_printf(m, "%s\n", fih_touch);
	return 0;
}

static int touchinfo_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_read_show, NULL);
}

static const struct proc_ops touch_info_file_ops = {
	.proc_open	= touchinfo_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_self_test_show(struct seq_file *m, void *v)
{
	if (touch_cb.touch_selftest_result)
		seq_printf(m, "%d\n", touch_cb.touch_selftest_result());
	return 0;
}

static int fih_touch_self_test_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_self_test_show, NULL);
}

static ssize_t fih_touch_self_test_proc_write(struct file *file,
	const char __user *buffer, size_t count, loff_t *ppos)
{
	if (touch_cb.touch_selftest)
		touch_cb.touch_selftest();
	return count;
}

static const struct proc_ops touch_self_test_proc_file_ops = {
	.proc_open	= fih_touch_self_test_proc_open,
	.proc_read	= seq_read,
	.proc_write	= fih_touch_self_test_proc_write,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_read_fwver_show(struct seq_file *m, void *v)
{
	char fwver[30] = {0};

	if (touch_cb.touch_tpfwver_read) {
		touch_cb.touch_tpfwver_read(fwver);
		seq_printf(m, "%s", fwver);
	}
	return 0;
}

static int fih_touch_fwver_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_read_fwver_show, NULL);
}

static const struct proc_ops touch_fwver_proc_file_ops = {
	.proc_open	= fih_touch_fwver_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_read_fwimver_show(struct seq_file *m, void *v)
{
	char fwimver[30] = {0};

	if (touch_cb.touch_tpfwimver_read) {
		touch_cb.touch_tpfwimver_read(fwimver);
		seq_printf(m, "%s", fwimver);
	}
	return 0;
}

static int fih_touch_fwimver_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_read_fwimver_show, NULL);
}

static const struct proc_ops touch_fwimver_proc_file_ops = {
	.proc_open	= fih_touch_fwimver_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_upgrade_read_show(struct seq_file *m, void *v)
{
	char upgrade_flag[10] = {0};

	if (touch_cb.touch_fwupgrade_read) {
		touch_cb.touch_fwupgrade_read(upgrade_flag);
		seq_printf(m, "%s", upgrade_flag);
	}
	return 0;
}

static int fih_touch_upgrade_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_upgrade_read_show, NULL);
}

static ssize_t fih_touch_upgrade_proc_write(struct file *file,
	const char __user *buffer, size_t count, loff_t *ppos)
{
	char buf[16];
	unsigned int input = 0;

	if (!touch_cb.touch_fwupgrade || count < 1)
		return -EINVAL;

	if (copy_from_user(buf, buffer, min(count, sizeof(buf) - 1)))
		return -EFAULT;
	buf[min(count, sizeof(buf) - 1)] = '\0';

	if (kstrtouint(buf, 10, &input))
		return -EINVAL;

	touch_cb.touch_fwupgrade(input);
	return count;
}

static const struct proc_ops touch_upgrade_proc_file_ops = {
	.proc_open	= fih_touch_upgrade_proc_open,
	.proc_read	= seq_read,
	.proc_write	= fih_touch_upgrade_proc_write,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_read_vendor_show(struct seq_file *m, void *v)
{
	char vendor[30] = {0};

	if (touch_cb.touch_vendor_read) {
		touch_cb.touch_vendor_read(vendor);
		seq_printf(m, "%s", vendor);
	}
	return 0;
}

static int fih_touch_vendor_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_read_vendor_show, NULL);
}

static const struct proc_ops touch_vendor_proc_file_ops = {
	.proc_open	= fih_touch_vendor_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_double_tap_read_show(struct seq_file *m, void *v)
{
	if (touch_cb.touch_double_tap_read)
		seq_printf(m, "%u\n", touch_cb.touch_double_tap_read());
	return 0;
}

static int fih_touch_double_tap_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_double_tap_read_show, NULL);
}

static ssize_t fih_touch_double_tap_proc_write(struct file *file,
	const char __user *buffer, size_t count, loff_t *ppos)
{
	char buf[16];
	unsigned int double_tap = 0;

	if (!touch_cb.touch_double_tap_write || count < 1)
		return -EINVAL;

	if (copy_from_user(buf, buffer, min(count, sizeof(buf) - 1)))
		return -EFAULT;
	buf[min(count, sizeof(buf) - 1)] = '\0';

	if (kstrtouint(buf, 10, &double_tap))
		return -EINVAL;

	if (double_tap != 0 && double_tap != 1)
		return -EINVAL;

	touch_cb.touch_double_tap_write(double_tap);
	return count;
}

static const struct proc_ops touch_double_tap_proc_file_ops = {
	.proc_open	= fih_touch_double_tap_proc_open,
	.proc_read	= seq_read,
	.proc_write	= fih_touch_double_tap_proc_write,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_alt_rst_show(struct seq_file *m, void *v)
{
	return 0;
}

static int fih_touch_alt_rst_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_alt_rst_show, NULL);
}

static ssize_t fih_touch_alt_rst_proc_write(struct file *file,
	const char __user *buffer, size_t count, loff_t *ppos)
{
	char buf[16];
	unsigned int val = 0;

	if (!touch_cb.touch_alt_rst || count < 1)
		return -EINVAL;

	if (copy_from_user(buf, buffer, min(count, sizeof(buf) - 1)))
		return -EFAULT;
	buf[min(count, sizeof(buf) - 1)] = '\0';

	if (kstrtouint(buf, 10, &val))
		return -EINVAL;

	touch_cb.touch_alt_rst(val);
	return count;
}

static const struct proc_ops touch_alt_rst_file_ops = {
	.proc_open	= fih_touch_alt_rst_proc_open,
	.proc_read	= seq_read,
	.proc_write	= fih_touch_alt_rst_proc_write,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_alt_st_count_show(struct seq_file *m, void *v)
{
	if (touch_cb.touch_alt_st_count)
		seq_printf(m, "%d\n", touch_cb.touch_alt_st_count(0));
	return 0;
}

static int fih_touch_alt_st_count_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_alt_st_count_show, NULL);
}

static const struct proc_ops touch_alt_st_count_file_ops = {
	.proc_open	= fih_touch_alt_st_count_proc_open,
	.proc_read	= seq_read,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int fih_touch_alt_st_enable_show(struct seq_file *m, void *v)
{
	return 0;
}

static int fih_touch_alt_st_enable_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_touch_alt_st_enable_show, NULL);
}

static ssize_t fih_touch_alt_st_enable_proc_write(struct file *file,
	const char __user *buffer, size_t count, loff_t *ppos)
{
	char buf[16];
	unsigned int val = 0;

	if (!touch_cb.touch_alt_st_enable || count < 1)
		return -EINVAL;

	if (copy_from_user(buf, buffer, min(count, sizeof(buf) - 1)))
		return -EFAULT;
	buf[min(count, sizeof(buf) - 1)] = '\0';

	if (kstrtouint(buf, 10, &val) || (val != 0 && val != 1))
		return -EINVAL;

	touch_cb.touch_alt_st_enable(val);
	return count;
}

static const struct proc_ops touch_alt_st_enable_file_ops = {
	.proc_open	= fih_touch_alt_st_enable_proc_open,
	.proc_read	= seq_read,
	.proc_write	= fih_touch_alt_st_enable_proc_write,
	.proc_lseek	= seq_lseek,
	.proc_release	= single_release,
};

static int __init fih_touch_init(void)
{
	if (!tp_probe_success)
		return 0;

	proc_mkdir(FIH_PROC_DIR, NULL);
	proc_create(FIH_PROC_TOUCH_PATH, 0, NULL, &touch_info_file_ops);
	proc_create(FIH_PROC_TP_SELF_TEST, 0, NULL, &touch_self_test_proc_file_ops);
	proc_create(FIH_PROC_TP_IC_FW_VER, 0, NULL, &touch_fwver_proc_file_ops);
	proc_create(FIH_PROC_TP_FILE_FW_FW, 0, NULL, &touch_fwimver_proc_file_ops);
	proc_create(FIH_PROC_TP_UPGRADE, 0, NULL, &touch_upgrade_proc_file_ops);
	proc_create(FIH_PROC_TP_VENDOR, 0, NULL, &touch_vendor_proc_file_ops);
	proc_create(FIH_PROC_TP_DOUBLE_TAP, 0, NULL, &touch_double_tap_proc_file_ops);
	proc_create(FIH_PROC_TP_ALT_RST, 0, NULL, &touch_alt_rst_file_ops);
	proc_create(FIH_PROC_TP_ALT_ST_COUNT, 0, NULL, &touch_alt_st_count_file_ops);
	proc_create(FIH_PROC_TP_ALT_ST_ENABLE, 0, NULL, &touch_alt_st_enable_file_ops);

	return 0;
}

static void __exit fih_touch_exit(void)
{
	if (!tp_probe_success)
		return;

	remove_proc_entry(FIH_PROC_TP_IC_FW_VER, NULL);
	remove_proc_entry(FIH_PROC_TP_FILE_FW_FW, NULL);
	remove_proc_entry(FIH_PROC_TP_UPGRADE, NULL);
	remove_proc_entry(FIH_PROC_TP_VENDOR, NULL);
	remove_proc_entry(FIH_PROC_TP_DOUBLE_TAP, NULL);
}

late_initcall(fih_touch_init);
module_exit(fih_touch_exit);
