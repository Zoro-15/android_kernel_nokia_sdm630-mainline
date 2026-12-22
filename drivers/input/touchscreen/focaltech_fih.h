/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * FocalTech FT8716 touchscreen driver with FIH DT2W support.
 *
 * Copyright (c) 2010-2016, Focaltech Ltd. All rights reserved.
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */

#ifndef __FOCALTECH_FIH_H__
#define __FOCALTECH_FIH_H__

#include <linux/atomic.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/touchscreen.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/regulator/consumer.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#define FTS_DRIVER_NAME			"fts_ts"

#define FTS_CHIP_ID_FT8716		0x87

#define FTS_MAX_POINTS			10
#define FTS_MAX_ID			0x0F
#define FTS_ONE_TCH_LEN			6
#define FTS_TCH_HDR_LEN			3

#define FTS_TOUCH_POINT_NUM		2
#define FTS_TOUCH_EVENT_POS		3
#define FTS_TOUCH_X_H_POS		3
#define FTS_TOUCH_X_L_POS		4
#define FTS_TOUCH_ID_POS		5
#define FTS_TOUCH_Y_H_POS		5
#define FTS_TOUCH_Y_L_POS		6
#define FTS_TOUCH_PRE_POS		7
#define FTS_TOUCH_AREA_POS		8

#define FTS_TOUCH_DOWN			0
#define FTS_TOUCH_UP			1
#define FTS_TOUCH_CONTACT		2

/* FocalTech register map */
#define FTS_REG_WORKMODE		0x00
#define FTS_REG_WORKMODE_FACTORY	0x40
#define FTS_REG_FLOW_WORK_CNT		0x91
#define FTS_REG_CHIP_ID			0xA3
#define FTS_REG_POWER_MODE		0xA5
#define FTS_REG_POWER_MODE_SLEEP	0x03
#define FTS_REG_FW_VER			0xA6
#define FTS_REG_VENDOR_ID		0xA8
#define FTS_REG_GESTURE_EN		0xD0
#define FTS_REG_GESTURE_MASK_1		0xD1
#define FTS_REG_GESTURE_MASK_2		0xD2
#define FTS_REG_GESTURE_OUTPUT		0xD3
#define FTS_REG_GESTURE_MASK_3		0xD5
#define FTS_REG_GESTURE_MASK_4		0xD6
#define FTS_REG_GESTURE_MASK_5		0xD7
#define FTS_REG_GESTURE_MASK_6		0xD8
#define FTS_REG_ESD_SATURATE		0xED
#define FTS_ESD_SATURATE_VAL		0xAA

/* Gesture definitions */
#define FTS_GESTURE_DOUBLECLICK		0x24
#define FTS_GESTURE_HEADER_LEN		8

/* Timing constants (ms) */
#define FTS_RESET_HOLD_MS		20
#define FTS_RESET_READY_MS		200
#define FTS_ID_POLL_INTERVAL_MS		20
#define FTS_ID_POLL_TIMEOUT_MS		300
#define FTS_ESD_POLL_MS			1000
#define FTS_ESD_HOLD_MAX		5

struct fts_fih_data {
	struct i2c_client *client;
	struct input_dev *input_dev;
	struct touchscreen_properties prop;
	struct gpio_desc *reset_gpio;
	struct regulator *vdd;
	struct regulator *vcc_i2c;
	struct notifier_block fb_notif;
	struct delayed_work esd_work;
	struct mutex i2c_lock;
	struct mutex pm_lock;
	spinlock_t irq_lock;
	atomic_t irq_active;
	u8 *point_buf;
	size_t point_buf_size;
	u32 max_touch_num;
	u8 chip_id;
	u8 fw_ver;
	u8 flow_work_cnt_last;
	u8 flow_work_hold_cnt;
	bool irq_disabled;
	bool suspended;
	bool gesture_active;
};

extern int gdouble_tap_enable;
void fts_tp_lcm_suspend(void);

#endif /* __FOCALTECH_FIH_H__ */
