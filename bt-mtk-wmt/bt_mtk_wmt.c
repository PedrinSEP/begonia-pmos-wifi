// SPDX-License-Identifier: GPL-2.0-only
/*
 * Native Linux BlueZ HCI driver for MediaTek MT6785 (begonia) over WMT/STP.
 * Bridges hci_dev (H4 frames) <-> wmt_drv exported symbols.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/version.h>
#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci_core.h>

#include "h4_recv.h"

/* Exact definitions matching minorum/linux wmt_exp.h / stp_exp.h */
#define MTK_WMT_TYPE_BT     0
#define MTK_STP_BT_TASK     0
#define MTK_WCN_BOOL_TRUE   1
#define MTK_WCN_BOOL_FALSE  0

typedef void (*mtk_stp_event_cb_t)(void);

extern int mtk_wcn_wmt_func_on(int type);
extern int mtk_wcn_wmt_func_off(int type);
extern int mtk_wcn_stp_is_ready(void);
extern int mtk_wcn_stp_is_rxqueue_empty(unsigned char type);
extern int mtk_wcn_stp_send_data(const unsigned char *buf, unsigned int len,
				 unsigned char type);
extern int mtk_wcn_stp_receive_data(unsigned char *buf, unsigned int len,
				    unsigned char type);
extern int mtk_wcn_stp_register_event_cb(int type, mtk_stp_event_cb_t func);

#define BT_RX_BUF_SIZE 2048

struct bt_mtk_wmt_data {
	struct hci_dev *hdev;
	struct sk_buff *rx_skb;
	struct work_struct rx_work;
	struct mutex tx_lock;
	unsigned long flags;
#define BT_MTK_RUNNING 0
	u8 rx_buf[BT_RX_BUF_SIZE];
};

static struct bt_mtk_wmt_data *g_bt;

static const struct h4_recv_pkt mtk_wmt_recv_pkts[] = {
	{ H4_RECV_ACL,   .recv = hci_recv_frame },
	{ H4_RECV_SCO,   .recv = hci_recv_frame },
	{ H4_RECV_EVENT, .recv = hci_recv_frame },
};

static void bt_mtk_wmt_rx_work(struct work_struct *work)
{
	struct bt_mtk_wmt_data *data =
		container_of(work, struct bt_mtk_wmt_data, rx_work);
	int len;

	if (!test_bit(BT_MTK_RUNNING, &data->flags))
		return;

	while (!mtk_wcn_stp_is_rxqueue_empty(MTK_STP_BT_TASK)) {
		len = mtk_wcn_stp_receive_data(data->rx_buf, BT_RX_BUF_SIZE,
					       MTK_STP_BT_TASK);
		if (len <= 0)
			break;

		data->rx_skb = h4_recv_buf(data->hdev, data->rx_skb,
					   data->rx_buf, len,
					   mtk_wmt_recv_pkts,
					   ARRAY_SIZE(mtk_wmt_recv_pkts));
		if (IS_ERR(data->rx_skb)) {
			bt_dev_err(data->hdev, "h4_recv_buf failed: %ld",
				   PTR_ERR(data->rx_skb));
			data->rx_skb = NULL;
		} else {
			data->hdev->stat.byte_rx += len;
		}
	}
}

static void bt_mtk_wmt_event_cb(void)
{
	if (g_bt && test_bit(BT_MTK_RUNNING, &g_bt->flags))
		schedule_work(&g_bt->rx_work);
}

static int bt_mtk_wmt_open(struct hci_dev *hdev)
{
	struct bt_mtk_wmt_data *data = hci_get_drvdata(hdev);
	int retry = 0;

	bt_dev_info(hdev, "powering on MT6785 BT via wmt_drv");

	if (!mtk_wcn_wmt_func_on(MTK_WMT_TYPE_BT)) {
		bt_dev_err(hdev, "mtk_wcn_wmt_func_on(BT) failed");
		return -EIO;
	}

	while (!mtk_wcn_stp_is_ready() && retry++ < 30)
		msleep(50);

	if (!mtk_wcn_stp_is_ready()) {
		bt_dev_err(hdev, "STP not ready after BT power-on");
		mtk_wcn_wmt_func_off(MTK_WMT_TYPE_BT);
		return -ETIMEDOUT;
	}

	set_bit(BT_MTK_RUNNING, &data->flags);
	mtk_wcn_stp_register_event_cb(MTK_STP_BT_TASK, bt_mtk_wmt_event_cb);

	/* Drain any stale bytes */
	schedule_work(&data->rx_work);

	bt_dev_info(hdev, "MT6785 BT STP channel ready");
	return 0;
}

static int bt_mtk_wmt_close(struct hci_dev *hdev)
{
	struct bt_mtk_wmt_data *data = hci_get_drvdata(hdev);

	if (!test_and_clear_bit(BT_MTK_RUNNING, &data->flags))
		return 0;

	mtk_wcn_stp_register_event_cb(MTK_STP_BT_TASK, NULL);
	cancel_work_sync(&data->rx_work);

	kfree_skb(data->rx_skb);
	data->rx_skb = NULL;

	if (!mtk_wcn_wmt_func_off(MTK_WMT_TYPE_BT))
		bt_dev_warn(hdev, "mtk_wcn_wmt_func_off(BT) failed");

	return 0;
}

static int bt_mtk_wmt_flush(struct hci_dev *hdev)
{
	struct bt_mtk_wmt_data *data = hci_get_drvdata(hdev);

	cancel_work_sync(&data->rx_work);
	kfree_skb(data->rx_skb);
	data->rx_skb = NULL;
	return 0;
}

static int bt_mtk_wmt_send_frame(struct hci_dev *hdev, struct sk_buff *skb)
{
	struct bt_mtk_wmt_data *data = hci_get_drvdata(hdev);
	u8 pkt_type = hci_skb_pkt_type(skb);
	int sent, len;

	if (!test_bit(BT_MTK_RUNNING, &data->flags))
		return -ENODEV;

	/*
	 * MT6785 firmware rejects HCI_OP_READ_SYNC_TRAIN_PARAMS (0x0c77)
	 * with Unknown Command (0x01), which aborts hci_init3_req().
	 * Reply with a benign Command Complete so init finishes cleanly.
	 */
	if (pkt_type == HCI_COMMAND_PKT && skb->len >= 3) {
		u16 opcode = skb->data[0] | ((u16)skb->data[1] << 8);
		if (opcode == 0x0c77) {
			/* Read Sync Train Params RP: status(1)+interval(2)+timeout(4)+service_data(1) */
			static const u8 cc_0c77[] = {
				0x0e, 0x0b,
				0x01, 0x77, 0x0c,
				0x00,
				0x80, 0x00,
				0x00, 0x00, 0x00, 0x00,
				0x00,
			};
			struct sk_buff *ev = bt_skb_alloc(sizeof(cc_0c77), GFP_ATOMIC);
			if (ev) {
				hci_skb_pkt_type(ev) = HCI_EVENT_PKT;
				skb_put_data(ev, cc_0c77, sizeof(cc_0c77));
				hci_recv_frame(hdev, ev);
			}
			kfree_skb(skb);
			return 0;
		}
	}

	/* Prepend H4 packet indicator byte */
	memcpy(skb_push(skb, 1), &pkt_type, 1);
	len = skb->len;

	mutex_lock(&data->tx_lock);
	sent = mtk_wcn_stp_send_data(skb->data, len, MTK_STP_BT_TASK);
	mutex_unlock(&data->tx_lock);

	if (sent != len) {
		bt_dev_err(hdev, "STP send failed: %d/%d", sent, len);
		hdev->stat.err_tx++;
		kfree_skb(skb);
		return -EIO;
	}

	hdev->stat.byte_tx += len;
	if (pkt_type == HCI_COMMAND_PKT)
		hdev->stat.cmd_tx++;
	else if (pkt_type == HCI_ACLDATA_PKT)
		hdev->stat.acl_tx++;
	else if (pkt_type == HCI_SCODATA_PKT)
		hdev->stat.sco_tx++;

	kfree_skb(skb);
	return 0;
}

static int __init bt_mtk_wmt_init(void)
{
	struct bt_mtk_wmt_data *data;
	struct hci_dev *hdev;
	int err;

	data = kzalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	mutex_init(&data->tx_lock);
	INIT_WORK(&data->rx_work, bt_mtk_wmt_rx_work);

	hdev = hci_alloc_dev();
	if (!hdev) {
		kfree(data);
		return -ENOMEM;
	}

	data->hdev = hdev;
	hdev->bus = HCI_VIRTUAL;
	hci_set_drvdata(hdev, data);

	hdev->open  = bt_mtk_wmt_open;
	hdev->close = bt_mtk_wmt_close;
	hdev->flush = bt_mtk_wmt_flush;
	hdev->send  = bt_mtk_wmt_send_frame;

	g_bt = data;

	err = hci_register_dev(hdev);
	if (err < 0) {
		pr_err("bt_mtk_wmt: hci_register_dev failed: %d\n", err);
		g_bt = NULL;
		hci_free_dev(hdev);
		kfree(data);
		return err;
	}

	pr_info("bt_mtk_wmt: registered native BlueZ adapter %s\n", hdev->name);
	return 0;
}

static void __exit bt_mtk_wmt_exit(void)
{
	struct bt_mtk_wmt_data *data = g_bt;

	if (!data)
		return;

	hci_unregister_dev(data->hdev);
	hci_free_dev(data->hdev);
	g_bt = NULL;
	kfree(data);
}

module_init(bt_mtk_wmt_init);
module_exit(bt_mtk_wmt_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Native BlueZ HCI driver over MediaTek WMT/STP for MT6785 (begonia)");
MODULE_LICENSE("GPL");
MODULE_SOFTDEP("pre: mtk-vendor-btif wmt_drv");
