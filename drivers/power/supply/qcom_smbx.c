// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2016-2019 The Linux Foundation. All rights reserved.
 * Copyright (c) 2023, Linaro Ltd.
 * Author: Casey Connolly <casey.connolly@linaro.org>
 *
 * This driver is for the switch-mode battery charger and boost
 * hardware found in pmi8998 and related PMICs.
 */

#include <linux/bits.h>
#include <linux/devm-helpers.h>
#include <linux/extcon-provider.h>
#include <linux/iio/consumer.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeirq.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/types.h>
#include <linux/workqueue.h>

/* clang-format off */
#define BATTERY_CHARGER_STATUS_1			0x06
#define BVR_INITIAL_RAMP_BIT				BIT(7)
#define CC_SOFT_TERMINATE_BIT				BIT(6)
#define STEP_CHARGING_STATUS_SHIFT			3
#define STEP_CHARGING_STATUS_MASK			GENMASK(5, 3)
#define BATTERY_CHARGER_STATUS_MASK			GENMASK(2, 0)

#define BATTERY_CHARGER_STATUS_2			0x07
#define INPUT_CURRENT_LIMITED_BIT			BIT(7)
#define CHARGER_ERROR_STATUS_SFT_EXPIRE_BIT		BIT(6)
#define CHARGER_ERROR_STATUS_BAT_OV_BIT			BIT(5)
#define CHARGER_ERROR_STATUS_BAT_TERM_MISSING_BIT	BIT(4)
#define BAT_TEMP_STATUS_MASK				GENMASK(3, 0)
#define BAT_TEMP_STATUS_SOFT_LIMIT_MASK			GENMASK(3, 2)
#define BAT_TEMP_STATUS_HOT_SOFT_LIMIT_BIT		BIT(3)
#define BAT_TEMP_STATUS_COLD_SOFT_LIMIT_BIT		BIT(2)
#define BAT_TEMP_STATUS_TOO_HOT_BIT			BIT(1)
#define BAT_TEMP_STATUS_TOO_COLD_BIT			BIT(0)

#define BATTERY_CHARGER_STATUS_4			0x0A
#define CHARGE_CURRENT_POST_JEITA_MASK			GENMASK(7, 0)

#define BATTERY_CHARGER_STATUS_7			0x0D
#define ENABLE_TRICKLE_BIT				BIT(7)
#define ENABLE_PRE_CHARGING_BIT				BIT(6)
#define ENABLE_FAST_CHARGING_BIT			BIT(5)
#define ENABLE_FULLON_MODE_BIT				BIT(4)
#define TOO_COLD_ADC_BIT				BIT(3)
#define TOO_HOT_ADC_BIT					BIT(2)
#define HOT_SL_ADC_BIT					BIT(1)
#define COLD_SL_ADC_BIT					BIT(0)

#define CHARGING_ENABLE_CMD				0x42
#define CHARGING_ENABLE_CMD_BIT				BIT(0)

#define CHGR_CFG2					0x51
#define CHG_EN_SRC_BIT					BIT(7)
#define CHG_EN_POLARITY_BIT				BIT(6)
#define PRETOFAST_TRANSITION_CFG_BIT			BIT(5)
#define BAT_OV_ECC_BIT					BIT(4)
#define I_TERM_BIT					BIT(3)
#define AUTO_RECHG_BIT					BIT(2)
#define EN_ANALOG_DROP_IN_VBATT_BIT			BIT(1)
#define CHARGER_INHIBIT_BIT				BIT(0)

#define PRE_CHARGE_CURRENT_CFG				0x60
#define PRE_CHARGE_CURRENT_SETTING_MASK			GENMASK(5, 0)

#define FAST_CHARGE_CURRENT_CFG				0x61
#define FAST_CHARGE_CURRENT_SETTING_MASK		GENMASK(7, 0)

#define FLOAT_VOLTAGE_CFG				0x70
#define FLOAT_VOLTAGE_SETTING_MASK			GENMASK(7, 0)

#define FG_UPDATE_CFG_2_SEL				0x7D
#define SOC_LT_OTG_THRESH_SEL_BIT			BIT(3)
#define SOC_LT_CHG_RECHARGE_THRESH_SEL_BIT		BIT(2)
#define VBT_LT_CHG_RECHARGE_THRESH_SEL_BIT		BIT(1)
#define IBT_LT_CHG_TERM_THRESH_SEL_BIT			BIT(0)

#define JEITA_EN_CFG					0x90
#define JEITA_EN_HARDLIMIT_BIT				BIT(4)
#define JEITA_EN_HOT_SL_FCV_BIT				BIT(3)
#define JEITA_EN_COLD_SL_FCV_BIT			BIT(2)
#define JEITA_EN_HOT_SL_CCC_BIT				BIT(1)
#define JEITA_EN_COLD_SL_CCC_BIT			BIT(0)
#define JEITA_EN_ALL_MASK				GENMASK(4, 0)

#define JEITA_FVCOMP_CFG				0x91
#define JEITA_FVCOMP_MASK				GENMASK(7, 0)

#define JEITA_CCCOMP_CFG				0x92
#define JEITA_CCCOMP_MASK				GENMASK(7, 0)

#define INT_RT_STS					0x310
#define TYPE_C_CHANGE_RT_STS_BIT			BIT(7)
#define USBIN_ICL_CHANGE_RT_STS_BIT			BIT(6)
#define USBIN_SOURCE_CHANGE_RT_STS_BIT			BIT(5)
#define USBIN_PLUGIN_RT_STS_BIT				BIT(4)
#define USBIN_OV_RT_STS_BIT				BIT(3)
#define USBIN_UV_RT_STS_BIT				BIT(2)
#define USBIN_LT_3P6V_RT_STS_BIT			BIT(1)
#define USBIN_COLLAPSE_RT_STS_BIT			BIT(0)

#define OTG_CFG						0x153
#define OTG_RESERVED_MASK				GENMASK(7, 6)
#define DIS_OTG_ON_TLIM_BIT				BIT(5)
#define QUICKSTART_OTG_FASTROLESWAP_BIT			BIT(4)
#define INCREASE_DFP_TIME_BIT				BIT(3)
#define ENABLE_OTG_IN_DEBUG_MODE_BIT			BIT(2)
#define OTG_EN_SRC_CFG_BIT				BIT(1)
#define CONCURRENT_MODE_CFG_BIT				BIT(0)

#define OTG_ENG_OTG_CFG					0x1C0
#define ENG_BUCKBOOST_HALT1_8_MODE_BIT			BIT(0)

#define APSD_STATUS					0x307
#define APSD_STATUS_7_BIT				BIT(7)
#define HVDCP_CHECK_TIMEOUT_BIT				BIT(6)
#define SLOW_PLUGIN_TIMEOUT_BIT				BIT(5)
#define ENUMERATION_DONE_BIT				BIT(4)
#define VADP_CHANGE_DONE_AFTER_AUTH_BIT			BIT(3)
#define QC_AUTH_DONE_STATUS_BIT				BIT(2)
#define QC_CHARGER_BIT					BIT(1)
#define APSD_DTC_STATUS_DONE_BIT			BIT(0)

#define APSD_RESULT_STATUS				0x308
#define ICL_OVERRIDE_LATCH_BIT				BIT(7)
#define APSD_RESULT_STATUS_MASK				GENMASK(6, 0)
#define QC_3P0_BIT					BIT(6)
#define QC_2P0_BIT					BIT(5)
#define FLOAT_CHARGER_BIT				BIT(4)
#define DCP_CHARGER_BIT					BIT(3)
#define CDP_CHARGER_BIT					BIT(2)
#define OCP_CHARGER_BIT					BIT(1)
#define SDP_CHARGER_BIT					BIT(0)

#define USBIN_CMD_IL					0x340
#define USBIN_SUSPEND_BIT				BIT(0)

#define TYPE_C_STATUS_1					0x30B
#define UFP_TYPEC_MASK					GENMASK(7, 5)
#define UFP_TYPEC_RDSTD_BIT				BIT(7)
#define UFP_TYPEC_RD1P5_BIT				BIT(6)
#define UFP_TYPEC_RD3P0_BIT				BIT(5)
#define UFP_TYPEC_FMB_255K_BIT				BIT(4)
#define UFP_TYPEC_FMB_301K_BIT				BIT(3)
#define UFP_TYPEC_FMB_523K_BIT				BIT(2)
#define UFP_TYPEC_FMB_619K_BIT				BIT(1)
#define UFP_TYPEC_OPEN_OPEN_BIT				BIT(0)

#define TYPE_C_STATUS_2					0x30C
#define DFP_RA_OPEN_BIT					BIT(7)
#define TIMER_STAGE_BIT					BIT(6)
#define EXIT_UFP_MODE_BIT				BIT(5)
#define EXIT_DFP_MODE_BIT				BIT(4)
#define DFP_TYPEC_MASK					GENMASK(3, 0)
#define DFP_RD_OPEN_BIT					BIT(3)
#define DFP_RD_RA_VCONN_BIT				BIT(2)
#define DFP_RD_RD_BIT					BIT(1)
#define DFP_RA_RA_BIT					BIT(0)

#define TYPE_C_STATUS_3					0x30D
#define ENABLE_BANDGAP_BIT				BIT(7)
#define U_USB_GND_NOVBUS_BIT				BIT(6)
#define U_USB_FLOAT_NOVBUS_BIT				BIT(5)
#define U_USB_GND_BIT					BIT(4)
#define U_USB_FMB1_BIT					BIT(3)
#define U_USB_FLOAT1_BIT				BIT(2)
#define U_USB_FMB2_BIT					BIT(1)
#define U_USB_FLOAT2_BIT				BIT(0)

#define TYPE_C_STATUS_4					0x30E
#define UFP_DFP_MODE_STATUS_BIT				BIT(7)
#define TYPEC_VBUS_STATUS_BIT				BIT(6)
#define TYPEC_VBUS_ERROR_STATUS_BIT			BIT(5)
#define TYPEC_DEBOUNCE_DONE_STATUS_BIT			BIT(4)
#define TYPEC_UFP_AUDIO_ADAPT_STATUS_BIT		BIT(3)
#define TYPEC_VCONN_OVERCURR_STATUS_BIT			BIT(2)
#define CC_ORIENTATION_BIT				BIT(1)
#define CC_ATTACHED_BIT					BIT(0)

#define TYPE_C_STATUS_5					0x30F
#define TRY_SOURCE_FAILED_BIT				BIT(6)
#define TRY_SINK_FAILED_BIT				BIT(5)
#define TIMER_STAGE_2_BIT				BIT(4)
#define TYPEC_LEGACY_CABLE_STATUS_BIT			BIT(3)
#define TYPEC_NONCOMP_LEGACY_CABLE_STATUS_BIT		BIT(2)
#define TYPEC_TRYSOURCE_DETECT_STATUS_BIT		BIT(1)
#define TYPEC_TRYSINK_DETECT_STATUS_BIT			BIT(0)

#define CMD_APSD					0x341
#define ICL_OVERRIDE_BIT				BIT(1)
#define APSD_RERUN_BIT					BIT(0)

#define CMD_HVDCP_2					0x343
#define RESTART_AICL_BIT				BIT(7)
#define TRIGGER_AICL_BIT				BIT(6)
#define FORCE_12V_BIT					BIT(5)
#define FORCE_9V_BIT					BIT(4)
#define FORCE_5V_BIT					BIT(3)
#define IDLE_BIT					BIT(2)
#define SINGLE_DECREMENT_BIT				BIT(1)
#define SINGLE_INCREMENT_BIT				BIT(0)

#define HVDCP_PULSE_COUNT_MAX				0x35B
#define HVDCP_PULSE_COUNT_MAX_QC2_MASK			GENMASK(7, 6)
#define HVDCP_PULSE_COUNT_MAX_QC2_5V			0
#define HVDCP_PULSE_COUNT_MAX_QC2_9V			1
#define HVDCP_PULSE_COUNT_MAX_QC3_MASK			GENMASK(5, 0)

#define USBIN_ADAPTER_ALLOW_CFG				0x360
#define USBIN_ADAPTER_ALLOW_MASK			GENMASK(3, 0)
#define USBIN_ADAPTER_ALLOW_5V				0
#define USBIN_ADAPTER_ALLOW_5V_OR_9V			3
#define USBIN_ADAPTER_ALLOW_5V_TO_9V			8

#define TYPE_C_CFG					0x358
#define APSD_START_ON_CC_BIT				BIT(7)
#define WAIT_FOR_APSD_BIT				BIT(6)
#define FACTORY_MODE_DETECTION_EN_BIT			BIT(5)
#define FACTORY_MODE_ICL_3A_4A_BIT			BIT(4)
#define FACTORY_MODE_DIS_CHGING_CFG_BIT			BIT(3)
#define SUSPEND_NON_COMPLIANT_CFG_BIT			BIT(2)
#define VCONN_OC_CFG_BIT				BIT(1)
#define TYPE_C_OR_U_USB_BIT				BIT(0)

#define TYPE_C_CFG_2					0x359
#define TYPE_C_DFP_CURRSRC_MODE_BIT			BIT(7)
#define DFP_CC_1P4V_OR_1P6V_BIT				BIT(6)
#define VCONN_SOFTSTART_CFG_MASK			GENMASK(5, 4)
#define EN_TRY_SOURCE_MODE_BIT				BIT(3)
#define USB_FACTORY_MODE_ENABLE_BIT			BIT(2)
#define TYPE_C_UFP_MODE_BIT				BIT(1)
#define EN_80UA_180UA_CUR_SOURCE_BIT			BIT(0)

#define TYPE_C_CFG_3					0x35A
#define TVBUS_DEBOUNCE_BIT				BIT(7)
#define TYPEC_LEGACY_CABLE_INT_EN_BIT			BIT(6)
#define TYPEC_NONCOMPLIANT_LEGACY_CABLE_INT_EN_B	BIT(5)
#define TYPEC_TRYSOURCE_DETECT_INT_EN_BIT		BIT(4)
#define TYPEC_TRYSINK_DETECT_INT_EN_BIT			BIT(3)
#define EN_TRYSINK_MODE_BIT				BIT(2)
#define EN_LEGACY_CABLE_DETECTION_BIT			BIT(1)
#define ALLOW_PD_DRING_UFP_TCCDB_BIT			BIT(0)

#define USBIN_OPTIONS_1_CFG				0x362
#define CABLE_R_SEL_BIT					BIT(7)
#define HVDCP_AUTH_ALG_EN_CFG_BIT			BIT(6)
#define HVDCP_AUTONOMOUS_MODE_EN_CFG_BIT		BIT(5)
#define INPUT_PRIORITY_BIT				BIT(4)
#define AUTO_SRC_DETECT_BIT				BIT(3)
#define HVDCP_EN_BIT					BIT(2)
#define VADP_INCREMENT_VOLTAGE_LIMIT_BIT		BIT(1)
#define VADP_TAPER_TIMER_EN_BIT				BIT(0)

#define USBIN_OPTIONS_2_CFG				0x363
#define WIPWR_RST_EUD_CFG_BIT				BIT(7)
#define SWITCHER_START_CFG_BIT				BIT(6)
#define DCD_TIMEOUT_SEL_BIT				BIT(5)
#define OCD_CURRENT_SEL_BIT				BIT(4)
#define SLOW_PLUGIN_TIMER_EN_CFG_BIT			BIT(3)
#define FLOAT_OPTIONS_MASK				GENMASK(2, 0)
#define FLOAT_DIS_CHGING_CFG_BIT			BIT(2)
#define SUSPEND_FLOAT_CFG_BIT				BIT(1)
#define FORCE_FLOAT_SDP_CFG_BIT				BIT(0)

#define TAPER_TIMER_SEL_CFG				0x364
#define TYPEC_SPARE_CFG_BIT				BIT(7)
#define TYPEC_DRP_DFP_TIME_CFG_BIT			BIT(5)
#define TAPER_TIMER_SEL_MASK				GENMASK(1, 0)

#define USBIN_LOAD_CFG					0x365
#define USBIN_OV_CH_LOAD_OPTION_BIT			BIT(7)
#define ICL_OVERRIDE_AFTER_APSD_BIT			BIT(4)

#define USBIN_ICL_OPTIONS				0x366
#define CFG_USB3P0_SEL_BIT				BIT(2)
#define USB51_MODE_BIT					BIT(1)
#define USBIN_MODE_CHG_BIT				BIT(0)

#define TYPE_C_INTRPT_ENB_SOFTWARE_CTRL			0x368
#define EXIT_SNK_BASED_ON_CC_BIT			BIT(7)
#define VCONN_EN_ORIENTATION_BIT			BIT(6)
#define TYPEC_VCONN_OVERCURR_INT_EN_BIT			BIT(5)
#define VCONN_EN_SRC_BIT				BIT(4)
#define VCONN_EN_VALUE_BIT				BIT(3)
#define TYPEC_POWER_ROLE_CMD_MASK			GENMASK(2, 0)
#define UFP_EN_CMD_BIT					BIT(2)
#define DFP_EN_CMD_BIT					BIT(1)
#define TYPEC_DISABLE_CMD_BIT				BIT(0)

#define USBIN_CURRENT_LIMIT_CFG				0x370
#define USBIN_CURRENT_LIMIT_MASK			GENMASK(7, 0)

#define USBIN_AICL_OPTIONS_CFG				0x380
#define SUSPEND_ON_COLLAPSE_USBIN_BIT			BIT(7)
#define USBIN_AICL_HDC_EN_BIT				BIT(6)
#define USBIN_AICL_START_AT_MAX_BIT			BIT(5)
#define USBIN_AICL_RERUN_EN_BIT				BIT(4)
#define USBIN_AICL_ADC_EN_BIT				BIT(3)
#define USBIN_AICL_EN_BIT				BIT(2)
#define USBIN_HV_COLLAPSE_RESPONSE_BIT			BIT(1)
#define USBIN_LV_COLLAPSE_RESPONSE_BIT			BIT(0)

#define USBIN_5V_AICL_THRESHOLD_CFG			0x381
#define USBIN_5V_AICL_THRESHOLD_CFG_MASK		GENMASK(2, 0)

#define USBIN_CONT_AICL_THRESHOLD_CFG			0x384
#define USBIN_CONT_AICL_THRESHOLD_CFG_MASK		GENMASK(5, 0)

#define DC_ENG_SSUPPLY_CFG2				0x4C1
#define ENG_SSUPPLY_IVREF_OTG_SS_MASK			GENMASK(2, 0)
#define OTG_SS_SLOW					0x3

#define DCIN_AICL_REF_SEL_CFG				0x481
#define DCIN_CONT_AICL_THRESHOLD_CFG_MASK		GENMASK(5, 0)

#define WI_PWR_OPTIONS					0x495
#define CHG_OK_BIT					BIT(7)
#define WIPWR_UVLO_IRQ_OPT_BIT				BIT(6)
#define BUCK_HOLDOFF_ENABLE_BIT				BIT(5)
#define CHG_OK_HW_SW_SELECT_BIT				BIT(4)
#define WIPWR_RST_ENABLE_BIT				BIT(3)
#define DCIN_WIPWR_IRQ_SELECT_BIT			BIT(2)
#define AICL_SWITCH_ENABLE_BIT				BIT(1)
#define ZIN_ICL_ENABLE_BIT				BIT(0)

#define ICL_STATUS					0x607
#define INPUT_CURRENT_LIMIT_MASK			GENMASK(7, 0)

#define POWER_PATH_STATUS				0x60B
#define P_PATH_INPUT_SS_DONE_BIT			BIT(7)
#define P_PATH_USBIN_SUSPEND_STS_BIT			BIT(6)
#define P_PATH_DCIN_SUSPEND_STS_BIT			BIT(5)
#define P_PATH_USE_USBIN_BIT				BIT(4)
#define P_PATH_USE_DCIN_BIT				BIT(3)
#define P_PATH_POWER_PATH_MASK				GENMASK(2, 1)
#define P_PATH_VALID_INPUT_POWER_SOURCE_STS_BIT		BIT(0)

#define BARK_BITE_WDOG_PET				0x643
#define BARK_BITE_WDOG_PET_BIT				BIT(0)

#define WD_CFG						0x651
#define WATCHDOG_TRIGGER_AFP_EN_BIT			BIT(7)
#define BARK_WDOG_INT_EN_BIT				BIT(6)
#define BITE_WDOG_INT_EN_BIT				BIT(5)
#define SFT_AFTER_WDOG_IRQ_MASK				GENMASK(4, 3)
#define WDOG_IRQ_SFT_BIT				BIT(2)
#define WDOG_TIMER_EN_ON_PLUGIN_BIT			BIT(1)
#define WDOG_TIMER_EN_BIT				BIT(0)

#define SNARL_BARK_BITE_WD_CFG				0x653
#define BITE_WDOG_DISABLE_CHARGING_CFG_BIT		BIT(7)
#define SNARL_WDOG_TIMEOUT_MASK				GENMASK(6, 4)
#define BARK_WDOG_TIMEOUT_MASK				GENMASK(3, 2)
#define BITE_WDOG_TIMEOUT_MASK				GENMASK(1, 0)

#define AICL_RERUN_TIME_CFG				0x661
#define AICL_RERUN_TIME_MASK				GENMASK(1, 0)

#define STAT_CFG					0x690
#define STAT_SW_OVERRIDE_VALUE_BIT			BIT(7)
#define STAT_SW_OVERRIDE_CFG_BIT			BIT(6)
#define STAT_PARALLEL_OFF_DG_CFG_MASK			GENMASK(5, 4)
#define STAT_POLARITY_CFG_BIT				BIT(3)
#define STAT_PARALLEL_CFG_BIT				BIT(2)
#define STAT_FUNCTION_CFG_BIT				BIT(1)
#define STAT_IRQ_PULSING_EN_BIT				BIT(0)

#define SDP_CURRENT_UA					500000
#define CDP_CURRENT_UA					1500000
#define DCP_CURRENT_UA					1500000
#define HVDCP_CURRENT_UA				2000000
#define CURRENT_MAX_UA					DCP_CURRENT_UA
#define SMB2_ICL_MAX_UA					3000000
#define SMB2_FCC_MAX_UA					4500000

/* pmi8998 registers represent current in increments of 1/40th of an amp */
#define CURRENT_SCALE_FACTOR				25000
#define SMB2_FLOAT_VOLTAGE_MIN_UV			3487500
#define SMB2_FLOAT_VOLTAGE_MAX_UV			4920000
#define SMB2_FLOAT_VOLTAGE_STEP_UV			7500
#define SMB2_JEITA_FV_COMP_DEFAULT_UV			200000
#define SMB2_JEITA_FV_COMP_MAX_UV			472500
#define SMB2_JEITA_CC_COMP_DEFAULT_UA			1000000
#define SMB2_JEITA_CC_COMP_MAX_UA			1575000
#define SMB2_HVDCP3_MAX_PULSES				20 /* 5V + 20*0.2V = 9V */
/* clang-format on */

enum charger_status {
	TRICKLE_CHARGE = 0,
	PRE_CHARGE,
	FAST_CHARGE,
	FULLON_CHARGE,
	TAPER_CHARGE,
	TERMINATE_CHARGE,
	INHIBIT_CHARGE,
	DISABLE_CHARGE,
};

struct smb_init_register {
	u16 addr;
	u8 mask;
	u8 val;
};

/**
 * struct smb_chip - smb chip structure
 * @dev:		Device reference for power_supply
 * @name:		The platform device name
 * @base:		Base address for smb registers
 * @regmap:		Register map
 * @batt_info:		Battery data from DT
 * @initial_charge_enable: Charging enable state before hardware setup
 * @status_change_work: Worker to handle plug/unplug events
 * @cable_irq:		USB plugin IRQ
 * @wakeup_enabled:	If the cable IRQ will cause a wakeup
 * @usb_in_i_chan:	USB_IN current measurement channel
 * @usb_in_v_chan:	USB_IN voltage measurement channel
 * @chg_psy:		Charger power supply instance
 */
struct smb_chip {
	struct device *dev;
	const char *name;
	unsigned int base;
	struct regmap *regmap;
	struct power_supply_battery_info *batt_info;
	u8 initial_charge_enable;
	bool has_typec_driver;

	struct mutex lock;
	bool pd_active;
	int pd_usb_type;
	unsigned int pd_voltage_uv;
	unsigned int pd_current_ua;
	unsigned int typec_current_ua;
	unsigned int float_voltage_max_uv;
	int hvdcp_pulse_cnt;

	struct delayed_work status_change_work;
	struct work_struct tcpm_work;
	struct notifier_block tcpm_nb;
	char tcpm_psy_name[64];
	int cable_irq;
	int wdog_irq;
	bool wakeup_enabled;

	struct iio_channel *usb_in_i_chan;
	struct iio_channel *usb_in_v_chan;

	struct power_supply *chg_psy;
	struct extcon_dev *edev;
};

static const unsigned int smb_extcon_cable[] = {
	EXTCON_USB,
	EXTCON_NONE,
};

static enum power_supply_property smb_properties[] = {
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR,
};

static int smb_get_prop_usb_online(struct smb_chip *chip, int *val)
{
	unsigned int stat;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + POWER_PATH_STATUS, &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read power path status: %d\n", rc);
		return rc;
	}

	*val = (stat & P_PATH_USE_USBIN_BIT) &&
	       (stat & P_PATH_VALID_INPUT_POWER_SOURCE_STS_BIT);
	return 0;
}

static int smb_get_prop_charge_behaviour(struct smb_chip *chip, int *val)
{
	unsigned int chg_en, usb_susp;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + USBIN_CMD_IL, &usb_susp);
	if (rc < 0)
		return rc;

	if (usb_susp & USBIN_SUSPEND_BIT) {
		*val = POWER_SUPPLY_CHARGE_BEHAVIOUR_FORCE_DISCHARGE;
		return 0;
	}

	rc = regmap_read(chip->regmap, chip->base + CHARGING_ENABLE_CMD,
			 &chg_en);
	if (rc < 0)
		return rc;

	*val = (chg_en & CHARGING_ENABLE_CMD_BIT) ?
		POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO :
		POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE;

	return 0;
}

/*
 * Qualcomm "automatic power source detection" aka APSD
 * tells us what type of charger we're connected to.
 */
static int smb_get_fast_charge_current(struct smb_chip *chip, int *val)
{
	unsigned int raw;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + FAST_CHARGE_CURRENT_CFG,
			 &raw);
	if (rc < 0)
		return rc;

	*val = (raw & FAST_CHARGE_CURRENT_SETTING_MASK) * CURRENT_SCALE_FACTOR;
	return 0;
}

static int smb_set_fast_charge_current(struct smb_chip *chip, unsigned int val)
{
	unsigned int max_ua = chip->batt_info->constant_charge_current_max_ua;
	unsigned int raw;

	if (max_ua > SMB2_FCC_MAX_UA)
		max_ua = SMB2_FCC_MAX_UA;
	if (val > max_ua)
		val = max_ua;

	raw = val / CURRENT_SCALE_FACTOR;
	return regmap_write(chip->regmap, chip->base + FAST_CHARGE_CURRENT_CFG,
			    raw);
}

static int smb_get_float_voltage(struct smb_chip *chip, int *val)
{
	unsigned int raw;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + FLOAT_VOLTAGE_CFG, &raw);
	if (rc < 0)
		return rc;

	*val = SMB2_FLOAT_VOLTAGE_MIN_UV +
	       (raw & FLOAT_VOLTAGE_SETTING_MASK) * SMB2_FLOAT_VOLTAGE_STEP_UV;
	return 0;
}

static int smb_set_float_voltage(struct smb_chip *chip, unsigned int val_uv)
{
	unsigned int max_uv = chip->float_voltage_max_uv;
	unsigned int raw;

	if (!max_uv)
		max_uv = SMB2_FLOAT_VOLTAGE_MAX_UV;
	if (val_uv < SMB2_FLOAT_VOLTAGE_MIN_UV || val_uv > max_uv)
		return -EINVAL;

	raw = (val_uv - SMB2_FLOAT_VOLTAGE_MIN_UV) / SMB2_FLOAT_VOLTAGE_STEP_UV;
	return regmap_update_bits(chip->regmap, chip->base + FLOAT_VOLTAGE_CFG,
				  FLOAT_VOLTAGE_SETTING_MASK, raw);
}

static int smb_get_hvdcp_type(struct smb_chip *chip, unsigned int *qc_bits)
{
	unsigned int apsd_stat, result;
	int usb_online = 0;
	int rc;

	*qc_bits = 0;
	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (rc < 0 || !usb_online)
		return rc;

	rc = regmap_read(chip->regmap, chip->base + APSD_STATUS, &apsd_stat);
	if (rc < 0)
		return rc;
	if (!(apsd_stat & APSD_DTC_STATUS_DONE_BIT))
		return 0;

	rc = regmap_read(chip->regmap, chip->base + APSD_RESULT_STATUS,
			 &result);
	if (rc < 0)
		return rc;

	*qc_bits = result & (QC_3P0_BIT | QC_2P0_BIT);
	return 0;
}

static int smb_get_voltage_max(struct smb_chip *chip, int *val)
{
	unsigned int qc_bits = 0;
	int usb_online = 0;
	int rc;

	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (rc < 0 || !usb_online) {
		*val = 0;
		return rc;
	}

	mutex_lock(&chip->lock);
	if (chip->pd_active && chip->pd_voltage_uv) {
		*val = chip->pd_voltage_uv;
		mutex_unlock(&chip->lock);
		return 0;
	}
	mutex_unlock(&chip->lock);

	rc = smb_get_hvdcp_type(chip, &qc_bits);
	if (rc < 0)
		return rc;

	if (qc_bits & (QC_3P0_BIT | QC_2P0_BIT))
		*val = 9000000;
	else
		*val = 5000000;

	return 0;
}

static int smb_apsd_get_charger_type(struct smb_chip *chip, int *val)
{
	unsigned int apsd_stat, stat;
	int usb_online = 0;
	int rc;

	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (!usb_online) {
		*val = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		return rc;
	}

	mutex_lock(&chip->lock);
	if (chip->pd_active) {
		*val = chip->pd_usb_type;
		mutex_unlock(&chip->lock);
		return 0;
	}
	mutex_unlock(&chip->lock);

	rc = regmap_read(chip->regmap, chip->base + APSD_STATUS, &apsd_stat);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read apsd status, rc = %d", rc);
		return rc;
	}
	if (!(apsd_stat & APSD_DTC_STATUS_DONE_BIT)) {
		dev_dbg(chip->dev, "Apsd not ready");
		return -EAGAIN;
	}

	rc = regmap_read(chip->regmap, chip->base + APSD_RESULT_STATUS, &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read apsd result, rc = %d", rc);
		return rc;
	}

	stat &= APSD_RESULT_STATUS_MASK;

	if (stat & CDP_CHARGER_BIT)
		*val = POWER_SUPPLY_USB_TYPE_CDP;
	else if (stat & (QC_3P0_BIT | QC_2P0_BIT | DCP_CHARGER_BIT |
			 OCP_CHARGER_BIT | FLOAT_CHARGER_BIT))
		*val = POWER_SUPPLY_USB_TYPE_DCP;
	else if (chip->typec_current_ua > SDP_CURRENT_UA)
		*val = POWER_SUPPLY_USB_TYPE_C;
	else /* SDP_CHARGER_BIT (or others) */
		*val = POWER_SUPPLY_USB_TYPE_SDP;

	return 0;
}

static int smb_get_prop_status(struct smb_chip *chip, int *val)
{
	unsigned char stat[2];
	int usb_online = 0;
	int rc;

	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (!usb_online) {
		*val = POWER_SUPPLY_STATUS_DISCHARGING;
		return rc;
	}

	rc = regmap_bulk_read(chip->regmap,
			      chip->base + BATTERY_CHARGER_STATUS_1, &stat, 2);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read charging status ret=%d\n",
			rc);
		return rc;
	}

	if (stat[1] & CHARGER_ERROR_STATUS_BAT_OV_BIT) {
		*val = POWER_SUPPLY_STATUS_NOT_CHARGING;
		return 0;
	}

	stat[0] = stat[0] & BATTERY_CHARGER_STATUS_MASK;

	switch (stat[0]) {
	case TRICKLE_CHARGE:
	case PRE_CHARGE:
	case FAST_CHARGE:
	case FULLON_CHARGE:
	case TAPER_CHARGE:
		*val = POWER_SUPPLY_STATUS_CHARGING;
		return rc;
	case DISABLE_CHARGE:
		*val = POWER_SUPPLY_STATUS_NOT_CHARGING;
		return rc;
	case TERMINATE_CHARGE:
	case INHIBIT_CHARGE:
		*val = POWER_SUPPLY_STATUS_FULL;
		return rc;
	default:
		*val = POWER_SUPPLY_STATUS_UNKNOWN;
		return rc;
	}
}

static inline int smb_get_current_limit(struct smb_chip *chip,
					 unsigned int *val)
{
	int rc = regmap_read(chip->regmap, chip->base + ICL_STATUS, val);

	if (rc >= 0)
		*val *= CURRENT_SCALE_FACTOR;
	return rc;
}

static int smb_set_current_limit(struct smb_chip *chip, unsigned int val)
{
	unsigned char val_raw;
	bool pd_active;
	int rc;

	if (val > 4800000) {
		dev_err(chip->dev,
			"Can't set current limit higher than 4800000uA");
		return -EINVAL;
	}

	if (val <= 25000)
		return regmap_update_bits(chip->regmap,
					  chip->base + USBIN_CMD_IL,
					  USBIN_SUSPEND_BIT, USBIN_SUSPEND_BIT);

	mutex_lock(&chip->lock);
	pd_active = chip->pd_active;
	mutex_unlock(&chip->lock);

	if (val > SDP_CURRENT_UA || pd_active) {
		val_raw = val / CURRENT_SCALE_FACTOR;
		rc = regmap_write(chip->regmap,
				  chip->base + USBIN_CURRENT_LIMIT_CFG,
				  val_raw);
		if (rc < 0)
			return rc;

		rc = regmap_update_bits(chip->regmap,
					chip->base + USBIN_ICL_OPTIONS,
					USBIN_MODE_CHG_BIT,
					USBIN_MODE_CHG_BIT);
		if (rc < 0)
			return rc;

		rc = regmap_update_bits(chip->regmap,
					chip->base + USBIN_LOAD_CFG,
					ICL_OVERRIDE_AFTER_APSD_BIT,
					ICL_OVERRIDE_AFTER_APSD_BIT);
		if (rc < 0)
			return rc;
	} else {
		rc = regmap_update_bits(chip->regmap,
					chip->base + USBIN_ICL_OPTIONS,
					CFG_USB3P0_SEL_BIT | USB51_MODE_BIT |
					USBIN_MODE_CHG_BIT,
					val >= SDP_CURRENT_UA ? USB51_MODE_BIT : 0);
		if (rc < 0)
			return rc;

		rc = regmap_update_bits(chip->regmap,
					chip->base + USBIN_LOAD_CFG,
					ICL_OVERRIDE_AFTER_APSD_BIT, 0);
		if (rc < 0)
			return rc;
	}

	rc = regmap_update_bits(chip->regmap, chip->base + USBIN_CMD_IL,
				USBIN_SUSPEND_BIT, 0);
	if (rc < 0)
		return rc;

	return regmap_update_bits(chip->regmap, chip->base + CMD_HVDCP_2,
				  RESTART_AICL_BIT, RESTART_AICL_BIT);
}

static void smb_update_extcon(struct smb_chip *chip)
{
	int usb_online = 0;

	if (!chip->edev)
		return;

	if (smb_get_prop_usb_online(chip, &usb_online) < 0)
		return;

	extcon_set_state_sync(chip->edev, EXTCON_USB, !!usb_online);
}

static void smb_apply_pd_or_typec_limits(struct smb_chip *chip)
{
	unsigned int allow_cfg = USBIN_ADAPTER_ALLOW_5V;
	unsigned int icl_ua = 0;
	bool pd_active;

	mutex_lock(&chip->lock);
	pd_active = chip->pd_active;
	if (pd_active) {
		allow_cfg = chip->pd_voltage_uv >= 9000000 ?
			    USBIN_ADAPTER_ALLOW_5V_TO_9V :
			    USBIN_ADAPTER_ALLOW_5V;
		icl_ua = min(chip->pd_current_ua, (unsigned int)SMB2_ICL_MAX_UA);
	}
	mutex_unlock(&chip->lock);

	/* Keep HVDCP disabled while USB-PD owns VBUS negotiation; do not force
	 * HVDCP back on during non-PD Type-C events.
	 */
	if (pd_active)
		regmap_update_bits(chip->regmap,
				   chip->base + USBIN_OPTIONS_1_CFG,
				   HVDCP_EN_BIT, 0);
	regmap_update_bits(chip->regmap, chip->base + USBIN_ADAPTER_ALLOW_CFG,
			   USBIN_ADAPTER_ALLOW_MASK, allow_cfg);

	if (pd_active && icl_ua)
		smb_set_current_limit(chip, icl_ua);
}

static void smb_tcpm_work(struct work_struct *work)
{
	struct smb_chip *chip = container_of(work, struct smb_chip, tcpm_work);
	char tcpm_psy_name[64];
	struct power_supply *tcpm_psy;
	union power_supply_propval online = { 0 };
	union power_supply_propval usb_type = { 0 };
	union power_supply_propval curr_max = { 0 };
	union power_supply_propval volt_now = { 0 };
	bool changed = false;
	bool typec_changed = false;
	bool pd_active;

	mutex_lock(&chip->lock);
	strscpy(tcpm_psy_name, chip->tcpm_psy_name, sizeof(tcpm_psy_name));
	mutex_unlock(&chip->lock);

	if (!tcpm_psy_name[0])
		return;

	tcpm_psy = power_supply_get_by_name(tcpm_psy_name);
	if (!tcpm_psy)
		return;

	if (power_supply_get_property(tcpm_psy, POWER_SUPPLY_PROP_ONLINE,
				      &online) < 0) {
		power_supply_put(tcpm_psy);
		return;
	}

	if (online.intval) {
		power_supply_get_property(tcpm_psy, POWER_SUPPLY_PROP_USB_TYPE,
					  &usb_type);
		power_supply_get_property(tcpm_psy,
					  POWER_SUPPLY_PROP_CURRENT_MAX,
					  &curr_max);
		if (power_supply_get_property(tcpm_psy,
					      POWER_SUPPLY_PROP_VOLTAGE_NOW,
					      &volt_now) < 0)
			volt_now.intval = 5000000;
	}
	power_supply_put(tcpm_psy);

	mutex_lock(&chip->lock);
	if (online.intval &&
	    (usb_type.intval == POWER_SUPPLY_USB_TYPE_PD ||
	     usb_type.intval == POWER_SUPPLY_USB_TYPE_PD_PPS)) {
		if (!chip->pd_active ||
		    chip->pd_current_ua != curr_max.intval ||
		    chip->pd_voltage_uv != volt_now.intval)
			changed = true;
		chip->pd_active = true;
		chip->pd_usb_type = usb_type.intval;
		chip->pd_current_ua = curr_max.intval;
		chip->pd_voltage_uv = volt_now.intval;
		chip->typec_current_ua = curr_max.intval;
	} else {
		if (chip->pd_active)
			changed = true;
		chip->pd_active = false;
		chip->pd_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		chip->pd_current_ua = 0;
		chip->pd_voltage_uv = 0;
		if (chip->typec_current_ua != (online.intval ? curr_max.intval : 0))
			typec_changed = true;
		chip->typec_current_ua = online.intval ? curr_max.intval : 0;
		if (!online.intval)
			chip->hvdcp_pulse_cnt = 0;
	}
	pd_active = chip->pd_active;
	mutex_unlock(&chip->lock);

	smb_apply_pd_or_typec_limits(chip);
	if (!pd_active && typec_changed)
		schedule_delayed_work(&chip->status_change_work, 0);
	if (changed)
		power_supply_changed(chip->chg_psy);
}

static int smb_tcpm_notifier_call(struct notifier_block *nb,
				  unsigned long event, void *data)
{
	struct smb_chip *chip = container_of(nb, struct smb_chip, tcpm_nb);
	struct power_supply *psy = data;

	if (event != PSY_EVENT_PROP_CHANGED || !psy || !psy->desc ||
	    !psy->desc->name)
		return NOTIFY_OK;

	if (strncmp(psy->desc->name, "tcpm-source-psy-", 16) != 0)
		return NOTIFY_OK;

	mutex_lock(&chip->lock);
	strscpy(chip->tcpm_psy_name, psy->desc->name,
		sizeof(chip->tcpm_psy_name));
	mutex_unlock(&chip->lock);

	schedule_work(&chip->tcpm_work);
	return NOTIFY_OK;
}

static void smb_status_change_work(struct work_struct *work)
{
	unsigned int charger_type, current_ua, typec_current_ua, qc_bits = 0;
	int usb_online = 0;
	int count, rc;
	struct smb_chip *chip;

	chip = container_of(work, struct smb_chip, status_change_work.work);

	smb_update_extcon(chip);

	smb_get_prop_usb_online(chip, &usb_online);
	if (!usb_online) {
		mutex_lock(&chip->lock);
		chip->hvdcp_pulse_cnt = 0;
		mutex_unlock(&chip->lock);
		regmap_update_bits(chip->regmap, chip->base + USBIN_LOAD_CFG,
				   ICL_OVERRIDE_AFTER_APSD_BIT, 0);
		regmap_update_bits(chip->regmap, chip->base + USBIN_ICL_OPTIONS,
				   CFG_USB3P0_SEL_BIT | USB51_MODE_BIT |
				   USBIN_MODE_CHG_BIT, USB51_MODE_BIT);
		regmap_update_bits(chip->regmap, chip->base + USBIN_CMD_IL,
				   USBIN_SUSPEND_BIT, 0);
		return;
	}

	mutex_lock(&chip->lock);
	if (chip->pd_active) {
		mutex_unlock(&chip->lock);
		smb_apply_pd_or_typec_limits(chip);
		power_supply_changed(chip->chg_psy);
		return;
	}
	mutex_unlock(&chip->lock);

	for (count = 0; count < 3; count++) {
		dev_dbg(chip->dev, "get charger type retry %d\n", count);
		rc = smb_apsd_get_charger_type(chip, &charger_type);
		if (rc != -EAGAIN)
			break;
		msleep(100);
	}

	if (rc < 0 && rc != -EAGAIN) {
		dev_err(chip->dev, "get charger type failed: %d\n", rc);
		return;
	}

	if (rc < 0) {
		rc = regmap_update_bits(chip->regmap, chip->base + CMD_APSD,
					APSD_RERUN_BIT, APSD_RERUN_BIT);
		schedule_delayed_work(&chip->status_change_work,
				      msecs_to_jiffies(1000));
		dev_dbg(chip->dev, "get charger type failed, rerun apsd\n");
		return;
	}

	smb_get_hvdcp_type(chip, &qc_bits);

	mutex_lock(&chip->lock);
	typec_current_ua = chip->typec_current_ua;
	mutex_unlock(&chip->lock);

	switch (charger_type) {
	case POWER_SUPPLY_USB_TYPE_CDP:
		current_ua = CDP_CURRENT_UA;
		break;
	case POWER_SUPPLY_USB_TYPE_DCP:
		current_ua = (qc_bits & (QC_3P0_BIT | QC_2P0_BIT)) ?
			     HVDCP_CURRENT_UA : DCP_CURRENT_UA;
		break;
	case POWER_SUPPLY_USB_TYPE_C:
		current_ua = typec_current_ua ? : SDP_CURRENT_UA;
		break;
	case POWER_SUPPLY_USB_TYPE_SDP:
	default:
		current_ua = SDP_CURRENT_UA;
		break;
	}

	if (typec_current_ua > current_ua &&
	    charger_type != POWER_SUPPLY_USB_TYPE_SDP)
		current_ua = typec_current_ua;

	current_ua = min(current_ua, (unsigned int)SMB2_ICL_MAX_UA);
	smb_set_current_limit(chip, current_ua);
	power_supply_changed(chip->chg_psy);
}

static int smb_get_iio_chan(struct smb_chip *chip, struct iio_channel *chan,
			     int *val)
{
	int usb_online = 0;
	int rc;

	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (rc < 0 || !usb_online) {
		*val = 0;
		return 0;
	}

	if (IS_ERR(chan)) {
		dev_err(chip->dev, "Failed to chan, err = %li", PTR_ERR(chan));
		return PTR_ERR(chan);
	}

	return iio_read_channel_processed(chan, val);
}

static int smb_get_prop_health(struct smb_chip *chip, int *val)
{
	int rc;
	unsigned int stat, usbin_stat;

	rc = regmap_read(chip->regmap, chip->base + INT_RT_STS, &usbin_stat);
	if (rc == 0 && (usbin_stat & USBIN_OV_RT_STS_BIT)) {
		*val = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		return 0;
	}

	rc = regmap_read(chip->regmap, chip->base + BATTERY_CHARGER_STATUS_2,
			 &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read charger status rc=%d\n", rc);
		return rc;
	}

	if (stat & CHARGER_ERROR_STATUS_BAT_OV_BIT)
		*val = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
	else if (stat & BAT_TEMP_STATUS_TOO_COLD_BIT)
		*val = POWER_SUPPLY_HEALTH_COLD;
	else if (stat & BAT_TEMP_STATUS_TOO_HOT_BIT)
		*val = POWER_SUPPLY_HEALTH_OVERHEAT;
	else if (stat & BAT_TEMP_STATUS_COLD_SOFT_LIMIT_BIT)
		*val = POWER_SUPPLY_HEALTH_COOL;
	else if (stat & BAT_TEMP_STATUS_HOT_SOFT_LIMIT_BIT)
		*val = POWER_SUPPLY_HEALTH_WARM;
	else
		*val = POWER_SUPPLY_HEALTH_GOOD;

	return 0;
}

static int smb_get_property(struct power_supply *psy,
			     enum power_supply_property psp,
			     union power_supply_propval *val)
{
	struct smb_chip *chip = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "Qualcomm";
		return 0;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = chip->name;
		return 0;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		return smb_get_current_limit(chip, &val->intval);
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		return smb_get_iio_chan(chip, chip->usb_in_i_chan,
					 &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		return smb_get_fast_charge_current(chip, &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
		val->intval = chip->batt_info->constant_charge_current_max_ua;
		return 0;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return smb_get_float_voltage(chip, &val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX:
		val->intval = chip->float_voltage_max_uv;
		return 0;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		return smb_get_voltage_max(chip, &val->intval);
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		return smb_get_iio_chan(chip, chip->usb_in_v_chan,
					 &val->intval);
	case POWER_SUPPLY_PROP_ONLINE:
		return smb_get_prop_usb_online(chip, &val->intval);
	case POWER_SUPPLY_PROP_STATUS:
		return smb_get_prop_status(chip, &val->intval);
	case POWER_SUPPLY_PROP_HEALTH:
		return smb_get_prop_health(chip, &val->intval);
	case POWER_SUPPLY_PROP_USB_TYPE:
		return smb_apsd_get_charger_type(chip, &val->intval);
	case POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR:
		return smb_get_prop_charge_behaviour(chip, &val->intval);
	default:
		dev_err(chip->dev, "invalid property: %d\n", psp);
		return -EINVAL;
	}
}

/*
 * The charge behaviour is controlled by two bits:
 *
 *   CHARGING_ENABLE_CMD_BIT - when clear, the battery is not charged.
 *   USBIN_SUSPEND_BIT       - when set, the USB input is suspended, forcing
 *                             the system to run from the battery.
 *
 * AUTO            - normal firmware-controlled charging (input active,
 *                   charging enabled).
 * INHIBIT_CHARGE  - stop charging but keep the USB input active, so the
 *                   system keeps running from the charger (battery idle).
 * FORCE_DISCHARGE - suspend the USB input so the system drains the battery
 *                   even while a charger is connected.
 */
static int smb_set_charge_behaviour(struct smb_chip *chip, int behaviour)
{
	unsigned int chg_en, usb_susp;
	int rc;

	switch (behaviour) {
	case POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO:
		chg_en = CHARGING_ENABLE_CMD_BIT;
		usb_susp = 0;
		break;
	case POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE:
		chg_en = 0;
		usb_susp = 0;
		break;
	case POWER_SUPPLY_CHARGE_BEHAVIOUR_FORCE_DISCHARGE:
		chg_en = 0;
		usb_susp = USBIN_SUSPEND_BIT;
		break;
	default:
		return -EINVAL;
	}

	rc = regmap_update_bits(chip->regmap,
				chip->base + CHARGING_ENABLE_CMD,
				CHARGING_ENABLE_CMD_BIT, chg_en);
	if (rc < 0)
		return rc;

	return regmap_update_bits(chip->regmap, chip->base + USBIN_CMD_IL,
				  USBIN_SUSPEND_BIT, usb_susp);
}

static int smb_set_property(struct power_supply *psy,
			     enum power_supply_property psp,
			     const union power_supply_propval *val)
{
	struct smb_chip *chip = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		switch (val->intval) {
		case POWER_SUPPLY_STATUS_CHARGING:
			return regmap_update_bits(chip->regmap,
						  chip->base + USBIN_CMD_IL,
						  USBIN_SUSPEND_BIT, 0);
		case POWER_SUPPLY_STATUS_DISCHARGING:
		case POWER_SUPPLY_STATUS_NOT_CHARGING:
			return regmap_update_bits(chip->regmap,
						  chip->base + USBIN_CMD_IL,
						  USBIN_SUSPEND_BIT,
						  USBIN_SUSPEND_BIT);
		default:
			return -EINVAL;
		}
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		return smb_set_current_limit(chip, val->intval);
	case POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR:
		return smb_set_charge_behaviour(chip, val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		return smb_set_fast_charge_current(chip, val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return smb_set_float_voltage(chip, val->intval);
	default:
		dev_err(chip->dev, "No setter for property: %d\n", psp);
		return -EINVAL;
	}
}

static int smb_property_is_writable(struct power_supply *psy,
				     enum power_supply_property psp)
{
	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
	case POWER_SUPPLY_PROP_CURRENT_MAX:
	case POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return 1;
	default:
		return 0;
	}
}

static ssize_t hvdcp_type_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct smb_chip *chip = power_supply_get_drvdata(psy);
	unsigned int qc_bits = 0;
	int rc;

	mutex_lock(&chip->lock);
	if (chip->pd_active) {
		mutex_unlock(&chip->lock);
		return sysfs_emit(buf, "none\n");
	}
	mutex_unlock(&chip->lock);

	rc = smb_get_hvdcp_type(chip, &qc_bits);
	if (rc < 0)
		return rc;

	if (qc_bits & QC_3P0_BIT)
		return sysfs_emit(buf, "qc3\n");
	if (qc_bits & QC_2P0_BIT)
		return sysfs_emit(buf, "qc2\n");
	return sysfs_emit(buf, "none\n");
}
static DEVICE_ATTR_RO(hvdcp_type);

static ssize_t hvdcp_pulse_count_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct smb_chip *chip = power_supply_get_drvdata(psy);
	int cnt;

	mutex_lock(&chip->lock);
	cnt = chip->hvdcp_pulse_cnt;
	mutex_unlock(&chip->lock);

	return sysfs_emit(buf, "%d\n", cnt);
}
static DEVICE_ATTR_RO(hvdcp_pulse_count);

static ssize_t hvdcp_cmd_store(struct device *dev,
			       struct device_attribute *attr,
			       const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct smb_chip *chip = power_supply_get_drvdata(psy);
	unsigned int qc_bits = 0;
	int usb_online = 0;
	int rc = 0;

	rc = smb_get_prop_usb_online(chip, &usb_online);
	if (rc < 0)
		return rc;
	if (!usb_online)
		return -ENODEV;

	rc = smb_get_hvdcp_type(chip, &qc_bits);
	if (rc < 0)
		return rc;

	mutex_lock(&chip->lock);
	if (chip->pd_active) {
		mutex_unlock(&chip->lock);
		return -EBUSY;
	}

	if (sysfs_streq(buf, "dp_pulse")) {
		if (!(qc_bits & QC_3P0_BIT)) {
			rc = -EOPNOTSUPP;
		} else if (chip->hvdcp_pulse_cnt >= SMB2_HVDCP3_MAX_PULSES) {
			rc = -ERANGE;
		} else {
			rc = regmap_update_bits(chip->regmap,
						chip->base + CMD_HVDCP_2,
						SINGLE_INCREMENT_BIT,
						SINGLE_INCREMENT_BIT);
			if (!rc)
				chip->hvdcp_pulse_cnt++;
		}
	} else if (sysfs_streq(buf, "dm_pulse")) {
		if (!(qc_bits & QC_3P0_BIT)) {
			rc = -EOPNOTSUPP;
		} else if (chip->hvdcp_pulse_cnt <= 0) {
			rc = -ERANGE;
		} else {
			rc = regmap_update_bits(chip->regmap,
						chip->base + CMD_HVDCP_2,
						SINGLE_DECREMENT_BIT,
						SINGLE_DECREMENT_BIT);
			if (!rc)
				chip->hvdcp_pulse_cnt--;
		}
	} else if (sysfs_streq(buf, "force_5v")) {
		rc = regmap_update_bits(chip->regmap, chip->base + CMD_HVDCP_2,
					FORCE_5V_BIT, FORCE_5V_BIT);
		if (!rc)
			chip->hvdcp_pulse_cnt = 0;
	} else if (sysfs_streq(buf, "force_9v")) {
		if (!(qc_bits & (QC_2P0_BIT | QC_3P0_BIT))) {
			rc = -EOPNOTSUPP;
		} else {
			rc = regmap_update_bits(chip->regmap,
						chip->base + CMD_HVDCP_2,
						FORCE_9V_BIT, FORCE_9V_BIT);
			if (!rc)
				chip->hvdcp_pulse_cnt = SMB2_HVDCP3_MAX_PULSES;
		}
	} else if (sysfs_streq(buf, "aicl_rerun")) {
		rc = regmap_update_bits(chip->regmap, chip->base + CMD_HVDCP_2,
					RESTART_AICL_BIT, RESTART_AICL_BIT);
	} else {
		rc = -EINVAL;
	}
	mutex_unlock(&chip->lock);

	return rc ? rc : count;
}
static DEVICE_ATTR_WO(hvdcp_cmd);

static struct attribute *smb_hvdcp_attrs[] = {
	&dev_attr_hvdcp_type.attr,
	&dev_attr_hvdcp_pulse_count.attr,
	&dev_attr_hvdcp_cmd.attr,
	NULL,
};

static const struct attribute_group smb_hvdcp_group = {
	.attrs = smb_hvdcp_attrs,
};

static const struct attribute_group *smb_psy_groups[] = {
	&smb_hvdcp_group,
	NULL,
};

static irqreturn_t smb_handle_batt_overvoltage(int irq, void *data)
{
	struct smb_chip *chip = data;
	unsigned int status;
	int rc;

	rc = regmap_read(chip->regmap,
			 chip->base + BATTERY_CHARGER_STATUS_2, &status);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read charger status: %d\n", rc);
		return IRQ_HANDLED;
	}

	if (status & CHARGER_ERROR_STATUS_BAT_OV_BIT) {
		/* The hardware stops charging automatically */
		dev_err(chip->dev, "battery overvoltage detected\n");
	}

	power_supply_changed(chip->chg_psy);

	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_usb_plugin(int irq, void *data)
{
	struct smb_chip *chip = data;

	smb_update_extcon(chip);
	power_supply_changed(chip->chg_psy);

	schedule_delayed_work(&chip->status_change_work,
			      msecs_to_jiffies(1500));

	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_usbin_ov(int irq, void *data)
{
	struct smb_chip *chip = data;
	unsigned int stat = 0;

	if (regmap_read(chip->regmap, chip->base + INT_RT_STS, &stat) == 0 &&
	    (stat & USBIN_OV_RT_STS_BIT))
		dev_err(chip->dev, "USBIN overvoltage detected\n");

	power_supply_changed(chip->chg_psy);
	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_usbin_uv(int irq, void *data)
{
	struct smb_chip *chip = data;
	unsigned int stat = 0;

	if (regmap_read(chip->regmap, chip->base + INT_RT_STS, &stat) == 0 &&
	    (stat & USBIN_UV_RT_STS_BIT))
		dev_dbg(chip->dev, "USBIN undervoltage detected\n");

	power_supply_changed(chip->chg_psy);
	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_usb_src_change(int irq, void *data)
{
	struct smb_chip *chip = data;

	schedule_delayed_work(&chip->status_change_work, msecs_to_jiffies(100));
	power_supply_changed(chip->chg_psy);

	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_usb_icl_change(int irq, void *data)
{
	struct smb_chip *chip = data;

	power_supply_changed(chip->chg_psy);

	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_chg_state_change(int irq, void *data)
{
	struct smb_chip *chip = data;

	power_supply_changed(chip->chg_psy);

	return IRQ_HANDLED;
}

static irqreturn_t smb_handle_wdog_bark(int irq, void *data)
{
	struct smb_chip *chip = data;
	int rc;

	power_supply_changed(chip->chg_psy);

	rc = regmap_write(chip->regmap, chip->base + BARK_BITE_WDOG_PET,
			  BARK_BITE_WDOG_PET_BIT);
	if (rc < 0)
		dev_err(chip->dev, "Couldn't pet the dog rc=%d\n", rc);

	return IRQ_HANDLED;
}

static const struct power_supply_desc smb_psy_desc = {
	.name = "pmi8998_charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.charge_behaviours = BIT(POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO) |
			     BIT(POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE) |
			     BIT(POWER_SUPPLY_CHARGE_BEHAVIOUR_FORCE_DISCHARGE),
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP) |
		     BIT(POWER_SUPPLY_USB_TYPE_C) |
		     BIT(POWER_SUPPLY_USB_TYPE_PD) |
		     BIT(POWER_SUPPLY_USB_TYPE_PD_PPS) |
		     BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN),
	.properties = smb_properties,
	.num_properties = ARRAY_SIZE(smb_properties),
	.get_property = smb_get_property,
	.set_property = smb_set_property,
	.property_is_writeable = smb_property_is_writable,
};

/* Init sequence derived from vendor downstream driver */
static const struct smb_init_register smb_init_seq[] = {
	{ .addr = AICL_RERUN_TIME_CFG, .mask = AICL_RERUN_TIME_MASK, .val = 0 },
	/*
	 * By default configure us as an upstream facing port
	 * FIXME: This will be handled by the type-c driver
	 */
	{ .addr = TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
	  .mask = TYPEC_POWER_ROLE_CMD_MASK | VCONN_EN_SRC_BIT |
		  VCONN_EN_VALUE_BIT,
	  .val = VCONN_EN_SRC_BIT },
	/*
	 * Disable Type-C factory mode and stay in Attached.SRC state when VCONN
	 * over-current happens
	 */
	{ .addr = TYPE_C_CFG,
	  .mask = FACTORY_MODE_DETECTION_EN_BIT | VCONN_OC_CFG_BIT,
	  .val = 0 },
	/* Configure VBUS for software control */
	{ .addr = OTG_CFG, .mask = OTG_EN_SRC_CFG_BIT, .val = 0 },
	/*
	 * Use VBAT to determine the recharge threshold when battery is full
	 * rather than the state of charge.
	 */
	{ .addr = FG_UPDATE_CFG_2_SEL,
	  .mask = SOC_LT_CHG_RECHARGE_THRESH_SEL_BIT |
		  VBT_LT_CHG_RECHARGE_THRESH_SEL_BIT,
	  .val = VBT_LT_CHG_RECHARGE_THRESH_SEL_BIT },
	/*
	 * Default to 5V input and keep HVDCP disabled at init; USB-PD or
	 * explicit HVDCP policy enables 9V negotiation once attached.
	 */
	{ .addr = USBIN_ADAPTER_ALLOW_CFG,
	  .mask = USBIN_ADAPTER_ALLOW_MASK,
	  .val = USBIN_ADAPTER_ALLOW_5V },
	{ .addr = HVDCP_PULSE_COUNT_MAX,
	  .mask = HVDCP_PULSE_COUNT_MAX_QC2_MASK |
		  HVDCP_PULSE_COUNT_MAX_QC3_MASK,
	  .val = (HVDCP_PULSE_COUNT_MAX_QC2_9V << 6) |
		 SMB2_HVDCP3_MAX_PULSES },
	{ .addr = USBIN_OPTIONS_1_CFG,
	  .mask = HVDCP_EN_BIT | HVDCP_AUTH_ALG_EN_CFG_BIT |
		  HVDCP_AUTONOMOUS_MODE_EN_CFG_BIT,
	  .val = HVDCP_AUTH_ALG_EN_CFG_BIT },
	/*
	 * Match downstream defaults
	 * CHG_EN_SRC_BIT - charger enable is controlled by software
	 * CHG_EN_POLARITY_BIT - polarity of charge enable pin when in HW control
	 *                       pulled low on OnePlus 6 and SHIFT6mq
	 * PRETOFAST_TRANSITION_CFG_BIT -
	 * BAT_OV_ECC_BIT -
	 * I_TERM_BIT - Current termination ?? 0 = enabled
	 * AUTO_RECHG_BIT - Enable automatic recharge when battery is full
	 *                  0 = enabled
	 * EN_ANALOG_DROP_IN_VBATT_BIT
	 * CHARGER_INHIBIT_BIT - Inhibit charging based on battery voltage
	 *                       instead of ??
	 */
	{ .addr = CHGR_CFG2,
	  .mask = CHG_EN_SRC_BIT | CHG_EN_POLARITY_BIT |
		  PRETOFAST_TRANSITION_CFG_BIT | BAT_OV_ECC_BIT | I_TERM_BIT |
		  AUTO_RECHG_BIT | EN_ANALOG_DROP_IN_VBATT_BIT |
		  CHARGER_INHIBIT_BIT,
	  .val = CHARGER_INHIBIT_BIT },
	/*
	 * Set the enable command only once CHGR_CFG2 has selected software
	 * control, or a charger its watchdog has disabled stays disabled.
	 */
	/*
	 * Clear USBIN_SUSPEND_BIT in case the bootloader left USB input
	 * suspended across reboot, otherwise the charger comes up in
	 * FORCE_DISCHARGE and drains the battery while plugged in.
	 */
	{ .addr = USBIN_CMD_IL,
	  .mask = USBIN_SUSPEND_BIT,
	  .val = 0 },
	{ .addr = CHARGING_ENABLE_CMD,
	  .mask = CHARGING_ENABLE_CMD_BIT,
	  .val = CHARGING_ENABLE_CMD_BIT },
	/* STAT pin software override, match downstream. Parallel charging? */
	{ .addr = STAT_CFG,
	  .mask = STAT_SW_OVERRIDE_CFG_BIT,
	  .val = STAT_SW_OVERRIDE_CFG_BIT },
	/* Clear any stale ICL override and default SDP to 500mA USB 2.0 */
	{ .addr = USBIN_LOAD_CFG,
	  .mask = ICL_OVERRIDE_AFTER_APSD_BIT,
	  .val = 0 },
	{ .addr = USBIN_ICL_OPTIONS,
	  .mask = USB51_MODE_BIT | USBIN_MODE_CHG_BIT,
	  .val = USB51_MODE_BIT },
	/*
	 * Match PM660 SMB2 watchdog configuration: 64s bark + 8s bite enabled
	 * only while plugged in, with AFP disabled and BITE_WDOG_DISABLE_CHARGING
	 * cleared. wdog-bark is configured as a wake IRQ and petted in its ISR.
	 */
	{ .addr = SNARL_BARK_BITE_WD_CFG,
	  .mask = BITE_WDOG_DISABLE_CHARGING_CFG_BIT |
		  BARK_WDOG_TIMEOUT_MASK | BITE_WDOG_TIMEOUT_MASK,
	  .val = (0x2 << 2) | 0x3 },
	{ .addr = WD_CFG,
	  .mask = WATCHDOG_TRIGGER_AFP_EN_BIT | WDOG_TIMER_EN_ON_PLUGIN_BIT |
		  BARK_WDOG_INT_EN_BIT | BITE_WDOG_INT_EN_BIT |
		  WDOG_TIMER_EN_BIT,
	  .val = WDOG_TIMER_EN_ON_PLUGIN_BIT | BARK_WDOG_INT_EN_BIT },
	/* These bits aren't documented anywhere */
	{ .addr = USBIN_5V_AICL_THRESHOLD_CFG,
	  .mask = USBIN_5V_AICL_THRESHOLD_CFG_MASK,
	  .val = 0x3 },
	{ .addr = USBIN_CONT_AICL_THRESHOLD_CFG,
	  .mask = USBIN_CONT_AICL_THRESHOLD_CFG_MASK,
	  .val = 0x3 },
	/*
	 * Enable Automatic Input Current Limit, this will slowly ramp up the current
	 * When connected to a wall charger, and automatically stop when it detects
	 * the charger current limit (voltage drop?) or it reaches the programmed limit.
	 */
	{ .addr = USBIN_AICL_OPTIONS_CFG,
	  .mask = USBIN_AICL_START_AT_MAX_BIT | USBIN_AICL_RERUN_EN_BIT |
		  USBIN_AICL_ADC_EN_BIT | USBIN_AICL_EN_BIT |
		  SUSPEND_ON_COLLAPSE_USBIN_BIT |
		  USBIN_HV_COLLAPSE_RESPONSE_BIT |
		  USBIN_LV_COLLAPSE_RESPONSE_BIT,
	  .val = USBIN_HV_COLLAPSE_RESPONSE_BIT |
		 USBIN_LV_COLLAPSE_RESPONSE_BIT | USBIN_AICL_RERUN_EN_BIT |
		 USBIN_AICL_EN_BIT },
	/*
	 * Set pre charge current to default, the OnePlus 6 bootloader
	 * sets this very conservatively.
	 */
	{ .addr = PRE_CHARGE_CURRENT_CFG,
	  .mask = PRE_CHARGE_CURRENT_SETTING_MASK,
	  .val = 500000 / CURRENT_SCALE_FACTOR },
};

static int smb_init_hw(struct smb_chip *chip)
{
	int rc, i;

	for (i = 0; i < ARRAY_SIZE(smb_init_seq); i++) {
		/*
		 * When a dedicated PMIC Type-C / VBUS regulator driver owns
		 * the Type-C and OTG peripherals, do not clobber their
		 * role, VCONN, or OTG configuration registers.
		 */
		if (chip->has_typec_driver &&
		    (smb_init_seq[i].addr == TYPE_C_INTRPT_ENB_SOFTWARE_CTRL ||
		     smb_init_seq[i].addr == TYPE_C_CFG ||
		     smb_init_seq[i].addr == OTG_CFG))
			continue;

		dev_dbg(chip->dev, "%d: Writing 0x%02x to 0x%02x\n", i,
			smb_init_seq[i].val, smb_init_seq[i].addr);
		rc = regmap_update_bits(chip->regmap,
					chip->base + smb_init_seq[i].addr,
					smb_init_seq[i].mask,
					smb_init_seq[i].val);
		if (rc < 0)
			return dev_err_probe(chip->dev, rc,
					     "%s: init command %d failed\n",
					     __func__, i);
	}

	return 0;
}

static int smb_init_jeita(struct smb_chip *chip)
{
	u32 fv_comp_uv = SMB2_JEITA_FV_COMP_DEFAULT_UV;
	u32 cc_comp_ua = SMB2_JEITA_CC_COMP_DEFAULT_UA;
	int rc;

	device_property_read_u32(chip->dev, "qcom,jeita-fv-comp-uv",
				 &fv_comp_uv);
	device_property_read_u32(chip->dev, "qcom,jeita-cc-comp-ua",
				 &cc_comp_ua);

	fv_comp_uv = min(fv_comp_uv, (u32)SMB2_JEITA_FV_COMP_MAX_UV);
	cc_comp_ua = min(cc_comp_ua, (u32)SMB2_JEITA_CC_COMP_MAX_UA);

	rc = regmap_update_bits(chip->regmap, chip->base + JEITA_FVCOMP_CFG,
				JEITA_FVCOMP_MASK,
				fv_comp_uv / SMB2_FLOAT_VOLTAGE_STEP_UV);
	if (rc < 0)
		return rc;

	rc = regmap_update_bits(chip->regmap, chip->base + JEITA_CCCOMP_CFG,
				JEITA_CCCOMP_MASK,
				cc_comp_ua / CURRENT_SCALE_FACTOR);
	if (rc < 0)
		return rc;

	return regmap_update_bits(chip->regmap, chip->base + JEITA_EN_CFG,
				  JEITA_EN_ALL_MASK, JEITA_EN_ALL_MASK);
}

static void smb_unregister_tcpm_notifier(void *data)
{
	struct smb_chip *chip = data;

	power_supply_unreg_notifier(&chip->tcpm_nb);
	cancel_work_sync(&chip->tcpm_work);
}

static void smb_restore_charge_enable(void *data)
{
	struct smb_chip *chip = data;
	int rc;

	rc = regmap_update_bits(chip->regmap,
				chip->base + CHARGING_ENABLE_CMD,
				CHARGING_ENABLE_CMD_BIT,
				chip->initial_charge_enable);
	if (rc < 0)
		dev_err(chip->dev, "Couldn't restore charging state: %d\n", rc);
}

static int smb_init_irq(struct smb_chip *chip, int *irq, const char *name,
			 irqreturn_t (*handler)(int irq, void *data),
			 unsigned long flags)
{
	int irqnum;
	int rc;

	irqnum = platform_get_irq_byname(to_platform_device(chip->dev), name);
	if (irqnum < 0)
		return irqnum;

	rc = devm_request_threaded_irq(chip->dev, irqnum, NULL, handler,
				       IRQF_ONESHOT | flags, name, chip);
	if (rc < 0)
		return rc;

	if (irq)
		*irq = irqnum;

	return 0;
}

static bool smb_has_sibling_typec(struct device *dev)
{
	struct device_node *parent = dev->parent ? dev->parent->of_node : NULL;
	struct device_node *child;

	if (!parent)
		return false;

	for_each_available_child_of_node(parent, child) {
		if (of_device_is_compatible(child, "qcom,pm660-typec") ||
		    of_device_is_compatible(child, "qcom,pmi8998-typec")) {
			of_node_put(child);
			return true;
		}
	}

	return false;
}

static void smb_disable_wdog_wake(void *data)
{
	struct smb_chip *chip = data;

	disable_irq_wake(chip->wdog_irq);
}

static int smb_probe(struct platform_device *pdev)
{
	struct power_supply_config supply_config = {};
	struct power_supply_desc *desc;
	struct smb_chip *chip;
	unsigned int charge_enable;
	unsigned int float_voltage_sel;
	int float_voltage_uv;
	int rc, irq;

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;
	chip->name = pdev->name;
	mutex_init(&chip->lock);
	chip->has_typec_driver = smb_has_sibling_typec(chip->dev);

	chip->regmap = dev_get_regmap(pdev->dev.parent, NULL);
	if (!chip->regmap)
		return dev_err_probe(chip->dev, -ENODEV,
				     "failed to locate the regmap\n");

	rc = device_property_read_u32(chip->dev, "reg", &chip->base);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't read base address\n");

	chip->usb_in_v_chan = devm_iio_channel_get(chip->dev, "usbin_v");
	if (IS_ERR(chip->usb_in_v_chan))
		return dev_err_probe(chip->dev, PTR_ERR(chip->usb_in_v_chan),
				     "Couldn't get usbin_v IIO channel\n");

	chip->usb_in_i_chan = devm_iio_channel_get(chip->dev, "usbin_i");
	if (IS_ERR(chip->usb_in_i_chan)) {
		return dev_err_probe(chip->dev, PTR_ERR(chip->usb_in_i_chan),
				     "Couldn't get usbin_i IIO channel\n");
	}

	rc = regmap_read(chip->regmap, chip->base + CHARGING_ENABLE_CMD,
			 &charge_enable);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't read charging state\n");

	chip->initial_charge_enable = charge_enable & CHARGING_ENABLE_CMD_BIT;
	rc = devm_add_action_or_reset(chip->dev, smb_restore_charge_enable, chip);
	if (rc)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't register charging state rollback\n");

	rc = smb_init_hw(chip);
	if (rc < 0)
		return rc;

	supply_config.drv_data = chip;
	supply_config.fwnode = dev_fwnode(&pdev->dev);
	supply_config.attr_grp = smb_psy_groups;

	desc = devm_kzalloc(chip->dev, sizeof(smb_psy_desc), GFP_KERNEL);
	if (!desc)
		return -ENOMEM;
	memcpy(desc, &smb_psy_desc, sizeof(smb_psy_desc));
	desc->name =
		devm_kasprintf(chip->dev, GFP_KERNEL, "%s-charger",
			       (const char *)device_get_match_data(chip->dev));
	if (!desc->name)
		return -ENOMEM;

	chip->chg_psy =
		devm_power_supply_register(chip->dev, desc, &supply_config);
	if (IS_ERR(chip->chg_psy))
		return dev_err_probe(chip->dev, PTR_ERR(chip->chg_psy),
				     "failed to register power supply\n");

	rc = power_supply_get_battery_info(chip->chg_psy, &chip->batt_info);
	if (rc)
		return dev_err_probe(chip->dev, rc,
				     "Failed to get battery info\n");
	if (chip->batt_info->constant_charge_current_max_ua == -EINVAL)
		chip->batt_info->constant_charge_current_max_ua = DCP_CURRENT_UA;

	rc = devm_delayed_work_autocancel(chip->dev, &chip->status_change_work,
					  smb_status_change_work);
	if (rc)
		return dev_err_probe(chip->dev, rc,
				     "Failed to init status change work\n");

	chip->edev = devm_extcon_dev_allocate(chip->dev, smb_extcon_cable);
	if (IS_ERR(chip->edev))
		return dev_err_probe(chip->dev, PTR_ERR(chip->edev),
				     "Failed to allocate extcon device\n");

	rc = devm_extcon_dev_register(chip->dev, chip->edev);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Failed to register extcon device\n");

	if (power_supply_battery_info_has_prop(chip->batt_info,
					       POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX)) {
		float_voltage_uv =
			chip->batt_info->constant_charge_voltage_max_uv;
	} else if (power_supply_battery_info_has_prop(chip->batt_info,
					      POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN)) {
		float_voltage_uv = chip->batt_info->voltage_max_design_uv;
	} else {
		dev_warn(chip->dev, "No battery float voltage; preserving hardware setting\n");
		goto skip_float_voltage;
	}

	if (float_voltage_uv < SMB2_FLOAT_VOLTAGE_MIN_UV ||
	    float_voltage_uv > SMB2_FLOAT_VOLTAGE_MAX_UV)
		return dev_err_probe(chip->dev, -EINVAL,
				     "float voltage %d uV outside %d-%d uV\n",
				     float_voltage_uv,
				     SMB2_FLOAT_VOLTAGE_MIN_UV,
				     SMB2_FLOAT_VOLTAGE_MAX_UV);

	float_voltage_sel =
		(float_voltage_uv - SMB2_FLOAT_VOLTAGE_MIN_UV) /
		SMB2_FLOAT_VOLTAGE_STEP_UV;
	chip->float_voltage_max_uv = float_voltage_uv;
	rc = regmap_update_bits(chip->regmap, chip->base + FLOAT_VOLTAGE_CFG,
				FLOAT_VOLTAGE_SETTING_MASK, float_voltage_sel);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc, "Couldn't set vbat max\n");

skip_float_voltage:
	rc = smb_init_jeita(chip);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't configure JEITA\n");

	INIT_WORK(&chip->tcpm_work, smb_tcpm_work);
	chip->tcpm_nb.notifier_call = smb_tcpm_notifier_call;
	rc = power_supply_reg_notifier(&chip->tcpm_nb);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't register TCPM notifier\n");

	rc = devm_add_action_or_reset(chip->dev, smb_unregister_tcpm_notifier,
				      chip);
	if (rc < 0)
		return rc;

	rc = smb_init_irq(chip, &irq, "bat-ov", smb_handle_batt_overvoltage, 0);
	if (rc < 0)
		return rc;

	rc = smb_init_irq(chip, &chip->cable_irq, "usb-plugin",
			  smb_handle_usb_plugin, IRQF_SHARED);
	if (rc < 0)
		return rc;

	rc = smb_init_irq(chip, &irq, "usbin-icl-change",
			  smb_handle_usb_icl_change, 0);
	if (rc < 0)
		return rc;
	rc = smb_init_irq(chip, &chip->wdog_irq, "wdog-bark",
			  smb_handle_wdog_bark, 0);
	if (rc < 0)
		return rc;

	if (enable_irq_wake(chip->wdog_irq) == 0) {
		rc = devm_add_action_or_reset(chip->dev, smb_disable_wdog_wake,
					      chip);
		if (rc < 0)
			return rc;
	}

	/* Pet watchdog once at probe to reset the bark timer cleanly */
	regmap_write(chip->regmap, chip->base + BARK_BITE_WDOG_PET,
		     BARK_BITE_WDOG_PET_BIT);

	/* Optional: not every device tree lists it */
	irq = platform_get_irq_byname_optional(pdev, "chg-state-change");
	if (irq > 0) {
		rc = devm_request_threaded_irq(chip->dev, irq, NULL,
					       smb_handle_chg_state_change,
					       IRQF_ONESHOT, "chg-state-change",
					       chip);
		if (rc < 0)
			return dev_err_probe(chip->dev, rc,
					     "Couldn't request irq chg-state-change\n");
	} else if (irq != -ENXIO) {
		return dev_err_probe(chip->dev, irq,
				     "Couldn't get irq chg-state-change\n");
	}

	/* Optional: notify immediately when APSD/HVDCP source type changes */
	if (platform_get_irq_byname_optional(pdev, "usbin-src-change") >= 0) {
		rc = smb_init_irq(chip, &irq, "usbin-src-change",
				  smb_handle_usb_src_change, 0);
		if (rc < 0)
			return rc;
	}

	/* Optional: report USBIN overvoltage/undervoltage faults immediately */
	if (platform_get_irq_byname_optional(pdev, "usbin-ov") >= 0) {
		rc = smb_init_irq(chip, &irq, "usbin-ov",
				  smb_handle_usbin_ov, 0);
		if (rc < 0)
			return rc;
	}
	if (platform_get_irq_byname_optional(pdev, "usbin-uv") >= 0) {
		rc = smb_init_irq(chip, &irq, "usbin-uv",
				  smb_handle_usbin_uv, 0);
		if (rc < 0)
			return rc;
	}

	devm_device_init_wakeup(chip->dev);

	rc = devm_pm_set_wake_irq(chip->dev, chip->cable_irq);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc, "Couldn't set wake irq\n");

	devm_remove_action(chip->dev, smb_restore_charge_enable, chip);

	platform_set_drvdata(pdev, chip);

	/*
	 * Program initial fast-charge current from the battery DT profile
	 * (falling back to 1.95 A if the battery node specifies less or more
	 * than the hardware limit).
	 */
	rc = smb_set_fast_charge_current(chip,
			chip->batt_info->constant_charge_current_max_ua);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't write fast charge current cfg");

	/* Initialise charger state */
	schedule_delayed_work(&chip->status_change_work, 0);

	return 0;
}

static const struct of_device_id smb_match_id_table[] = {
	{ .compatible = "qcom,pmi8998-charger", .data = "pmi8998" },
	{ .compatible = "qcom,pm660-charger", .data = "pm660" },
	{ /* sentinal */ }
};
MODULE_DEVICE_TABLE(of, smb_match_id_table);

static struct platform_driver qcom_spmi_smb = {
	.probe = smb_probe,
	.driver = {
		.name = "qcom-smbx-charger",
		.of_match_table = smb_match_id_table,
		},
};

module_platform_driver(qcom_spmi_smb);

MODULE_AUTHOR("Casey Connolly <casey.connolly@linaro.org>");
MODULE_DESCRIPTION("Qualcomm SMB2 Charger Driver");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("IIO_CONSUMER");
