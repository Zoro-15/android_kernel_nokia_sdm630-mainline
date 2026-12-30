// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2015, Sony Mobile Communications Inc.
 * Copyright (c) 2013, The Linux Foundation. All rights reserved.
 */

#include <linux/list.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/skbuff.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/rpmsg.h>
#include <linux/soc/qcom/qrtr.h>
#include <linux/workqueue.h>

#include "qrtr.h"

struct qrtr_smd_dev {
	struct qrtr_endpoint ep;
	struct rpmsg_endpoint *channel;
	struct device *dev;
	spinlock_t event_lock;
	struct list_head event_list;
	struct work_struct event_work;
};

struct qrtr_smd_event {
	struct list_head list;
	bool is_add;
	unsigned int node;
	unsigned int port;
	u16 service;
	u16 instance;
};

static int qcom_smd_qrtr_device_match(struct device *dev, const struct device_driver *drv)
{
	struct qrtr_device *qdev = to_qrtr_device(dev);
	struct qrtr_driver *qdrv = to_qrtr_driver(drv);
	const struct qrtr_device_id *id = qdrv->id_table;

	if (!id)
		return 0;

	while (id->service != 0) {
		if (id->service == qdev->service && id->instance == qdev->instance)
			return 1;
		id++;
	}

	return 0;
}

static int qcom_smd_qrtr_uevent(const struct device *dev, struct kobj_uevent_env *env)
{
	const struct qrtr_device *qdev = to_qrtr_device(dev);

	return add_uevent_var(env, "MODALIAS=%s%x:%x", QRTR_MODULE_PREFIX, qdev->service,
			      qdev->instance);
}

static int qcom_smd_qrtr_device_probe(struct device *dev)
{
	struct qrtr_device *qdev = to_qrtr_device(dev);
	struct qrtr_driver *qdrv = to_qrtr_driver(dev->driver);

	return qdrv->probe(qdev);
}

static void qcom_smd_qrtr_device_remove(struct device *dev)
{
	struct qrtr_device *qdev = to_qrtr_device(dev);
	struct qrtr_driver *qdrv = to_qrtr_driver(dev->driver);

	if (qdrv->remove)
		qdrv->remove(qdev);
}

const struct bus_type qrtr_bus = {
	.name		= "qrtr",
	.match		= qcom_smd_qrtr_device_match,
	.uevent		= qcom_smd_qrtr_uevent,
	.probe		= qcom_smd_qrtr_device_probe,
	.remove		= qcom_smd_qrtr_device_remove,
};
EXPORT_SYMBOL_GPL(qrtr_bus);

int __qrtr_driver_register(struct qrtr_driver *drv, struct module *owner)
{
	drv->driver.bus = &qrtr_bus;
	drv->driver.owner = owner;

	return driver_register(&drv->driver);
}
EXPORT_SYMBOL_GPL(__qrtr_driver_register);

void qrtr_driver_unregister(struct qrtr_driver *drv)
{
	driver_unregister(&drv->driver);
}
EXPORT_SYMBOL_GPL(qrtr_driver_unregister);

static void qcom_smd_qrtr_dev_release(struct device *dev)
{
	struct qrtr_device *qdev = to_qrtr_device(dev);

	kfree(qdev);
}

static int qcom_smd_qrtr_match_device_by_port(struct device *dev, const void *data)
{
	struct qrtr_device *qdev = to_qrtr_device(dev);
	unsigned int port = *(unsigned int *)data;

	return qdev->port == port;
}

static void qcom_smd_qrtr_add_device_one(struct qrtr_smd_dev *qsdev,
					 const struct qrtr_smd_event *ev)
{
	struct qrtr_device *qdev;
	struct device *existing;
	char name[48];
	int ret;

	scnprintf(name, sizeof(name), "%u-%u-%u-%u",
		  ev->node, ev->port,
		  ev->service, ev->instance);
	existing = device_find_child_by_name(qsdev->dev, name);
	if (existing) {
		put_device(existing);
		return;
	}

	qdev = kzalloc(sizeof(*qdev), GFP_KERNEL);
	if (!qdev)
		return;

	qdev->node = ev->node;
	qdev->port = ev->port;
	qdev->service = ev->service;
	qdev->instance = ev->instance;

	dev_set_name(&qdev->dev, "%s", name);

	qdev->dev.bus = &qrtr_bus;
	qdev->dev.parent = qsdev->dev;
	qdev->dev.release = qcom_smd_qrtr_dev_release;
	qdev->dev.driver = NULL;

	ret = device_register(&qdev->dev);
	if (ret) {
		dev_err(qsdev->dev, "Failed to register QRTR device: %pe\n", ERR_PTR(ret));
		put_device(&qdev->dev);
	}
}

static void qcom_smd_qrtr_del_device_one(struct qrtr_smd_dev *qsdev,
					 const struct qrtr_smd_event *ev)
{
	unsigned int port = ev->port;
	struct device *dev;

	while ((dev = device_find_child(qsdev->dev, &port,
					qcom_smd_qrtr_match_device_by_port))) {
		device_unregister(dev);
		put_device(dev);
	}
}

static void qcom_smd_qrtr_event_worker(struct work_struct *work)
{
	struct qrtr_smd_dev *qsdev = container_of(work, struct qrtr_smd_dev, event_work);
	struct qrtr_smd_event *ev, *tmp;
	unsigned long flags;
	LIST_HEAD(events);

	spin_lock_irqsave(&qsdev->event_lock, flags);
	list_splice_tail_init(&qsdev->event_list, &events);
	spin_unlock_irqrestore(&qsdev->event_lock, flags);

	list_for_each_entry_safe(ev, tmp, &events, list) {
		list_del(&ev->list);
		if (ev->is_add)
			qcom_smd_qrtr_add_device_one(qsdev, ev);
		else
			qcom_smd_qrtr_del_device_one(qsdev, ev);
		kfree(ev);
	}
}

static void qcom_smd_qrtr_queue_event(struct qrtr_smd_dev *qsdev,
				      struct qrtr_smd_event *ev)
{
	unsigned long flags;

	spin_lock_irqsave(&qsdev->event_lock, flags);
	list_add_tail(&ev->list, &qsdev->event_list);
	spin_unlock_irqrestore(&qsdev->event_lock, flags);

	schedule_work(&qsdev->event_work);
}

static int qcom_smd_qrtr_add_device(struct qrtr_endpoint *parent, unsigned int node,
				    unsigned int port, u16 service, u16 instance)
{
	struct qrtr_smd_dev *qsdev = container_of(parent, struct qrtr_smd_dev, ep);
	struct qrtr_smd_event *ev;

	/* Called from glink hard IRQ context; avoid sleeping devm allocations. */
	ev = kzalloc(sizeof(*ev), GFP_ATOMIC);
	if (!ev)
		return -ENOMEM;

	ev->is_add = true;
	ev->node = node;
	ev->port = port;
	ev->service = service;
	ev->instance = instance;

	qcom_smd_qrtr_queue_event(qsdev, ev);

	return 0;
}

static int qcom_smd_qrtr_del_device(struct qrtr_endpoint *parent, unsigned int port)
{
	struct qrtr_smd_dev *qsdev = container_of(parent, struct qrtr_smd_dev, ep);
	struct qrtr_smd_event *ev;

	ev = kzalloc(sizeof(*ev), GFP_ATOMIC);
	if (!ev)
		return -ENOMEM;

	ev->is_add = false;
	ev->port = port;

	qcom_smd_qrtr_queue_event(qsdev, ev);

	return 0;
}

static int qcom_smd_qrtr_device_unregister(struct device *dev, void *data)
{
	device_unregister(dev);

	return 0;
}

/* from smd to qrtr */
static int qcom_smd_qrtr_callback(struct rpmsg_device *rpdev,
				  void *data, int len, void *priv, u32 addr)
{
	struct qrtr_smd_dev *qsdev = dev_get_drvdata(&rpdev->dev);
	int rc;

	if (!qsdev)
		return -EAGAIN;

	rc = qrtr_endpoint_post(&qsdev->ep, data, len);
	if (rc == -EINVAL) {
		dev_err(qsdev->dev, "invalid ipcrouter packet\n");
		/* return 0 to let smd drop the packet */
		rc = 0;
	}

	return rc;
}

/* from qrtr to smd */
static int qcom_smd_qrtr_send(struct qrtr_endpoint *ep, struct sk_buff *skb)
{
	struct qrtr_smd_dev *qsdev = container_of(ep, struct qrtr_smd_dev, ep);
	int rc;

	rc = skb_linearize(skb);
	if (rc)
		goto out;

	rc = rpmsg_send(qsdev->channel, skb->data, skb->len);

out:
	if (rc)
		kfree_skb(skb);
	else
		consume_skb(skb);
	return rc;
}

static int qcom_smd_qrtr_probe(struct rpmsg_device *rpdev)
{
	struct qrtr_smd_dev *qsdev;
	int rc;

	qsdev = devm_kzalloc(&rpdev->dev, sizeof(*qsdev), GFP_KERNEL);
	if (!qsdev)
		return -ENOMEM;

	qsdev->channel = rpdev->ept;
	qsdev->dev = &rpdev->dev;
	spin_lock_init(&qsdev->event_lock);
	INIT_LIST_HEAD(&qsdev->event_list);
	INIT_WORK(&qsdev->event_work, qcom_smd_qrtr_event_worker);
	qsdev->ep.xmit = qcom_smd_qrtr_send;
	qsdev->ep.add_device = qcom_smd_qrtr_add_device;
	qsdev->ep.del_device = qcom_smd_qrtr_del_device;

	rc = qrtr_endpoint_register(&qsdev->ep, QRTR_EP_NID_AUTO);
	if (rc)
		return rc;

	dev_set_drvdata(&rpdev->dev, qsdev);

	dev_dbg(&rpdev->dev, "Qualcomm SMD QRTR driver probed\n");

	return 0;
}

static void qcom_smd_qrtr_remove(struct rpmsg_device *rpdev)
{
	struct qrtr_smd_dev *qsdev = dev_get_drvdata(&rpdev->dev);
	struct qrtr_smd_event *ev, *tmp;
	unsigned long flags;
	LIST_HEAD(events);

	dev_set_drvdata(&rpdev->dev, NULL);

	qrtr_endpoint_unregister(&qsdev->ep);

	cancel_work_sync(&qsdev->event_work);

	spin_lock_irqsave(&qsdev->event_lock, flags);
	list_splice_init(&qsdev->event_list, &events);
	spin_unlock_irqrestore(&qsdev->event_lock, flags);

	list_for_each_entry_safe(ev, tmp, &events, list) {
		list_del(&ev->list);
		kfree(ev);
	}

	device_for_each_child(qsdev->dev, NULL, qcom_smd_qrtr_device_unregister);
}

static const struct rpmsg_device_id qcom_smd_qrtr_smd_match[] = {
	{ "IPCRTR" },
	{}
};

static struct rpmsg_driver qcom_smd_qrtr_driver = {
	.probe = qcom_smd_qrtr_probe,
	.remove = qcom_smd_qrtr_remove,
	.callback = qcom_smd_qrtr_callback,
	.id_table = qcom_smd_qrtr_smd_match,
	.drv = {
		.name = "qcom_smd_qrtr",
	},
};

static int __init qcom_smd_qrtr_init(void)
{
	int ret;

	ret = bus_register(&qrtr_bus);
	if (!ret)
		ret = register_rpmsg_driver(&qcom_smd_qrtr_driver);
	else
		bus_unregister(&qrtr_bus);

	return ret;
}

static void __exit qcom_smd_qrtr_exit(void)
{
	bus_unregister(&qrtr_bus);
	unregister_rpmsg_driver(&qcom_smd_qrtr_driver);
}

subsys_initcall(qcom_smd_qrtr_init);
module_exit(qcom_smd_qrtr_exit);

MODULE_ALIAS("rpmsg:IPCRTR");
MODULE_DESCRIPTION("Qualcomm IPC-Router SMD interface driver");
MODULE_LICENSE("GPL v2");
