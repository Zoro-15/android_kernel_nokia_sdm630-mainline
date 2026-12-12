// SPDX-License-Identifier: GPL-2.0
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#ifdef CONFIG_PROC_CMDLINE_APPEND_ANDROID_FORCE_NORMAL_BOOT
#include <linux/build_bug.h>
#include <linux/string.h>
#include <asm/setup.h>
#endif
#include "internal.h"

#ifdef CONFIG_PROC_CMDLINE_APPEND_ANDROID_FORCE_NORMAL_BOOT
#define INITRAMFS_STR_SKIP "skip_initramfs"
#define INITRAMFS_STR_DROPPED "_kip_initramfs"
#define INITRAMFS_STR_WANT "want_initramfs"
#define ANDROID_FORCE_NORMAL_BOOT_STR "androidboot.force_normal_boot=1"

static char proc_command_line[COMMAND_LINE_SIZE];

static void __init proc_command_line_init(void)
{
	char *offset_addr;
	bool skip_found = false;

	BUILD_BUG_ON(sizeof(INITRAMFS_STR_SKIP) != sizeof(INITRAMFS_STR_WANT));
	BUILD_BUG_ON(sizeof(INITRAMFS_STR_DROPPED) != sizeof(INITRAMFS_STR_WANT));

	strscpy(proc_command_line, saved_command_line, sizeof(proc_command_line));

	offset_addr = strstr(proc_command_line, INITRAMFS_STR_SKIP);
	if (offset_addr) {
		memcpy(offset_addr, INITRAMFS_STR_WANT,
		       sizeof(INITRAMFS_STR_WANT) - 1);
		skip_found = true;
	}

	offset_addr = strstr(proc_command_line, INITRAMFS_STR_DROPPED);
	if (offset_addr) {
		memcpy(offset_addr, INITRAMFS_STR_WANT,
		       sizeof(INITRAMFS_STR_WANT) - 1);
		skip_found = true;
	}

	if (skip_found &&
	    !strstr(proc_command_line, ANDROID_FORCE_NORMAL_BOOT_STR)) {
		strlcat(proc_command_line, " " ANDROID_FORCE_NORMAL_BOOT_STR,
			sizeof(proc_command_line));
	}
}

static int cmdline_proc_show(struct seq_file *m, void *v)
{
	seq_puts(m, proc_command_line);
	seq_putc(m, '\n');
	return 0;
}

static int __init proc_cmdline_init(void)
{
	struct proc_dir_entry *pde;

	proc_command_line_init();

	pde = proc_create_single("cmdline", 0, NULL, cmdline_proc_show);
	pde_make_permanent(pde);
	pde->size = strlen(proc_command_line) + 1;
	return 0;
}
#else
static int cmdline_proc_show(struct seq_file *m, void *v)
{
	seq_puts(m, saved_command_line);
	seq_putc(m, '\n');
	return 0;
}

static int __init proc_cmdline_init(void)
{
	struct proc_dir_entry *pde;

	pde = proc_create_single("cmdline", 0, NULL, cmdline_proc_show);
	pde_make_permanent(pde);
	pde->size = saved_command_line_len + 1;
	return 0;
}
#endif
fs_initcall(proc_cmdline_init);
