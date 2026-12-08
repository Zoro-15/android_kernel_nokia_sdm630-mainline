// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2011-2013, The Linux Foundation. All rights reserved.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>

#include "fih_camera_dev.h"

enum fih_camera_slot_id {
	FIH_CAM_SLOT_BACK = 0,
	FIH_CAM_SLOT_FRONT,
	FIH_CAM_SLOT_AUX,
	FIH_CAM_SLOT_WIDE,
	FIH_CAM_SLOT_MAX,
};

struct fih_camera_sensor_info {
	const char *proc_name;
	char sensor_name[32];
	int position;
	struct proc_dir_entry *entry;
};

static struct fih_camera_sensor_info cam_info[FIH_CAM_SLOT_MAX] = {
	[FIH_CAM_SLOT_BACK]  = { .proc_name = "cam_back" },
	[FIH_CAM_SLOT_FRONT] = { .proc_name = "cam_front" },
	[FIH_CAM_SLOT_AUX]   = { .proc_name = "cam_aux" },
	[FIH_CAM_SLOT_WIDE]  = { .proc_name = "cam_wide" },
};

static int fih_camera_dev_show(struct seq_file *m, void *v)
{
	const struct fih_camera_sensor_info *info = m->private;

	seq_printf(m, "%s : %d\n", info->sensor_name, info->position);
	return 0;
}

static int fih_camera_dev_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, fih_camera_dev_show, pde_data(inode));
}

static const struct proc_ops fih_camera_dev_proc_ops = {
	.proc_open    = fih_camera_dev_proc_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = single_release,
};

int fih_camera_dev_register(const char *sensor_name, int position)
{
	struct fih_camera_sensor_info *slot;
	enum fih_camera_slot_id idx;

	if (!sensor_name || !sensor_name[0])
		return -EINVAL;

	switch (position) {
	case FIH_CAM_POS_BACK:
		idx = FIH_CAM_SLOT_BACK;
		break;
	case FIH_CAM_POS_FRONT:
		idx = FIH_CAM_SLOT_FRONT;
		break;
	case FIH_CAM_POS_AUX:
		if (!strcmp(sensor_name, "hi846"))
			idx = FIH_CAM_SLOT_WIDE;
		else
			idx = FIH_CAM_SLOT_AUX;
		break;
	default:
		pr_err("%s: invalid position %d\n", __func__, position);
		return -EINVAL;
	}

	slot = &cam_info[idx];
	strscpy(slot->sensor_name, sensor_name, sizeof(slot->sensor_name));
	slot->position = position;

	if (!slot->entry) {
		slot->entry = proc_create_data(slot->proc_name, 0444, NULL,
					       &fih_camera_dev_proc_ops, slot);
		if (!slot->entry) {
			pr_err("%s: fail create %s proc\n", __func__,
			       slot->proc_name);
			return -ENOMEM;
		}
	}

	return 0;
}
EXPORT_SYMBOL(fih_camera_dev_register);

#if __has_include(<soc/qcom/camera2.h>) || __has_include(<soc/qcom/camera2-legacy.h>)
int fih_camera_dev_init(struct msm_camera_sensor_slave_info *slave_info)
{
	if (!slave_info)
		return -EINVAL;

	return fih_camera_dev_register(slave_info->sensor_name,
				       slave_info->sensor_init_params.position);
}
EXPORT_SYMBOL(fih_camera_dev_init);
#endif

static void __exit fih_camera_dev_exit(void)
{
	int i;

	for (i = 0; i < FIH_CAM_SLOT_MAX; i++) {
		if (cam_info[i].entry) {
			remove_proc_entry(cam_info[i].proc_name, NULL);
			cam_info[i].entry = NULL;
		}
	}
}
module_exit(fih_camera_dev_exit);

MODULE_DESCRIPTION("FIH camera sensor procfs driver");
MODULE_LICENSE("GPL");
