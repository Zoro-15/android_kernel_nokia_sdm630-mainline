// SPDX-License-Identifier: GPL-2.0-only
/*
 * FIH SKU XML to modem cust_nv writer and /proc/mdm_sku_xml reader
 * Forward-ported from 4.19 CAF driver to Linux 6.18.
 */

#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "fih_ramtable.h"
#include "fih_update_sku.h"

#define FIH_CUST_NV_ST_ADDR	FIH_MODEM_CUST_NV_BASE
#define FIH_CUST_NV_ST_SIZE	FIH_MODEM_CUST_NV_SIZE

#define CUST_BIN_OFFSET		256
#define PATH_XML		"/mnt/vendor/persist/SKUID_profileInfo.xml"

static const char ftm_xml[] = "<Profile-Info>\n\
    <Brand>FTM</Brand>\n\
    <Locale>FTM</Locale>\n\
    <Carrier>FTM</Carrier>\n\
</Profile-Info>\n";

static const char aos_xml[] = "<Profile-Info>\n\
    <Brand>FIH Generic</Brand>\n\
    <Locale>FIH Generic</Locale>\n\
    <Carrier>FIH Generic</Carrier>\n\
</Profile-Info>\n";

static int fih_write_sku_to_cust(const char *xml, size_t len)
{
	void __iomem *base;
	size_t write_len;

	if (!xml)
		return 0;

	base = ioremap(FIH_CUST_NV_ST_ADDR, FIH_CUST_NV_ST_SIZE);
	if (!base) {
		pr_err("[%s] ioremap fail\n", __func__);
		return 0;
	}

	write_len = min_t(size_t, len, CUST_BIN_OFFSET - 1);
	if (len >= CUST_BIN_OFFSET)
		pr_err("[%s] warning: fsize (%zu >= %d)\n", __func__, len,
		       CUST_BIN_OFFSET);

	memcpy_toio(base + (SZ_2M - CUST_BIN_OFFSET), xml, write_len);
	writeb('\0', base + (SZ_2M - CUST_BIN_OFFSET) + write_len);
	iounmap(base);

	return 1;
}

static int fih_ftm_sku_to_cust(void)
{
	if (!fih_write_sku_to_cust(ftm_xml, strlen(ftm_xml)))
		return 0;

	pr_info("[%s] done\n", __func__);
	return 3;
}

static int fih_aos_sku_to_cust(void)
{
	if (!fih_write_sku_to_cust(aos_xml, strlen(aos_xml)))
		return 0;

	pr_info("[%s] done\n", __func__);
	return 2;
}

int fih_update_sku_to_cust(void)
{
	struct file *fp;
	char *buf_manu;
	loff_t fsize;
	loff_t pos = 0;
	size_t read_len;
	ssize_t output_size;
	int ret;

	if (strstr(saved_command_line, "androidboot.mode=2") != NULL) {
		pr_info("[%s] ftm\n", __func__);
		return fih_ftm_sku_to_cust();
	}

	pr_info("[%s] aos\n", __func__);

	fp = filp_open(PATH_XML, O_RDONLY, 0);
	if (IS_ERR(fp)) {
		pr_err("[%s] fail to open %s\n", __func__, PATH_XML);
		return fih_aos_sku_to_cust();
	}

	fsize = i_size_read(file_inode(fp));
	if (fsize <= 0) {
		pr_err("[%s] invalid size %lld for %s\n", __func__, fsize, PATH_XML);
		filp_close(fp, NULL);
		return fih_aos_sku_to_cust();
	}

	read_len = min_t(size_t, (size_t)fsize, CUST_BIN_OFFSET - 1);
	buf_manu = kzalloc(read_len + 1, GFP_KERNEL);
	if (!buf_manu) {
		filp_close(fp, NULL);
		return fih_aos_sku_to_cust();
	}

	output_size = kernel_read(fp, buf_manu, read_len, &pos);
	filp_close(fp, NULL);
	if (output_size < 0 || (size_t)output_size < read_len) {
		pr_err("[%s] fail to read %s (%zd)\n", __func__, PATH_XML,
		       output_size);
		kfree(buf_manu);
		return fih_aos_sku_to_cust();
	}

	buf_manu[read_len] = '\0';
	ret = fih_write_sku_to_cust(buf_manu, read_len);
	kfree(buf_manu);
	if (!ret)
		return 0;

	pr_info("[%s] done\n", __func__);
	return 1;
}
EXPORT_SYMBOL(fih_update_sku_to_cust);

#define FIH_SKU_PROC_NAME	"mdm_sku_xml"

static int fih_sku_proc_show(struct seq_file *s, void *v)
{
	void __iomem *buf;
	char kbuf[CUST_BIN_OFFSET];
	size_t len;

	buf = ioremap(FIH_CUST_NV_ST_ADDR, FIH_CUST_NV_ST_SIZE);
	if (!buf)
		return 0;

	memcpy_fromio(kbuf, buf + (SZ_2M - CUST_BIN_OFFSET), CUST_BIN_OFFSET);
	iounmap(buf);

	len = strnlen(kbuf, CUST_BIN_OFFSET);
	seq_write(s, kbuf, len);
	return 0;
}

static int fih_sku_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_sku_proc_show, NULL);
}

static const struct proc_ops fih_sku_proc_ops = {
	.proc_open    = fih_sku_proc_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

static int __init fih_update_sku_init(void)
{
	if (!proc_create(FIH_SKU_PROC_NAME, 0444, NULL, &fih_sku_proc_ops)) {
		pr_err("fail to create proc/%s\n", FIH_SKU_PROC_NAME);
		return -ENOMEM;
	}

	return 0;
}

static void __exit fih_update_sku_exit(void)
{
	remove_proc_entry(FIH_SKU_PROC_NAME, NULL);
}

module_init(fih_update_sku_init);
module_exit(fih_update_sku_exit);

MODULE_DESCRIPTION("FIH SKU XML proc driver");
MODULE_LICENSE("GPL");
