// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The radio's diagnostics (plan 6.2, doc/stack/diagnostics.org): for the
 * host's `?D` a round — one onrp.diag.Report per section, each in its
 * own `!D` (link/diag.c): mac (with Key Index, MCS, TX power), fmap,
 * mac_stats, data, net, system, then one child per child. Without a
 * running FT only system. On the link work queue: the buffers are its.
 */

#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_encode.h>

#include <onrp/diag_pb.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

#ifndef ONRP_RADIO_FW_VERSION
#define ONRP_RADIO_FW_VERSION "unknown"
#endif

/* The link work queue's: the Report (its sections by callback, all
 * NULL between sends) and the octets of one section. */
static onrp_diag_Report rep;
static struct onrp_diag_sec sec;
static uint8_t buf[512];

/* One section as one `!D`: cb is its field in rep. Every Report of the
 * radio is full (totals). */
static void send(uint32_t seq, pb_callback_t *cb, const pb_msgdesc_t *fields, const void *msg)
{
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));

	rep.seq = seq;
	rep.full = true;
	sec = (struct onrp_diag_sec){fields, msg};
	onrp_diag_sec_set(cb, &sec);
	if (!pb_encode(&out, onrp_diag_Report_fields, &rep) ||
	    link_diag_send(seq, buf, out.bytes_written) != 0) {
		LOG_WRN("diagnostics: a section of round %u not sent", seq);
	}
	onrp_diag_sec_set(cb, NULL);
}

static void system_of(onrp_diag_System *o)
{
	static uint32_t cause;
	static bool cause_read;

	if (!cause_read) {
		cause_read = true;
		(void)hwinfo_get_reset_cause(&cause);
	}
	o->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	strncpy(o->firmware, ONRP_RADIO_FW_VERSION, sizeof(o->firmware) - 1);
	(void)link_modem_fw_version(o->modem_firmware, sizeof(o->modem_firmware));
	o->reset_cause = cause;
}

static void mac_of(uint32_t seq, const struct onrp_mac_status *st)
{
	static onrp_diag_MacState m;
	struct onrp_mac *mac = gw_mac_lock();
	int ki = mac != NULL ? onrp_mac_keys_index(mac) : -1;
	int32_t tx_power = 0;

	if (mac != NULL) {
		gw_mac_unlock();
	}
	memset(&m, 0, sizeof(m));
	onrp_diag_mac_state(&m, st);
	m.key_index = ki >= 0 ? (uint32_t)ki : 0U;
	(void)gw_mac_cfg_key_get("radio.tx_power_dbm", &tx_power);
	m.tx_power_dbm = tx_power;
	send(seq, &rep.mac, onrp_diag_MacState_fields, &m);
}

static void on_query(uint32_t seq)
{
	static struct onrp_mac_status st;
	static struct onrp_mac_child_info ci;
	static struct onrp_net_stats ns;
	static union {
		onrp_diag_FrameMap fmap;
		onrp_diag_MacStats ms;
		onrp_diag_DataStats ds;
		onrp_diag_NetStats ns;
		onrp_diag_System sys;
		onrp_diag_Child child;
	} u;
	unsigned int n = 0;

	if (gw_mac_running() && gw_mac_status(&st) == 0) {
		mac_of(seq, &st);
		memset(&u, 0, sizeof(u));
		onrp_diag_fmap(&u.fmap, &st.fmap);
		send(seq, &rep.fmap, onrp_diag_FrameMap_fields, &u.fmap);
		memset(&u, 0, sizeof(u));
		onrp_diag_mac_stats(&u.ms, &st.stats);
		send(seq, &rep.mac_stats, onrp_diag_MacStats_fields, &u.ms);
		memset(&u, 0, sizeof(u));
		onrp_diag_data_stats(&u.ds, &st.stats.data);
		send(seq, &rep.data, onrp_diag_DataStats_fields, &u.ds);
		gw_data_stats(&ns);
		memset(&u, 0, sizeof(u));
		onrp_diag_net_stats(&u.ns, &ns);
		send(seq, &rep.net, onrp_diag_NetStats_fields, &u.ns);
	}
	memset(&u, 0, sizeof(u));
	system_of(&u.sys);
	send(seq, &rep.system, onrp_diag_System_fields, &u.sys);
	for (unsigned int i = 0; gw_mac_child_get(i, &ci) == 0; i++, n++) {
		memset(&u, 0, sizeof(u));
		onrp_diag_child(&u.child, &ci);
		send(seq, &rep.child, onrp_diag_Child_fields, &u.child);
	}
	LOG_DBG("diagnostics round %u: %u child(ren)", seq, n);
}

void gw_diag_init(void)
{
	link_diag_set(on_query);
}
