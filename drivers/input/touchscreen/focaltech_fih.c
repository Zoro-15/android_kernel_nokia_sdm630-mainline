// SPDX-License-Identifier: GPL-2.0-only
/*
 * FocalTech FT8716 touchscreen driver with FIH DT2W support.
 *
 * Copyright (c) 2010-2016, Focaltech Ltd. All rights reserved.
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/fb.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/pm_wakeup.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#include "../../platform/fih/fih_touch.h"
#include "focaltech_fih.h"

static struct fts_fih_data *g_fts_data;

int gdouble_tap_enable;
EXPORT_SYMBOL(gdouble_tap_enable);

static int fts_i2c_read(struct fts_fih_data *ts, u8 *wbuf, u16 wlen,
			u8 *rbuf, u16 rlen)
{
	struct i2c_msg msgs[2];
	int num_msgs;
	int ret;

	mutex_lock(&ts->i2c_lock);
	if (wbuf && wlen) {
		msgs[0].addr = ts->client->addr;
		msgs[0].flags = 0;
		msgs[0].len = wlen;
		msgs[0].buf = wbuf;

		msgs[1].addr = ts->client->addr;
		msgs[1].flags = I2C_M_RD;
		msgs[1].len = rlen;
		msgs[1].buf = rbuf;
		num_msgs = 2;
	} else {
		msgs[0].addr = ts->client->addr;
		msgs[0].flags = I2C_M_RD;
		msgs[0].len = rlen;
		msgs[0].buf = rbuf;
		num_msgs = 1;
	}

	ret = i2c_transfer(ts->client->adapter, msgs, num_msgs);
	mutex_unlock(&ts->i2c_lock);

	if (ret < 0)
		return ret;
	return ret == num_msgs ? 0 : -EIO;
}

static int fts_i2c_read_reg(struct fts_fih_data *ts, u8 reg, u8 *val)
{
	return fts_i2c_read(ts, &reg, 1, val, 1);
}

static int fts_i2c_write_reg(struct fts_fih_data *ts, u8 reg, u8 val)
{
	u8 buf[2] = { reg, val };
	struct i2c_msg msg = {
		.addr = ts->client->addr,
		.flags = 0,
		.len = sizeof(buf),
		.buf = buf,
	};
	int ret;

	mutex_lock(&ts->i2c_lock);
	ret = i2c_transfer(ts->client->adapter, &msg, 1);
	mutex_unlock(&ts->i2c_lock);

	if (ret < 0)
		return ret;
	return ret == 1 ? 0 : -EIO;
}

static void fts_irq_disable(struct fts_fih_data *ts)
{
	unsigned long flags;

	spin_lock_irqsave(&ts->irq_lock, flags);
	if (!ts->irq_disabled) {
		disable_irq_nosync(ts->client->irq);
		ts->irq_disabled = true;
	}
	spin_unlock_irqrestore(&ts->irq_lock, flags);
}

static void fts_irq_enable(struct fts_fih_data *ts)
{
	unsigned long flags;

	spin_lock_irqsave(&ts->irq_lock, flags);
	if (ts->irq_disabled) {
		enable_irq(ts->client->irq);
		ts->irq_disabled = false;
	}
	spin_unlock_irqrestore(&ts->irq_lock, flags);
}

static void fts_reset_proc(struct fts_fih_data *ts, unsigned int delay_ms)
{
	if (!ts->reset_gpio)
		return;

	gpiod_set_value_cansleep(ts->reset_gpio, 1);
	msleep(FTS_RESET_HOLD_MS);
	gpiod_set_value_cansleep(ts->reset_gpio, 0);
	if (delay_ms)
		msleep(delay_ms);
}

static int fts_wait_tp_to_valid(struct fts_fih_data *ts)
{
	unsigned int elapsed = 0;
	u8 chip_id = 0;
	int ret;

	while (elapsed < FTS_ID_POLL_TIMEOUT_MS) {
		ret = fts_i2c_read_reg(ts, FTS_REG_CHIP_ID, &chip_id);
		if (!ret && chip_id == FTS_CHIP_ID_FT8716) {
			ts->chip_id = chip_id;
			return 0;
		}
		msleep(FTS_ID_POLL_INTERVAL_MS);
		elapsed += FTS_ID_POLL_INTERVAL_MS;
	}

	return -ENODEV;
}

static void fts_release_all_fingers(struct fts_fih_data *ts)
{
	unsigned int i;

	for (i = 0; i < ts->max_touch_num; i++) {
		input_mt_slot(ts->input_dev, i);
		input_mt_report_slot_state(ts->input_dev, MT_TOOL_FINGER, false);
	}
	input_mt_sync_frame(ts->input_dev);
	input_sync(ts->input_dev);
}

static int fts_gesture_suspend(struct fts_fih_data *ts)
{
	u8 state = 0;
	int i;

	for (i = 0; i < 5; i++) {
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_1, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_2, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_3, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_4, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_5, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_MASK_6, 0xff);
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_EN, 0x01);
		msleep(1);
		if (!fts_i2c_read_reg(ts, FTS_REG_GESTURE_EN, &state) && state == 1) {
			ts->gesture_active = true;
			return 0;
		}
	}

	dev_err(&ts->client->dev, "failed to enter gesture suspend mode\n");
	return -EIO;
}

static int fts_gesture_resume(struct fts_fih_data *ts)
{
	u8 state = 1;
	int i;

	ts->gesture_active = false;
	for (i = 0; i < 5; i++) {
		fts_i2c_write_reg(ts, FTS_REG_GESTURE_EN, 0x00);
		msleep(1);
		if (!fts_i2c_read_reg(ts, FTS_REG_GESTURE_EN, &state) && state == 0)
			return 0;
	}

	dev_warn(&ts->client->dev, "failed to clear gesture mode on resume\n");
	return -EIO;
}

static void fts_gesture_readdata(struct fts_fih_data *ts)
{
	u8 reg = FTS_REG_GESTURE_OUTPUT;
	u8 hdr[FTS_GESTURE_HEADER_LEN] = { 0 };
	int ret;

	ret = fts_i2c_read(ts, &reg, 1, hdr, sizeof(hdr));
	if (ret) {
		dev_err(&ts->client->dev, "failed to read gesture header: %d\n", ret);
		return;
	}

	if (hdr[0] == FTS_GESTURE_DOUBLECLICK) {
		char *envp[] = { "GESTURE=DOUBLE_CLICK", NULL };

		dev_dbg(&ts->client->dev, "double-tap gesture detected\n");
		pm_wakeup_event(&ts->client->dev, 200);
		input_report_key(ts->input_dev, KEY_WAKEUP, 1);
		input_sync(ts->input_dev);
		input_report_key(ts->input_dev, KEY_WAKEUP, 0);
		input_sync(ts->input_dev);
		kobject_uevent_env(&ts->client->dev.kobj, KOBJ_CHANGE, envp);
	}
}

static irqreturn_t fts_irq_handler(int irq, void *dev_id)
{
	struct fts_fih_data *ts = dev_id;
	u8 *buf = ts->point_buf;
	u8 reg = FTS_REG_WORKMODE;
	u8 point_num;
	unsigned int i;
	int ret;

	if (ts->reset_gpio && gpiod_get_value_cansleep(ts->reset_gpio))
		return IRQ_HANDLED;

	atomic_inc(&ts->irq_active);

	if (ts->suspended) {
		if (ts->gesture_active) {
			u8 state = 0;

			if (!fts_i2c_read_reg(ts, FTS_REG_GESTURE_EN, &state) &&
			    state == 1)
				fts_gesture_readdata(ts);
		}
		goto out;
	}

	ret = fts_i2c_read(ts, &reg, 1, buf, ts->point_buf_size);
	if (ret) {
		dev_err_ratelimited(&ts->client->dev,
				    "failed to read touch data: %d\n", ret);
		goto out;
	}

	point_num = buf[FTS_TOUCH_POINT_NUM] & 0x0F;
	if (point_num > ts->max_touch_num)
		goto out;

	for (i = 0; i < ts->max_touch_num; i++) {
		unsigned int off = FTS_ONE_TCH_LEN * i;
		u8 id = buf[FTS_TOUCH_ID_POS + off] >> 4;
		u8 event = buf[FTS_TOUCH_EVENT_POS + off] >> 6;
		u16 x, y;
		u8 area, pressure;
		bool down;

		if (id >= FTS_MAX_ID)
			break;
		if (id >= ts->max_touch_num)
			continue;

		x = ((buf[FTS_TOUCH_X_H_POS + off] & 0x0F) << 8) |
		    buf[FTS_TOUCH_X_L_POS + off];
		y = ((buf[FTS_TOUCH_Y_H_POS + off] & 0x0F) << 8) |
		    buf[FTS_TOUCH_Y_L_POS + off];

		if (x == 0 && y == 0)
			continue;

		down = (event == FTS_TOUCH_DOWN || event == FTS_TOUCH_CONTACT);
		if (down && point_num == 0)
			break;

		input_mt_slot(ts->input_dev, id);
		input_mt_report_slot_state(ts->input_dev, MT_TOOL_FINGER, down);
		if (down) {
			area = buf[FTS_TOUCH_AREA_POS + off] >> 4;
			pressure = buf[FTS_TOUCH_PRE_POS + off];
			if (!area)
				area = 0x09;
			if (!pressure)
				pressure = 0x3f;

			touchscreen_report_pos(ts->input_dev, &ts->prop, x, y, true);
			input_report_abs(ts->input_dev, ABS_MT_TOUCH_MAJOR, area);
			input_report_abs(ts->input_dev, ABS_MT_PRESSURE, pressure);
		}
	}

	input_mt_sync_frame(ts->input_dev);
	input_sync(ts->input_dev);

out:
	atomic_dec(&ts->irq_active);
	return IRQ_HANDLED;
}

static void fts_esd_work_fn(struct work_struct *work)
{
	struct fts_fih_data *ts = container_of(work, struct fts_fih_data,
					       esd_work.work);
	bool need_reset = false;
	u8 val = 0;
	int i, ret;

	if (!mutex_trylock(&ts->pm_lock)) {
		schedule_delayed_work(&ts->esd_work,
				      msecs_to_jiffies(FTS_ESD_POLL_MS));
		return;
	}

	if (ts->suspended) {
		mutex_unlock(&ts->pm_lock);
		return;
	}

	if (atomic_read(&ts->irq_active))
		goto reschedule;

	ret = fts_i2c_read_reg(ts, FTS_REG_WORKMODE, &val);
	if (!ret && (val & 0x70) == FTS_REG_WORKMODE_FACTORY)
		goto reschedule;

	for (i = 0; i < 3; i++) {
		ret = fts_i2c_read_reg(ts, FTS_REG_CHIP_ID, &val);
		if (!ret && val == FTS_CHIP_ID_FT8716)
			break;
		msleep(10);
	}
	if (i >= 3) {
		need_reset = true;
	} else {
		ret = fts_i2c_read_reg(ts, FTS_REG_ESD_SATURATE, &val);
		if (!ret && val == FTS_ESD_SATURATE_VAL) {
			need_reset = true;
		} else {
			ret = fts_i2c_read_reg(ts, FTS_REG_FLOW_WORK_CNT, &val);
			if (!ret) {
				if (val == ts->flow_work_cnt_last) {
					if (++ts->flow_work_hold_cnt >= FTS_ESD_HOLD_MAX)
						need_reset = true;
				} else {
					ts->flow_work_hold_cnt = 0;
					ts->flow_work_cnt_last = val;
				}
			}
		}
	}

	if (need_reset) {
		dev_warn(&ts->client->dev, "ESD lockup detected, resetting TP\n");
		ts->flow_work_hold_cnt = 0;
		fts_irq_disable(ts);
		fts_reset_proc(ts, FTS_RESET_READY_MS);
		fts_wait_tp_to_valid(ts);
		fts_release_all_fingers(ts);
		fts_irq_enable(ts);
	}

reschedule:
	if (!ts->suspended)
		schedule_delayed_work(&ts->esd_work,
				      msecs_to_jiffies(FTS_ESD_POLL_MS));
	mutex_unlock(&ts->pm_lock);
}

static int fts_ts_suspend(struct fts_fih_data *ts)
{
	int ret;

	cancel_delayed_work_sync(&ts->esd_work);

	mutex_lock(&ts->pm_lock);
	if (ts->suspended) {
		mutex_unlock(&ts->pm_lock);
		return 0;
	}

	fts_release_all_fingers(ts);

	if (gdouble_tap_enable) {
		ret = fts_gesture_suspend(ts);
		if (!ret) {
			ret = enable_irq_wake(ts->client->irq);
			if (ret)
				dev_warn(&ts->client->dev,
					 "enable_irq_wake failed: %d\n", ret);
			ts->suspended = true;
			mutex_unlock(&ts->pm_lock);
			return 0;
		}
	}

	fts_irq_disable(ts);
	ret = fts_i2c_write_reg(ts, FTS_REG_POWER_MODE, FTS_REG_POWER_MODE_SLEEP);
	if (ret)
		dev_warn(&ts->client->dev, "failed to enter sleep mode: %d\n", ret);

	ts->suspended = true;
	mutex_unlock(&ts->pm_lock);
	return 0;
}

static int fts_ts_resume(struct fts_fih_data *ts)
{
	u8 chip_id = 0;

	mutex_lock(&ts->pm_lock);
	if (!ts->suspended) {
		mutex_unlock(&ts->pm_lock);
		return 0;
	}

	/*
	 * On incell FT8716 panels, mdss_dsi_panel_power_on() already pulses
	 * reset and completes panel-on init before FB_EVENT_BLANK fires.
	 * Avoid a redundant 220ms reset stall if the IC is already responsive.
	 */
	if (fts_i2c_read_reg(ts, FTS_REG_CHIP_ID, &chip_id) ||
	    chip_id != FTS_CHIP_ID_FT8716) {
		fts_reset_proc(ts, 50);
		fts_wait_tp_to_valid(ts);
	}
	fts_release_all_fingers(ts);

	if (ts->gesture_active) {
		fts_gesture_resume(ts);
		disable_irq_wake(ts->client->irq);
	} else {
		fts_irq_enable(ts);
	}

	ts->flow_work_hold_cnt = 0;
	ts->suspended = false;
	mutex_unlock(&ts->pm_lock);
	schedule_delayed_work(&ts->esd_work, msecs_to_jiffies(FTS_ESD_POLL_MS));
	return 0;
}

/* Called by mdss_dsi before panel power-off on incell FT8716 panels */
void fts_tp_lcm_suspend(void)
{
	if (g_fts_data)
		fts_ts_suspend(g_fts_data);
}
EXPORT_SYMBOL(fts_tp_lcm_suspend);

static int fts_fb_notifier_cb(struct notifier_block *nb,
			      unsigned long event, void *data)
{
	struct fts_fih_data *ts = container_of(nb, struct fts_fih_data, fb_notif);
	struct fb_event *evdata = data;
	int blank;

	if (event != FB_EVENT_BLANK || !evdata || !evdata->data)
		return NOTIFY_DONE;

	blank = *(int *)evdata->data;
	if (blank == FB_BLANK_UNBLANK || blank == FB_BLANK_NORMAL)
		fts_ts_resume(ts);

	return NOTIFY_DONE;
}

/* FIH /proc/AllHWList callbacks */
#if IS_ENABLED(CONFIG_FIH_TOUCH)
static void fts_fih_tpfwver_read(char *buf)
{
	u8 fwver = 0;

	if (!g_fts_data) {
		scnprintf(buf, 30, "unknown\n");
		return;
	}

	if (fts_i2c_read_reg(g_fts_data, FTS_REG_FW_VER, &fwver) < 0)
		fwver = g_fts_data->fw_ver;

	scnprintf(buf, 30, "0x%02x\n", fwver);
}

static void fts_fih_vendor_read(char *buf)
{
	scnprintf(buf, 30, "FocalTech\n");
}

static int fts_fih_double_tap_read(void)
{
	return gdouble_tap_enable;
}

static int fts_fih_double_tap_write(int enable)
{
	gdouble_tap_enable = enable ? 1 : 0;
	return 0;
}
#endif

static ssize_t fts_gesture_mode_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct fts_fih_data *ts = dev_get_drvdata(dev);
	u8 val = 0;

	fts_i2c_read_reg(ts, FTS_REG_GESTURE_EN, &val);
	return sysfs_emit(buf, "Gesture Mode: %s\nReg(0xD0) = %u\n",
			  gdouble_tap_enable ? "On" : "Off", val);
}

static ssize_t fts_gesture_mode_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	bool enable;
	int ret;

	ret = kstrtobool(buf, &enable);
	if (ret)
		return ret;

	gdouble_tap_enable = enable ? 1 : 0;
	return count;
}
static DEVICE_ATTR_RW(fts_gesture_mode);

static struct attribute *fts_fih_attrs[] = {
	&dev_attr_fts_gesture_mode.attr,
	NULL
};
ATTRIBUTE_GROUPS(fts_fih);

static void fts_power_disable(void *data)
{
	struct fts_fih_data *ts = data;

	if (ts->vcc_i2c)
		regulator_disable(ts->vcc_i2c);
	if (ts->vdd)
		regulator_disable(ts->vdd);
}

static int fts_power_init(struct fts_fih_data *ts)
{
	struct device *dev = &ts->client->dev;
	int ret;

	ts->vdd = devm_regulator_get_optional(dev, "vdd");
	if (IS_ERR(ts->vdd)) {
		if (PTR_ERR(ts->vdd) == -ENODEV)
			ts->vdd = NULL;
		else
			return dev_err_probe(dev, PTR_ERR(ts->vdd),
					     "failed to get vdd regulator\n");
	}

	ts->vcc_i2c = devm_regulator_get_optional(dev, "vcc_i2c");
	if (IS_ERR(ts->vcc_i2c)) {
		if (PTR_ERR(ts->vcc_i2c) == -ENODEV)
			ts->vcc_i2c = NULL;
		else
			return dev_err_probe(dev, PTR_ERR(ts->vcc_i2c),
					     "failed to get vcc_i2c regulator\n");
	}

	if (ts->vdd) {
		ret = regulator_enable(ts->vdd);
		if (ret)
			return ret;
	}

	if (ts->vcc_i2c) {
		ret = regulator_enable(ts->vcc_i2c);
		if (ret) {
			if (ts->vdd)
				regulator_disable(ts->vdd);
			return ret;
		}
	}

	return devm_add_action_or_reset(dev, fts_power_disable, ts);
}

static int fts_fih_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct fts_fih_data *ts;
	struct input_dev *input_dev;
	u32 coords[4];
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EOPNOTSUPP;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;

	ts->client = client;
	mutex_init(&ts->i2c_lock);
	mutex_init(&ts->pm_lock);
	spin_lock_init(&ts->irq_lock);
	atomic_set(&ts->irq_active, 0);
	INIT_DELAYED_WORK(&ts->esd_work, fts_esd_work_fn);
	i2c_set_clientdata(client, ts);

	if (of_property_read_u32(dev->of_node, "focaltech,max-touch-number",
				 &ts->max_touch_num) ||
	    ts->max_touch_num == 0 || ts->max_touch_num > FTS_MAX_POINTS)
		ts->max_touch_num = FTS_MAX_POINTS;

	ts->point_buf_size = FTS_TCH_HDR_LEN + ts->max_touch_num * FTS_ONE_TCH_LEN;
	ts->point_buf = devm_kzalloc(dev, ts->point_buf_size, GFP_KERNEL);
	if (!ts->point_buf)
		return -ENOMEM;

	ts->reset_gpio = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ts->reset_gpio)) {
		ret = PTR_ERR(ts->reset_gpio);
		if (ret == -EBUSY)
			return -EPROBE_DEFER;
		return dev_err_probe(dev, ret, "failed to get reset gpio\n");
	}

	ret = fts_power_init(ts);
	if (ret)
		return ret;

	fts_reset_proc(ts, FTS_RESET_READY_MS);

	ret = fts_wait_tp_to_valid(ts);
	if (ret) {
		dev_info(dev, "FT8716 not detected on I2C bus\n");
		return ret;
	}

	fts_i2c_read_reg(ts, FTS_REG_FW_VER, &ts->fw_ver);

	input_dev = devm_input_allocate_device(dev);
	if (!input_dev)
		return -ENOMEM;

	ts->input_dev = input_dev;
	input_dev->name = FTS_DRIVER_NAME;
	input_dev->id.bustype = BUS_I2C;
	input_set_drvdata(input_dev, ts);

	input_set_capability(input_dev, EV_KEY, KEY_WAKEUP);
	input_set_abs_params(input_dev, ABS_MT_POSITION_X, 0, 1079, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_POSITION_Y, 0, 1919, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_TOUCH_MAJOR, 0, 0xff, 0, 0);
	input_set_abs_params(input_dev, ABS_MT_PRESSURE, 0, 0xff, 0, 0);

	if (!of_property_read_u32_array(dev->of_node, "focaltech,display-coords",
					coords, ARRAY_SIZE(coords))) {
		input_set_abs_params(input_dev, ABS_MT_POSITION_X,
				     coords[0], coords[2] - 1, 0, 0);
		input_set_abs_params(input_dev, ABS_MT_POSITION_Y,
				     coords[1], coords[3] - 1, 0, 0);
	}
	touchscreen_parse_properties(input_dev, true, &ts->prop);

	ret = input_mt_init_slots(input_dev, ts->max_touch_num,
				  INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;

	ret = input_register_device(input_dev);
	if (ret)
		return ret;

	ret = devm_request_threaded_irq(dev, client->irq, NULL, fts_irq_handler,
					IRQF_ONESHOT, dev_name(dev), ts);
	if (ret)
		return dev_err_probe(dev, ret, "failed to request IRQ %d\n",
				     client->irq);

	device_init_wakeup(dev, true);

	ts->fb_notif.notifier_call = fts_fb_notifier_cb;
	ret = fb_register_client(&ts->fb_notif);
	if (ret)
		dev_warn(dev, "failed to register fb notifier: %d\n", ret);

	g_fts_data = ts;
	schedule_delayed_work(&ts->esd_work, msecs_to_jiffies(FTS_ESD_POLL_MS));

#if IS_ENABLED(CONFIG_FIH_TOUCH)
	{
		char touch_info[32];

		touch_cb.touch_tpfwver_read = fts_fih_tpfwver_read;
		touch_cb.touch_vendor_read = fts_fih_vendor_read;
		touch_cb.touch_double_tap_read = fts_fih_double_tap_read;
		touch_cb.touch_double_tap_write = fts_fih_double_tap_write;
		scnprintf(touch_info, sizeof(touch_info), "FocalTech-FT8716-0x%02x",
			  ts->fw_ver);
		fih_info_set_touch(touch_info);
		fih_touch_register();
	}
#endif

	dev_info(dev, "FocalTech FT8716 (chip 0x%02x, fw 0x%02x) ready\n",
		 ts->chip_id, ts->fw_ver);
	return 0;
}

static void fts_fih_remove(struct i2c_client *client)
{
	struct fts_fih_data *ts = i2c_get_clientdata(client);

	fb_unregister_client(&ts->fb_notif);
	cancel_delayed_work_sync(&ts->esd_work);
	if (g_fts_data == ts)
		g_fts_data = NULL;
}

static const struct i2c_device_id fts_fih_id[] = {
	{ FTS_DRIVER_NAME },
	{ "ft8716" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, fts_fih_id);

static const struct of_device_id fts_fih_of_match[] = {
	{ .compatible = "focaltech,ft8716-pl2" },
	{ }
};
MODULE_DEVICE_TABLE(of, fts_fih_of_match);

static struct i2c_driver fts_fih_driver = {
	.probe = fts_fih_probe,
	.remove = fts_fih_remove,
	.id_table = fts_fih_id,
	.driver = {
		.name = FTS_DRIVER_NAME,
		.of_match_table = fts_fih_of_match,
		.dev_groups = fts_fih_groups,
	},
};
module_i2c_driver(fts_fih_driver);

MODULE_DESCRIPTION("FocalTech FT8716 touchscreen driver with FIH DT2W support");
MODULE_LICENSE("GPL");
