// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: the API of its configuration data (CDD) and of the update
 * (<onrp/node.h>; doc/node/guide.org; doc/stack/cdd.org, update.org).
 * Callable from any thread: each takes the environment's lock, then
 * runs what became due (node_svc.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/sink.h>

#include "node_priv.h"

_Static_assert(ONRP_SINK_CONFIG_DATA_LEN_MAX == UINT8_MAX &&
	       ONRP_SINK_CONFIG_DATA_TOTAL_MAX == ONRP_CDD_DATA_MAX &&
	       ONRP_SINK_CONFIG_DATA_ITEMS_MAX == ONRP_CDD_ITEMS_MAX &&
	       ONRP_SINK_JOIN_UNTIL_CLOSED == ONRP_MAC_JOIN_UNTIL_CLOSED, "one limit each");

static bool sink(const struct onrp_node *n)
{
	return n->cfg.role == ONRP_NODE_ROLE_SINK;
}

int onrp_sink_config_data_set(struct onrp_node *n, uint16_t ep, const void *data, size_t len)
{
	int err;

	if (n == NULL || !n->attached || !sink(n)) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_cdd_set(&n->cdd, ep, data, len);
	node_wake(n);
	node_unlock(n);
	return err;
}

int onrp_node_cdd_seq_set(struct onrp_node *n, uint8_t seq)
{
	if (n == NULL || !n->attached || !sink(n)) {
		return -EINVAL;
	}
	node_lock(n);
	onrp_cdd_seq_set(&n->cdd, seq);
	node_wake(n);
	node_unlock(n);
	return 0;
}

int onrp_node_config_data_get(struct onrp_node *n, uint16_t ep, void *buf, size_t cap, uint8_t *seq)
{
	const uint8_t *p;
	size_t len;
	int r;

	if (n == NULL || !n->attached || (buf == NULL && cap != 0)) {
		return -EINVAL;
	}
	node_lock(n);
	p = onrp_cdc_item_get(&n->cdd.cdc, ep, &len);
	if (seq != NULL) {
		*seq = n->cdd.cdc.valid ? n->cdd.cdc.seq : ONRP_CDD_SEQ_NONE;
	}
	r = p == NULL ? -ENOENT : (len > cap ? -ENOBUFS : (int)len);
	if (r > 0) {
		memcpy(buf, p, len);
	}
	node_unlock(n);
	return r;
}

int onrp_sink_update_control(struct onrp_node *n, const struct onrp_ota_ctl *ctl)
{
	uint8_t buf[ONRP_OTA_CTL_MAX];
	uint32_t total;
	int len, err;

	if (ctl == NULL || n == NULL || !n->attached || !sink(n)) {
		return -EINVAL;
	}
	/* TS 103 874-4 Annex A: the OTA Control Element, the data item of
	 * endpoint 0x8007. */
	len = onrp_ota_ctl_encode(ctl, buf, sizeof(buf));
	if (len < 0) {
		return len;
	}
	/* The file it names is the sink's to give: in its store, the OTA
	 * file header with a UUID in front of the image (4.2). */
	total = ONRP_OTA_FILE_HDR_UUID + ctl->image_len;
	if (ctl->action != ONRP_OTA_ACTION_NONE) {
		node_lock(n);
		err = onrp_ota_holds(&n->ota, total);
		node_unlock(n);
		if (err < 0) {
			return err;
		}
	}
	err = onrp_sink_config_data_set(n, ONRP_CVG_EP_OTA, buf, (size_t)len);
	if (err != 0 || ctl->action == ONRP_OTA_ACTION_NONE) {
		return err;
	}
	/* After the control (a new one drops a file whose check still runs):
	 * read through the store and checked, then offered — unless it is
	 * held and checked already. */
	node_lock(n);
	if (onrp_ota_holds(&n->ota, total) == 0) {
		err = onrp_ota_hold(&n->ota, total, node_ms(n));
		node_wake(n);
	}
	node_unlock(n);
	return err;
}

int onrp_node_update_store(struct onrp_node *n, const struct onrp_ota_store *s)
{
	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	node_lock(n);
	onrp_ota_store_set(&n->ota, s);
	node_wake(n);
	node_unlock(n);
	return 0;
}

int onrp_node_update_hold(struct onrp_node *n, uint32_t total)
{
	int err;

	if (n == NULL || !n->attached) {
		return -EINVAL;
	}
	node_lock(n);
	err = onrp_ota_hold(&n->ota, total, node_ms(n));
	node_wake(n);
	node_unlock(n);
	return err;
}

void onrp_node_update_read_done(struct onrp_node *n, int result)
{
	if (n == NULL || !n->attached) {
		return;
	}
	node_lock(n);
	onrp_ota_read_done(&n->ota, result, node_ms(n));
	node_wake(n);
	node_unlock(n);
}

int onrp_node_update_status(struct onrp_node *n, struct onrp_ota_status *st)
{
	if (n == NULL || !n->attached || st == NULL) {
		return -EINVAL;
	}
	node_lock(n);
	onrp_ota_status(&n->ota, st);
	node_unlock(n);
	return 0;
}
