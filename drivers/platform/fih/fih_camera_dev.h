/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __FIH_CAMERA_DEV_H
#define __FIH_CAMERA_DEV_H

#define FIH_CAM_POS_BACK	0
#define FIH_CAM_POS_FRONT	1
#define FIH_CAM_POS_AUX		0x100

int fih_camera_dev_register(const char *sensor_name, int position);

#if __has_include(<soc/qcom/camera2.h>)
#include <soc/qcom/camera2.h>
int fih_camera_dev_init(struct msm_camera_sensor_slave_info *slave_info);
#elif __has_include(<soc/qcom/camera2-legacy.h>)
#include <soc/qcom/camera2-legacy.h>
int fih_camera_dev_init(struct msm_camera_sensor_slave_info *slave_info);
#endif

#endif /* __FIH_CAMERA_DEV_H */
