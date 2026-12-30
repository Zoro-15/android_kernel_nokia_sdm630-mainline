// SPDX-License-Identifier: GPL-2.0-only
/*
 * Stand in for the msm-4.x diag driver's QRTR servers, and drop the data.
 *
 * On SDM660 the modem and ADSP send their diag traffic over QRTR: the
 * application processor runs the servers (service 0x1001, instance
 * <peripheral base> + {CNTL 0, DATA 2, DCI 4}) and the remote diag tasks
 * send to them as clients. With no server, the modem's diag task can't
 * hand its buffers off, starves, and the modem's watchdog takes it down
 * about 20 s after it comes online ("dog_hb.c:266:Task starvation: diag").
 *
 * Until there is a real /dev/diag, publish those servers and discard
 * whatever arrives.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/net.h>
#include <linux/qrtr.h>
#include <linux/slab.h>
#include <linux/socket.h>
#include <linux/workqueue.h>
#include <net/net_namespace.h>
#include <net/sock.h>

#define DIAG_SVC_ID		0x1001

#define MODEM_INST_BASE		0
#define LPASS_INST_BASE		64

#define INST_ID_CNTL		0
#define INST_ID_DATA		2
#define INST_ID_DCI		4

#define DIAG_CTRL_MSG_DTR	13
#define DIAG_CTRL_MSG_DIAGMODE	3
#define DIAG_CTRL_MSG_FEATURE	8
#define DIAG_CTRL_MSG_F3_MASK_V2 16
#define DIAG_CTRL_MSG_BUF_TX_MODE 17
#define DIAG_CTRL_MSG_TIME_SYNC	0x1c
#define DIAG_CTRL_MASK_SOME	3
#define DIAG_DS_SSID_FIRST	5000
#define DIAG_DS_SSID_LAST	5050
#define DIAG_DS_SSID_COUNT	(DIAG_DS_SSID_LAST - DIAG_DS_SSID_FIRST + 1)
#define DIAG_FEATURE_MASK_LEN	4

#define F_DIAG_FEATURE_MASK_SUPPORT	0
#define F_DIAG_REQ_RSP_SUPPORT		2
#define F_DIAG_SOCKETS_ENABLED		13
#define F_DIAG_MULTI_SIM_SUPPORT	20

#define DIAG_SINK_BUF_SIZE	0x4400

struct diag_ctrl_feature_mask_pkt {
	__le32 ctrl_pkt_id;
	__le32 ctrl_pkt_data_len;
	__le32 feature_mask_len;
	u8 feature_mask[DIAG_FEATURE_MASK_LEN];
} __packed;

struct diag_sink {
	struct socket *sock;
	struct work_struct work;
	u32 instance;
};

static const u32 diag_sink_instances[] = {
	MODEM_INST_BASE + INST_ID_CNTL,
	MODEM_INST_BASE + INST_ID_DATA,
	MODEM_INST_BASE + INST_ID_DCI,
	LPASS_INST_BASE + INST_ID_CNTL,
	LPASS_INST_BASE + INST_ID_DATA,
	LPASS_INST_BASE + INST_ID_DCI,
};

static struct diag_sink diag_sinks[ARRAY_SIZE(diag_sink_instances)];
static struct workqueue_struct *diag_sink_wq;
static void *diag_sink_buf;
static DEFINE_MUTEX(diag_sink_buf_lock);

static int diag_sink_announce(struct diag_sink *sink)
{
	struct sockaddr_qrtr sq = { .sq_family = AF_QIPCRTR };
	struct qrtr_ctrl_pkt pkt = {};
	struct msghdr msg = {};
	struct kvec iv = { &pkt, sizeof(pkt) };
	int ret;

	ret = kernel_getsockname(sink->sock, (struct sockaddr *)&sq);
	if (ret < 0)
		return ret;

	/* Announce the server to the name service, as diagfwd_socket did */
	pkt.cmd = cpu_to_le32(QRTR_TYPE_NEW_SERVER);
	pkt.server.service = cpu_to_le32(DIAG_SVC_ID);
	pkt.server.instance = cpu_to_le32(sink->instance);
	pkt.server.node = cpu_to_le32(sq.sq_node);
	pkt.server.port = cpu_to_le32(sq.sq_port);

	sq.sq_node = QRTR_NODE_BCAST;
	sq.sq_port = QRTR_PORT_CTRL;
	msg.msg_name = &sq;
	msg.msg_namelen = sizeof(sq);

	return kernel_sendmsg(sink->sock, &msg, &iv, 1, sizeof(pkt));
}

struct diag_ctrl_dtr_pkt {
	__le32 ctrl_pkt_id;
	__le32 ctrl_pkt_data_len;
	__le32 dtr_state;
} __packed;

struct diag_ctrl_diagmode_pkt {
	__le32 ctrl_pkt_id;
	__le32 ctrl_pkt_data_len;
	__le32 version;
	__le32 sleep_vote;
	__le32 real_time;
	__le32 use_nrt_values;
	__le32 commit_threshold;
	__le32 sleep_time;
	__le32 drain_timer_val;
	__le32 event_stale_time_val;
} __packed;

struct diag_ctrl_buf_tx_mode_pkt {
	__le32 ctrl_pkt_id;
	__le32 ctrl_pkt_data_len;
	__le32 version;
	u8 stream_id;
	u8 mode;
} __packed;

struct diag_ctrl_f3_mask_pkt {
	__le32 ctrl_pkt_id;
	__le32 ctrl_pkt_data_len;
	u8 stream_id;
	u8 preset_id;
	u8 status;
	u8 msg_mode;
	__le16 ssid_first;
	__le16 ssid_last;
	__le32 msg_mask_size;
	__le32 masks[DIAG_DS_SSID_COUNT];
} __packed;

static void diag_sink_send_ds_f3_mask(struct diag_sink *sink,
				      struct sockaddr_qrtr *sq)
{
	struct diag_ctrl_dtr_pkt dtr = {
		.ctrl_pkt_id = cpu_to_le32(DIAG_CTRL_MSG_DTR),
		.ctrl_pkt_data_len = cpu_to_le32(sizeof(__le32)),
		.dtr_state = cpu_to_le32(1),
	};
	struct diag_ctrl_diagmode_pkt dmode = {
		.ctrl_pkt_id = cpu_to_le32(DIAG_CTRL_MSG_DIAGMODE),
		.ctrl_pkt_data_len = cpu_to_le32(sizeof(dmode) - 8),
		.version = cpu_to_le32(2),
		.sleep_vote = cpu_to_le32(1),
		.real_time = cpu_to_le32(1),
	};
	struct diag_ctrl_buf_tx_mode_pkt txm = {
		.ctrl_pkt_id = cpu_to_le32(DIAG_CTRL_MSG_BUF_TX_MODE),
		.ctrl_pkt_data_len = cpu_to_le32(sizeof(txm) - 8),
		.version = cpu_to_le32(1),
		.stream_id = 1,
		.mode = 0,
	};
	struct diag_ctrl_f3_mask_pkt pkt = {
		.ctrl_pkt_id = cpu_to_le32(DIAG_CTRL_MSG_F3_MASK_V2),
		.ctrl_pkt_data_len = cpu_to_le32(12 + sizeof(__le32) * DIAG_DS_SSID_COUNT),
		.stream_id = 1,
		.preset_id = 1,
		.status = DIAG_CTRL_MASK_SOME,
		.msg_mode = 0,
		.ssid_first = cpu_to_le16(DIAG_DS_SSID_FIRST),
		.ssid_last = cpu_to_le16(DIAG_DS_SSID_LAST),
		.msg_mask_size = cpu_to_le32(DIAG_DS_SSID_COUNT),
	};
	struct msghdr msg = {
		.msg_name = sq,
		.msg_namelen = sizeof(*sq),
	};
	struct kvec dtr_iv = { &dtr, sizeof(dtr) };
	struct kvec dm_iv = { &dmode, sizeof(dmode) };
	struct kvec txm_iv = { &txm, sizeof(txm) };
	struct kvec iv = { &pkt, sizeof(pkt) };
	int i, ret, dtr_ret, dm_ret, txm_ret;

	for (i = 0; i < DIAG_DS_SSID_COUNT; i++)
		pkt.masks[i] = cpu_to_le32(0xffffffff);

	dtr_ret = kernel_sendmsg(sink->sock, &msg, &dtr_iv, 1, sizeof(dtr));
	dm_ret = kernel_sendmsg(sink->sock, &msg, &dm_iv, 1, sizeof(dmode));
	txm_ret = kernel_sendmsg(sink->sock, &msg, &txm_iv, 1, sizeof(txm));
	ret = kernel_sendmsg(sink->sock, &msg, &iv, 1, sizeof(pkt));
	pr_info("diag_qrtr_sink: sent DTR(%d) DM(%d) TXM(%d) DS F3 mask(%d) to %u:%u inst=%u\n",
		dtr_ret, dm_ret, txm_ret, ret, sq->sq_node, sq->sq_port, sink->instance);
}

static void diag_sink_reply_feature_mask(struct diag_sink *sink,
					 struct sockaddr_qrtr *sq)
{
	struct diag_ctrl_feature_mask_pkt pkt = {
		.ctrl_pkt_id = cpu_to_le32(DIAG_CTRL_MSG_FEATURE),
		.ctrl_pkt_data_len = cpu_to_le32(sizeof(u32) + DIAG_FEATURE_MASK_LEN),
		.feature_mask_len = cpu_to_le32(DIAG_FEATURE_MASK_LEN),
	};
	struct msghdr msg = {
		.msg_name = sq,
		.msg_namelen = sizeof(*sq),
	};
	struct kvec iv = { &pkt, sizeof(pkt) };
	int ret;

	pkt.feature_mask[F_DIAG_FEATURE_MASK_SUPPORT / 8] |=
		BIT(F_DIAG_FEATURE_MASK_SUPPORT & 7);
	pkt.feature_mask[F_DIAG_REQ_RSP_SUPPORT / 8] |=
		BIT(F_DIAG_REQ_RSP_SUPPORT & 7);
	pkt.feature_mask[F_DIAG_SOCKETS_ENABLED / 8] |=
		BIT(F_DIAG_SOCKETS_ENABLED & 7);
	pkt.feature_mask[F_DIAG_MULTI_SIM_SUPPORT / 8] |=
		BIT(F_DIAG_MULTI_SIM_SUPPORT & 7);

	ret = kernel_sendmsg(sink->sock, &msg, &iv, 1, sizeof(pkt));
	if (ret < 0)
		pr_err("diag_qrtr_sink: feature mask reply to %u:%u inst=%u failed: %d\n",
		       sq->sq_node, sq->sq_port, sink->instance, ret);
	else
		pr_info("diag_qrtr_sink: sent feature mask reply to %u:%u inst=%u\n",
			sq->sq_node, sq->sq_port, sink->instance);
}

static void diag_sink_log_data(const u8 *buf, int len)
{
	static u32 data_cnt;
	char txt[96];
	int i, pos = 0, run = 0;

	for (i = 0; i < len && pos < (int)sizeof(txt) - 2; i++) {
		u8 c = buf[i];

		if (c >= 0x20 && c < 0x7f) {
			txt[pos++] = (char)c;
			run++;
		} else {
			if (run >= 4)
				txt[pos++] = ' ';
			else
				pos -= run;
			run = 0;
		}
	}
	if (run < 4)
		pos -= run;
	if (pos > 0 && txt[pos - 1] == ' ')
		pos--;
	txt[pos] = '\0';

	if (data_cnt < 256)
		pr_info("diag_qrtr_sink: DATA[%u] len=%d txt=\"%s\" data=%*ph\n",
			data_cnt, len, txt, min(len, 128), buf);
	else
		pr_info_ratelimited("diag_qrtr_sink: DATA[%u] len=%d txt=\"%s\" data=%*ph\n",
				    data_cnt, len, txt, min(len, 128), buf);
	data_cnt++;
}

static void diag_sink_drain(struct work_struct *work)
{
	struct diag_sink *sink = container_of(work, struct diag_sink, work);
	struct sockaddr_qrtr sq;
	struct msghdr msg = {
		.msg_name = &sq,
		.msg_namelen = sizeof(sq),
		.msg_flags = MSG_DONTWAIT,
	};
	struct kvec iv;
	int ret;

	mutex_lock(&diag_sink_buf_lock);
	do {
		iv.iov_base = diag_sink_buf;
		iv.iov_len = DIAG_SINK_BUF_SIZE;
		msg.msg_namelen = sizeof(sq);
		ret = kernel_recvmsg(sink->sock, &msg, &iv, 1, iv.iov_len,
				     MSG_DONTWAIT);
		if (ret > 0 && sq.sq_port != QRTR_PORT_CTRL) {
			u32 ctrl_id = ret >= sizeof(__le32) ?
				      le32_to_cpup((__le32 *)diag_sink_buf) : 0;

			if ((sink->instance % 64) == INST_ID_CNTL && ctrl_id != 1)
				pr_info("diag_qrtr_sink: %u:%u inst=%u len=%d data=%*ph\n",
					sq.sq_node, sq.sq_port, sink->instance,
					ret, min(ret, 48), diag_sink_buf);
			else if (sink->instance == MODEM_INST_BASE + INST_ID_DATA)
				diag_sink_log_data(diag_sink_buf, ret);
			else
				pr_info_ratelimited("diag_qrtr_sink: %u:%u inst=%u len=%d data=%*ph\n",
						    sq.sq_node, sq.sq_port,
						    sink->instance, ret,
						    min(ret, 48), diag_sink_buf);
			if (ret >= sizeof(__le32) &&
			    (sink->instance % 64) == INST_ID_CNTL &&
			    ctrl_id == DIAG_CTRL_MSG_FEATURE)
				diag_sink_reply_feature_mask(sink, &sq);
			if (ret >= sizeof(__le32) &&
			    sink->instance == MODEM_INST_BASE + INST_ID_CNTL &&
			    ctrl_id == DIAG_CTRL_MSG_TIME_SYNC)
				diag_sink_send_ds_f3_mask(sink, &sq);
		} else if (ret == -ENETRESET) {
			int ann_ret = diag_sink_announce(sink);

			if (ann_ret < 0)
				pr_err("diag_qrtr_sink: re-announce instance %u failed: %d\n",
				       sink->instance, ann_ret);
		}
	} while (ret > 0 || ret == -ENETRESET);
	mutex_unlock(&diag_sink_buf_lock);
}

static void diag_sink_data_ready(struct sock *sk)
{
	struct diag_sink *sink;
	unsigned long flags;

	read_lock_irqsave(&sk->sk_callback_lock, flags);
	sink = sk->sk_user_data;
	if (sink)
		queue_work(diag_sink_wq, &sink->work);
	read_unlock_irqrestore(&sk->sk_callback_lock, flags);
}

static int diag_sink_open(struct diag_sink *sink)
{
	struct sockaddr_qrtr sq = { .sq_family = AF_QIPCRTR };
	unsigned long flags;
	int ret;

	ret = sock_create_kern(&init_net, AF_QIPCRTR, SOCK_DGRAM, PF_QIPCRTR,
			       &sink->sock);
	if (ret)
		return ret;

	/* Query our local node ID; qrtr_bind() rejects sq_node = 0 */
	ret = kernel_getsockname(sink->sock, (struct sockaddr *)&sq);
	if (ret < 0)
		goto release;
	sq.sq_port = 0;
	ret = kernel_bind(sink->sock, (struct sockaddr_unsized *)&sq, sizeof(sq));
	if (ret)
		goto release;

	INIT_WORK(&sink->work, diag_sink_drain);
	write_lock_irqsave(&sink->sock->sk->sk_callback_lock, flags);
	sink->sock->sk->sk_user_data = sink;
	sink->sock->sk->sk_data_ready = diag_sink_data_ready;
	sink->sock->sk->sk_error_report = diag_sink_data_ready;
	write_unlock_irqrestore(&sink->sock->sk->sk_callback_lock, flags);

	ret = diag_sink_announce(sink);
	if (ret < 0)
		goto release;

	return 0;

release:
	sock_release(sink->sock);
	sink->sock = NULL;
	return ret;
}

static void diag_sink_close_all(void)
{
	int i;
	unsigned long flags;

	for (i = 0; i < ARRAY_SIZE(diag_sinks); i++) {
		struct socket *sock = diag_sinks[i].sock;

		if (!sock)
			continue;
		write_lock_irqsave(&sock->sk->sk_callback_lock, flags);
		sock->sk->sk_user_data = NULL;
		write_unlock_irqrestore(&sock->sk->sk_callback_lock, flags);
		cancel_work_sync(&diag_sinks[i].work);
		sock_release(sock);
		diag_sinks[i].sock = NULL;
	}
}

static bool diag_sink_enabled = true;

static int diag_sink_set_enabled(const char *val, const struct kernel_param *kp)
{
	bool enable;
	int i, ret;

	ret = kstrtobool(val, &enable);
	if (ret)
		return ret;

	if (enable == diag_sink_enabled)
		return 0;

	diag_sink_enabled = enable;
	if (!enable) {
		diag_sink_close_all();
		pr_info("diag_qrtr_sink: disabled\n");
		return 0;
	}

	for (i = 0; i < ARRAY_SIZE(diag_sinks); i++) {
		ret = diag_sink_open(&diag_sinks[i]);
		if (ret)
			pr_err("diag_qrtr_sink: instance %u: %d\n",
			       diag_sinks[i].instance, ret);
	}
	pr_info("diag_qrtr_sink: enabled\n");
	return 0;
}

static const struct kernel_param_ops diag_sink_enabled_ops = {
	.set = diag_sink_set_enabled,
	.get = param_get_bool,
};
module_param_cb(enabled, &diag_sink_enabled_ops, &diag_sink_enabled, 0644);

static int __init diag_sink_init(void)
{
	int i, ret, opened = 0;

	diag_sink_buf = kmalloc(DIAG_SINK_BUF_SIZE, GFP_KERNEL);
	if (!diag_sink_buf)
		return -ENOMEM;

	diag_sink_wq = alloc_workqueue("diag_qrtr_sink", WQ_UNBOUND, 1);
	if (!diag_sink_wq) {
		kfree(diag_sink_buf);
		return -ENOMEM;
	}

	for (i = 0; i < ARRAY_SIZE(diag_sinks); i++) {
		diag_sinks[i].instance = diag_sink_instances[i];
		ret = diag_sink_open(&diag_sinks[i]);
		if (ret)
			pr_err("diag_qrtr_sink: instance %u: %d\n",
			       diag_sinks[i].instance, ret);
		else
			opened++;
	}

	if (!opened) {
		pr_err("diag_qrtr_sink: failed to open any diag channels\n");
		return 0;
	}

	pr_info("diag_qrtr_sink: draining %d remote diag channels\n", opened);
	return 0;
}
/* After QRTR and its name service */
late_initcall(diag_sink_init);

static void __exit diag_sink_exit(void)
{
	diag_sink_close_all();
	destroy_workqueue(diag_sink_wq);
	kfree(diag_sink_buf);
}
module_exit(diag_sink_exit);

MODULE_DESCRIPTION("Drain the Qualcomm diag QRTR channels");
MODULE_LICENSE("GPL");
