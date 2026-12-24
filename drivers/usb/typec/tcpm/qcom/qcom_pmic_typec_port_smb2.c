// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2016-2019 The Linux Foundation. All rights reserved.
 * Copyright (c) 2023, Linaro Ltd. All rights reserved.
 *
 * Qualcomm SMB2 (PM660 / PMI8998) USB Type-C port backend for qcom_pmic_typec.
 */

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/string_choices.h>
#include <linux/usb/tcpm.h>
#include <linux/workqueue.h>

#include "qcom_pmic_typec.h"
#include "qcom_pmic_typec_port.h"

/* SMB2 USBIN Type-C registers (offsets from USBIN base 0x1300) */
#define SMB2_TYPE_C_STATUS_1				0x0B
#define SMB2_UFP_TYPEC_MASK				GENMASK(7, 5)
#define SMB2_UFP_TYPEC_RDSTD_BIT			BIT(7)
#define SMB2_UFP_TYPEC_RD1P5_BIT			BIT(6)
#define SMB2_UFP_TYPEC_RD3P0_BIT			BIT(5)

#define SMB2_TYPE_C_STATUS_2				0x0C
#define SMB2_DFP_TYPEC_MASK				GENMASK(3, 0)
#define SMB2_DFP_RD_OPEN_BIT				BIT(3)
#define SMB2_DFP_RD_RA_VCONN_BIT			BIT(2)
#define SMB2_DFP_RD_RD_BIT				BIT(1)
#define SMB2_DFP_RA_RA_BIT				BIT(0)

#define SMB2_TYPE_C_STATUS_4				0x0E
#define SMB2_UFP_DFP_MODE_STATUS_BIT			BIT(7)
#define SMB2_TYPEC_VBUS_STATUS_BIT			BIT(6)
#define SMB2_TYPEC_VBUS_ERROR_STATUS_BIT		BIT(5)
#define SMB2_TYPEC_DEBOUNCE_DONE_STATUS_BIT		BIT(4)
#define SMB2_CC_ORIENTATION_BIT				BIT(1)
#define SMB2_CC_ATTACHED_BIT				BIT(0)

#define SMB2_TYPE_C_CFG					0x58
#define SMB2_FACTORY_MODE_DETECTION_EN_BIT		BIT(5)
#define SMB2_VCONN_OC_CFG_BIT				BIT(1)
#define SMB2_TYPE_C_OR_U_USB_BIT			BIT(0)

#define SMB2_TYPE_C_CFG_2				0x59
#define SMB2_DFP_CC_1P4V_OR_1P6V_BIT			BIT(6)
#define SMB2_VCONN_SOFTSTART_CFG_MASK			GENMASK(5, 4)
#define SMB2_EN_TRY_SOURCE_MODE_BIT			BIT(3)
#define SMB2_EN_80UA_180UA_CUR_SOURCE_BIT		BIT(0)

#define SMB2_TYPE_C_CFG_3				0x5A
#define SMB2_TYPEC_LEGACY_CABLE_INT_EN_BIT		BIT(6)
#define SMB2_TYPEC_NONCOMPLIANT_LEGACY_CABLE_INT_EN_BIT	BIT(5)
#define SMB2_EN_TRYSINK_MODE_BIT			BIT(2)
#define SMB2_ALLOW_PD_DURING_UFP_TCCDB_BIT		BIT(0)

#define SMB2_TAPER_TIMER_SEL_CFG			0x64
#define SMB2_TYPEC_SPARE_CFG_BIT			BIT(7)
#define SMB2_TYPEC_DRP_DFP_TIME_CFG_BIT			BIT(5)

#define SMB2_TYPE_C_INTRPT_ENB				0x67
#define SMB2_TYPEC_CCSTATE_CHANGE_INT_EN_BIT		BIT(2)

#define SMB2_USBIN_INT_RT_STS				0x10
#define SMB2_USBIN_PLUGIN_RT_STS			BIT(4)

#define SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL		0x68
#define SMB2_EXIT_SNK_BASED_ON_CC_BIT			BIT(7)
#define SMB2_VCONN_EN_ORIENTATION_BIT			BIT(6)
#define SMB2_TYPEC_VCONN_OVERCURR_INT_EN_BIT		BIT(5)
#define SMB2_VCONN_EN_SRC_BIT				BIT(4)
#define SMB2_VCONN_EN_VALUE_BIT				BIT(3)
#define SMB2_TYPEC_POWER_ROLE_CMD_MASK			GENMASK(2, 0)
#define SMB2_UFP_EN_CMD_BIT				BIT(2)
#define SMB2_DFP_EN_CMD_BIT				BIT(1)
#define SMB2_TYPEC_DISABLE_CMD_BIT			BIT(0)

#define SMB2_TYPEC_VBUS_IRQ				0x0
#define SMB2_TYPEC_CC_CHANGE_IRQ			0x1

struct pmic_typec_port_smb2 {
	struct device		*dev;
	struct tcpm_port	*tcpm_port;
	struct regmap		*regmap;
	u32			base;

	int			vbus_irq;
	int			cc_irq;

	struct regulator	*vdd_vbus;
	bool			vbus_enabled;
	struct mutex		vbus_lock;
	struct mutex		reg_lock;

	bool			started;
	bool			debouncing_cc;
	struct delayed_work	cc_debounce_dwork;

	spinlock_t		lock;
};

static inline struct pmic_typec_port_smb2 *
tcpm_to_smb2_port(struct pmic_typec *tcpm)
{
	return (struct pmic_typec_port_smb2 *)tcpm->pmic_typec_port;
}

static void smb2_typec_cc_debounce(struct work_struct *work)
{
	struct pmic_typec_port_smb2 *port =
		container_of(work, struct pmic_typec_port_smb2,
			     cc_debounce_dwork.work);
	unsigned long flags;
	bool notify;

	spin_lock_irqsave(&port->lock, flags);
	port->debouncing_cc = false;
	notify = port->started && port->tcpm_port;
	spin_unlock_irqrestore(&port->lock, flags);

	if (notify)
		tcpm_cc_change(port->tcpm_port);
}

static irqreturn_t smb2_typec_vbus_isr(int irq, void *dev_id)
{
	struct pmic_typec_port_smb2 *port = dev_id;
	unsigned long flags;
	bool started, notify_cc;

	spin_lock_irqsave(&port->lock, flags);
	started = port->started;
	notify_cc = started && !port->debouncing_cc;
	spin_unlock_irqrestore(&port->lock, flags);

	if (started && port->tcpm_port) {
		tcpm_vbus_change(port->tcpm_port);
		/*
		 * Passive USB-A-to-C cables pull CC through VBUS, so unplug
		 * drops VBUS and CC together; re-poll CC so TCPM detaches
		 * even if the edge-rising type-c-change IRQ is missed.
		 */
		if (notify_cc)
			tcpm_cc_change(port->tcpm_port);
	}

	return IRQ_HANDLED;
}

static irqreturn_t smb2_typec_cc_isr(int irq, void *dev_id)
{
	struct pmic_typec_port_smb2 *port = dev_id;
	unsigned long flags;
	bool notify;

	spin_lock_irqsave(&port->lock, flags);
	notify = port->started && !port->debouncing_cc;
	spin_unlock_irqrestore(&port->lock, flags);

	if (notify && port->tcpm_port)
		tcpm_cc_change(port->tcpm_port);

	return IRQ_HANDLED;
}

static int smb2_typec_vbus_detect(struct pmic_typec_port_smb2 *port)
{
	unsigned int rt_sts = 0;
	int ret;

	ret = regmap_read(port->regmap, port->base + SMB2_USBIN_INT_RT_STS,
			  &rt_sts);
	if (ret)
		return 0;

	return !!(rt_sts & SMB2_USBIN_PLUGIN_RT_STS);
}

static int smb2_typec_get_vbus(struct tcpc_dev *tcpc)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	int ret;

	mutex_lock(&port->vbus_lock);
	ret = port->vbus_enabled || smb2_typec_vbus_detect(port);
	mutex_unlock(&port->vbus_lock);

	return ret;
}

static int smb2_typec_set_vbus(struct tcpc_dev *tcpc, bool on, bool sink)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	int ret = 0;

	mutex_lock(&port->vbus_lock);
	if (port->vbus_enabled == on)
		goto done;

	if (on)
		ret = regulator_enable(port->vdd_vbus);
	else
		ret = regulator_disable(port->vdd_vbus);
	if (ret)
		goto done;

	port->vbus_enabled = on;
	if (port->tcpm_port)
		tcpm_vbus_change(port->tcpm_port);

done:
	dev_dbg(port->dev, "set_vbus: on=%d ret=%d\n", on, ret);
	mutex_unlock(&port->vbus_lock);

	return ret;
}

static int smb2_typec_get_cc(struct tcpc_dev *tcpc,
			     enum typec_cc_status *cc1,
			     enum typec_cc_status *cc2)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned int stat4, val;
	enum typec_cc_status active_cc;
	bool attached, orient;
	int ret;

	if (READ_ONCE(port->debouncing_cc))
		return -EBUSY;

	ret = regmap_read(port->regmap, port->base + SMB2_TYPE_C_STATUS_4,
			  &stat4);
	if (ret)
		return ret;

	*cc1 = TYPEC_CC_OPEN;
	*cc2 = TYPEC_CC_OPEN;

	attached = !!(stat4 & SMB2_CC_ATTACHED_BIT);
	if (!attached)
		return 0;

	orient = !!(stat4 & SMB2_CC_ORIENTATION_BIT);

	if (stat4 & SMB2_UFP_DFP_MODE_STATUS_BIT) {
		/* DFP (source): partner is sink (Rd / Ra) */
		ret = regmap_read(port->regmap,
				  port->base + SMB2_TYPE_C_STATUS_2, &val);
		if (ret)
			return ret;

		val &= SMB2_DFP_TYPEC_MASK;
		if (val & SMB2_DFP_RA_RA_BIT) {
			*cc1 = TYPEC_CC_RA;
			*cc2 = TYPEC_CC_RA;
			return 0;
		}
		if (val & SMB2_DFP_RD_RD_BIT) {
			*cc1 = TYPEC_CC_RD;
			*cc2 = TYPEC_CC_RD;
			return 0;
		}
		if (val & SMB2_DFP_RD_RA_VCONN_BIT) {
			*cc1 = TYPEC_CC_RA;
			*cc2 = TYPEC_CC_RA;
			active_cc = TYPEC_CC_RD;
		} else if (val & SMB2_DFP_RD_OPEN_BIT) {
			active_cc = TYPEC_CC_RD;
		} else {
			/* Detached (open/open) */
			return 0;
		}
	} else {
		/* UFP (sink): partner is source (Rp) */
		ret = regmap_read(port->regmap,
				  port->base + SMB2_TYPE_C_STATUS_1, &val);
		if (ret)
			return ret;

		val &= SMB2_UFP_TYPEC_MASK;
		if (val & SMB2_UFP_TYPEC_RD3P0_BIT)
			active_cc = TYPEC_CC_RP_3_0;
		else if (val & SMB2_UFP_TYPEC_RD1P5_BIT)
			active_cc = TYPEC_CC_RP_1_5;
		else if (val & SMB2_UFP_TYPEC_RDSTD_BIT)
			active_cc = TYPEC_CC_RP_DEF;
		else
			/* Detached (open/open) */
			return 0;
	}

	if (orient)
		*cc2 = active_cc;
	else
		*cc1 = active_cc;

	dev_dbg(port->dev, "get_cc: stat4=0x%02x cc1=%d cc2=%d\n",
		stat4, *cc1, *cc2);

	return 0;
}

static void smb2_typec_set_cc_debounce(struct pmic_typec_port_smb2 *port)
{
	port->debouncing_cc = true;
	schedule_delayed_work(&port->cc_debounce_dwork, msecs_to_jiffies(2));
}

static int smb2_typec_set_cc(struct tcpc_dev *tcpc, enum typec_cc_status cc)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned int currsrc = 0;
	bool update_currsrc = false;
	unsigned long flags;
	int ret = 0;

	switch (cc) {
	case TYPEC_CC_OPEN:
	case TYPEC_CC_RD:
		break;
	case TYPEC_CC_RP_DEF:
		currsrc = 0;
		update_currsrc = true;
		break;
	case TYPEC_CC_RP_1_5:
	case TYPEC_CC_RP_3_0:
		/* PM660 SMB2 Rp current source supports 80uA (def) or 180uA (1.5A) */
		currsrc = SMB2_EN_80UA_180UA_CUR_SOURCE_BIT;
		update_currsrc = true;
		break;
	default:
		return -EINVAL;
	}

	mutex_lock(&port->reg_lock);
	if (update_currsrc)
		ret = regmap_update_bits(port->regmap,
					 port->base + SMB2_TYPE_C_CFG_2,
					 SMB2_EN_80UA_180UA_CUR_SOURCE_BIT,
					 currsrc);
	mutex_unlock(&port->reg_lock);

	if (!ret) {
		spin_lock_irqsave(&port->lock, flags);
		smb2_typec_set_cc_debounce(port);
		spin_unlock_irqrestore(&port->lock, flags);
	}

	return ret;
}

static int smb2_typec_set_polarity(struct tcpc_dev *tcpc,
				   enum typec_cc_polarity pol)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned int orient;
	int ret;

	/*
	 * On PM660 SMB2, VCONN_EN_ORIENTATION_BIT selects which CC line is
	 * routed to CC_OUT for PDPHY when TYPEC_SPARE_CFG_BIT (SW CC_OUT) is
	 * enabled: bit set = CC1 active (VCONN on CC2), bit clear = CC2 active.
	 */
	orient = (pol == TYPEC_POLARITY_CC2) ? 0 : SMB2_VCONN_EN_ORIENTATION_BIT;

	mutex_lock(&port->reg_lock);
	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
				 SMB2_VCONN_EN_ORIENTATION_BIT, orient);
	if (!ret)
		ret = regmap_update_bits(port->regmap,
					 port->base + SMB2_TAPER_TIMER_SEL_CFG,
					 SMB2_TYPEC_SPARE_CFG_BIT,
					 SMB2_TYPEC_SPARE_CFG_BIT);
	mutex_unlock(&port->reg_lock);

	dev_dbg(port->dev, "set_polarity: pol=%d ret=%d\n", pol, ret);
	return ret;
}

static int smb2_typec_set_vconn(struct tcpc_dev *tcpc, bool on)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned int stat4, orient, mask, val;
	int ret;

	mutex_lock(&port->reg_lock);
	ret = regmap_read(port->regmap, port->base + SMB2_TYPE_C_STATUS_4,
			  &stat4);
	if (ret)
		goto done;

	/* Drive VCONN on the inactive CC pin */
	orient = (stat4 & SMB2_CC_ORIENTATION_BIT) ?
		 0 : SMB2_VCONN_EN_ORIENTATION_BIT;
	if (on) {
		mask = SMB2_VCONN_EN_ORIENTATION_BIT |
		       SMB2_VCONN_EN_VALUE_BIT | SMB2_VCONN_EN_SRC_BIT;
		val = orient | SMB2_VCONN_EN_VALUE_BIT | SMB2_VCONN_EN_SRC_BIT;
	} else {
		mask = SMB2_VCONN_EN_VALUE_BIT;
		val = 0;
	}

	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
				 mask, val);
done:
	mutex_unlock(&port->reg_lock);

	dev_dbg(port->dev, "set_vconn: %s ret=%d\n", str_on_off(on), ret);
	return ret;
}

static int smb2_typec_start_toggling(struct tcpc_dev *tcpc,
				     enum typec_port_type port_type,
				     enum typec_cc_status cc)
{
	struct pmic_typec *tcpm = tcpc_to_tcpm(tcpc);
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned int role_cmd;
	unsigned long flags;
	int ret;

	switch (port_type) {
	case TYPEC_PORT_SRC:
		role_cmd = SMB2_DFP_EN_CMD_BIT;
		break;
	case TYPEC_PORT_SNK:
		role_cmd = SMB2_UFP_EN_CMD_BIT;
		break;
	case TYPEC_PORT_DRP:
	default:
		role_cmd = 0;
		break;
	}

	spin_lock_irqsave(&port->lock, flags);
	smb2_typec_set_cc_debounce(port);
	spin_unlock_irqrestore(&port->lock, flags);

	mutex_lock(&port->reg_lock);

	/* Return CC_OUT to hardware control before restarting detection */
	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TAPER_TIMER_SEL_CFG,
				 SMB2_TYPEC_SPARE_CFG_BIT, 0);
	if (ret)
		goto done;

	/* Hold disable bit long enough for the 32 kHz Type-C FSM to idle */
	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
				 SMB2_EXIT_SNK_BASED_ON_CC_BIT |
				 SMB2_TYPEC_POWER_ROLE_CMD_MASK,
				 SMB2_TYPEC_DISABLE_CMD_BIT);
	if (ret)
		goto done;

	usleep_range(5000, 5100);

	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
				 SMB2_TYPEC_POWER_ROLE_CMD_MASK, role_cmd);
done:
	mutex_unlock(&port->reg_lock);

	return ret;
}

static int smb2_typec_port_start(struct pmic_typec *tcpm,
				 struct tcpm_port *tcpm_port)
{
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned long flags;
	int ret;

	/* Trigger type-c-change IRQ strictly on CC state changes */
	ret = regmap_write(port->regmap, port->base + SMB2_TYPE_C_INTRPT_ENB,
			   SMB2_TYPEC_CCSTATE_CHANGE_INT_EN_BIT);
	if (ret)
		return ret;

	/* Select Type-C mode, disable factory mode, keep Attached.SRC on VCONN OC */
	ret = regmap_update_bits(port->regmap, port->base + SMB2_TYPE_C_CFG,
				 SMB2_FACTORY_MODE_DETECTION_EN_BIT |
				 SMB2_VCONN_OC_CFG_BIT |
				 SMB2_TYPE_C_OR_U_USB_BIT, 0);
	if (ret)
		return ret;

	/* Use 1.6V DFP CC threshold, maximize VCONN softstart, disable Try.SRC */
	ret = regmap_update_bits(port->regmap, port->base + SMB2_TYPE_C_CFG_2,
				 SMB2_DFP_CC_1P4V_OR_1P6V_BIT |
				 SMB2_VCONN_SOFTSTART_CFG_MASK |
				 SMB2_EN_TRY_SOURCE_MODE_BIT,
				 SMB2_DFP_CC_1P4V_OR_1P6V_BIT |
				 SMB2_VCONN_SOFTSTART_CFG_MASK);
	if (ret)
		return ret;

	/*
	 * Disable hardware Try.SNK (TCPM handles Try.SNK in software) and
	 * legacy cable IRQs, and allow PD messages during UFP debounce.
	 */
	ret = regmap_update_bits(port->regmap, port->base + SMB2_TYPE_C_CFG_3,
				 SMB2_TYPEC_LEGACY_CABLE_INT_EN_BIT |
				 SMB2_TYPEC_NONCOMPLIANT_LEGACY_CABLE_INT_EN_BIT |
				 SMB2_EN_TRYSINK_MODE_BIT |
				 SMB2_ALLOW_PD_DURING_UFP_TCCDB_BIT,
				 SMB2_ALLOW_PD_DURING_UFP_TCCDB_BIT);
	if (ret)
		return ret;

	/* Return CC_OUT to hardware control and extend DRP.DFP time */
	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TAPER_TIMER_SEL_CFG,
				 SMB2_TYPEC_SPARE_CFG_BIT |
				 SMB2_TYPEC_DRP_DFP_TIME_CFG_BIT,
				 SMB2_TYPEC_DRP_DFP_TIME_CFG_BIT);
	if (ret)
		return ret;

	/* Software VCONN control (off initially), clear EXIT_SNK, and DRP mode */
	ret = regmap_update_bits(port->regmap,
				 port->base + SMB2_TYPE_C_INTRPT_ENB_SOFTWARE_CTRL,
				 SMB2_EXIT_SNK_BASED_ON_CC_BIT |
				 SMB2_VCONN_EN_SRC_BIT |
				 SMB2_VCONN_EN_VALUE_BIT |
				 SMB2_TYPEC_POWER_ROLE_CMD_MASK,
				 SMB2_VCONN_EN_SRC_BIT);
	if (ret)
		return ret;

	spin_lock_irqsave(&port->lock, flags);
	port->tcpm_port = tcpm_port;
	port->started = true;
	port->debouncing_cc = false;
	spin_unlock_irqrestore(&port->lock, flags);

	/* Sync initial cable/VBUS state if already attached at boot */
	tcpm_vbus_change(tcpm_port);
	tcpm_cc_change(tcpm_port);

	return 0;
}

static void smb2_typec_port_stop(struct pmic_typec *tcpm)
{
	struct pmic_typec_port_smb2 *port = tcpm_to_smb2_port(tcpm);
	unsigned long flags;

	spin_lock_irqsave(&port->lock, flags);
	port->started = false;
	spin_unlock_irqrestore(&port->lock, flags);

	synchronize_irq(port->vbus_irq);
	synchronize_irq(port->cc_irq);
	disable_delayed_work_sync(&port->cc_debounce_dwork);
}

int qcom_pmic_typec_port_smb2_probe(struct platform_device *pdev,
				    struct pmic_typec *tcpm,
				    const struct pmic_typec_port_resources *res,
				    struct regmap *regmap,
				    u32 base)
{
	struct device *dev = &pdev->dev;
	struct pmic_typec_port_smb2 *port;
	int ret;

	port = devm_kzalloc(dev, sizeof(*port), GFP_KERNEL);
	if (!port)
		return -ENOMEM;

	mutex_init(&port->vbus_lock);
	mutex_init(&port->reg_lock);
	spin_lock_init(&port->lock);
	INIT_DELAYED_WORK(&port->cc_debounce_dwork, smb2_typec_cc_debounce);

	port->vdd_vbus = devm_regulator_get(dev, "vdd-vbus");
	if (IS_ERR(port->vdd_vbus))
		return PTR_ERR(port->vdd_vbus);

	port->dev = dev;
	port->base = base;
	port->regmap = regmap;

	port->vbus_irq = platform_get_irq_byname(pdev, "usbin-plugin");
	if (port->vbus_irq < 0)
		return port->vbus_irq;

	port->cc_irq = platform_get_irq_byname(pdev, "type-c-change");
	if (port->cc_irq < 0)
		return port->cc_irq;

	/* Shared with qcom_smbx charger on SMB2 USBIN peripheral */
	ret = devm_request_threaded_irq(dev, port->vbus_irq, NULL,
					smb2_typec_vbus_isr,
					IRQF_ONESHOT | IRQF_SHARED,
					"pmic-typec-vbus", port);
	if (ret)
		return ret;

	ret = devm_request_threaded_irq(dev, port->cc_irq, NULL,
					smb2_typec_cc_isr,
					IRQF_ONESHOT,
					"pmic-typec-cc", port);
	if (ret)
		return ret;

	tcpm->pmic_typec_port = (struct pmic_typec_port *)port;

	tcpm->tcpc.get_vbus = smb2_typec_get_vbus;
	tcpm->tcpc.set_vbus = smb2_typec_set_vbus;
	tcpm->tcpc.set_cc = smb2_typec_set_cc;
	tcpm->tcpc.get_cc = smb2_typec_get_cc;
	tcpm->tcpc.set_polarity = smb2_typec_set_polarity;
	tcpm->tcpc.set_vconn = smb2_typec_set_vconn;
	tcpm->tcpc.start_toggling = smb2_typec_start_toggling;

	tcpm->port_start = smb2_typec_port_start;
	tcpm->port_stop = smb2_typec_port_stop;

	return 0;
}
