// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node: the network's settings by configuration data (rule
 * C1; doc/stack/cdd.org). The sink shares the settings it runs as an item
 * of its CDD content (ONRP_CVG_EP_CFG, MacConfig of
 * proto/mac-config_001.proto): the fields in which they differ from its
 * build's values (onrp_mac_cfg_diff_pb(); all of them would not fit an
 * item), the channel left out. A node puts them on top of its own build's
 * values, so the network's firmware is built with one settings file (the
 * cloud flags different ones). Every parent passes the content on to its
 * children, a child that comes later or comes back gets it too (cdd.c). A
 * node takes them on top of its build's values — the channel stays its
 * app's or its parent's — runs them and keeps them (onrp_node_settings_set():
 * node_kept()). In the node's thread (onrp_node_evt_run()), outside the
 * MAC's indication. A version it runs already changes nothing (no flash
 * written); a version it refused is not tried again; version 0 always.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/sink.h>

#include "node_priv.h"

#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
#include <onrp/mac/config_pb.h>

/* One for both: the sink shares, a member takes (never both on one node). */
static onrp_cfg_MacConfig pb;

int onrp_sink_settings_share(struct onrp_node *n, const struct onrp_mac_cfg *cfg)
{
	/* Not on the caller's stack (a gateway's radio calls from a thread of
	 * 2 KiB); one caller at a time. */
	static uint8_t buf[ONRP_SINK_CONFIG_DATA_LEN_MAX];
	static struct onrp_mac_cfg base;
	const uint8_t *cur;
	int err;
	size_t cur_len = 0;
	bool same;
	int len;

	if (n == NULL || cfg == NULL || !n->attached || n->cfg.role != ONRP_NODE_ROLE_SINK) {
		return -EINVAL;
	}
	onrp_mac_cfg_defaults(&base);
	base.radio.channel = cfg->radio.channel; /* each node's own */
	onrp_mac_cfg_diff_pb(cfg, &base, &pb);
	len = onrp_mac_cfg_pb_encode(&pb, buf, sizeof(buf));
	if (len < 0) {
		return -EMSGSIZE;
	}
	node_lock(n);
	cur = onrp_cdc_item_get(&n->cdd.cdc, ONRP_CVG_EP_CFG, &cur_len);
	same = cur != NULL && cur_len == (size_t)len && memcmp(cur, buf, (size_t)len) == 0;
	node_unlock(n);
	if (same) {
		return 0;
	}
	err = onrp_sink_config_data_set(n, ONRP_CVG_EP_CFG, buf, (size_t)len);
	return err < 0 ? err : 1;
}

int node_cfg_take(struct onrp_node *n, const uint8_t *data, size_t len, const char **why)
{
	static struct onrp_mac_cfg c; /* the node's thread only; its stack keeps them */
	int err;

	*why = NULL;
	if (data == NULL || len == 0U || n->cfg.role == ONRP_NODE_ROLE_SINK) {
		return 0; /* gone: the settings stay as they are */
	}
	err = onrp_mac_cfg_pb_decode(data, len, &pb);
	onrp_mac_cfg_defaults(&c);
	pb.radio.has_channel = false; /* the app's or the parent's */
	if (err == 0) {
		err = onrp_mac_cfg_from_pb(&c, &pb);
	}
	if (err < 0) {
		*why = "they do not decode";
		n->cfg_refused = pb.version;
		return -EINVAL;
	}
	if (c.version != 0U && (c.version == n->settings.version || c.version == n->cfg_refused)) {
		return 0; /* running already, or refused before */
	}
	err = onrp_node_settings_set(n, &c, why);
	if (err != 0) {
		n->cfg_refused = c.version;
		return err;
	}
	return 1;
}

#else

int onrp_sink_settings_share(struct onrp_node *n, const struct onrp_mac_cfg *cfg)
{
	(void)n;
	(void)cfg;
	return -ENOTSUP;
}

int node_cfg_take(struct onrp_node *n, const uint8_t *data, size_t len, const char **why)
{
	(void)n;
	(void)data;
	(void)len;
	*why = NULL;
	return 0;
}

#endif
