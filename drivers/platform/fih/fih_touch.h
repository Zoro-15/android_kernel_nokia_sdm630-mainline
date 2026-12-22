/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2026 duckyduckg <duckyduckg65@gmail.com>
 */
#ifndef __FIH_TOUCH_H
#define __FIH_TOUCH_H

void fih_info_set_touch(char *info);
void fih_touch_register(void);

struct fih_touch_cb {
	void (*touch_selftest)(void);
	int (*touch_selftest_result)(void);
	void (*touch_tpfwver_read)(char *buf);
	void (*touch_tpfwimver_read)(char *buf);
	void (*touch_fwupgrade)(int arg);
	void (*touch_fwupgrade_read)(char *buf);
	void (*touch_vendor_read)(char *buf);
	int (*touch_double_tap_read)(void);
	int (*touch_double_tap_write)(int enable);
	void (*touch_alt_rst)(int arg);
	int (*touch_alt_st_count)(int arg);
	void (*touch_alt_st_enable)(int enable);
};

extern struct fih_touch_cb touch_cb;
extern int tp_probe_success;

#endif /* __FIH_TOUCH_H */
