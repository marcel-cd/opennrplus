// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * One Parameter Update from the join server to a member (plan 5.5,
 * 4.5d-3, 2.9; rules K2, C1): what join_update.c planned, protected with
 * the OSCORE context of the node's join (its record, join_osc.c), as a
 * `D` frame on the CoJP endpoint.
 *
 * Its Sender Sequence Number is this gateway's own (join_ssn.h): another
 * gateway may hold the same record, and a number must never be used
 * twice with one key (RFC 8613 7.2.1). The record with the next number
 * is stored before the update is sent (B.1: a context that went back
 * after a reset would repeat a nonce). Every JOIN_SSN_TELL_EVERY numbers
 * the cloud is told the record again, answer or not, so that the one it
 * hands on is never far behind. On the join task. Keys never logged.
 */

#include <string.h>

#include "esp_log.h"

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>

#include "join_priv.h"
#include "join_report.h"
#include "join_ssn.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_update";

#define D_HDR (1U + 8U + 2U) /* 'D', EUI-64, CVG endpoint */

static uint16_t s_mid;

bool join_update_send(const join_registry_entry_t *e, const struct onrp_member_plan *p,
		      const uint8_t cipher[16], const uint8_t integrity[16], const uint8_t *cfg,
		      size_t cfg_len, struct onrp_oscore_bind *bind)
{
	static uint8_t buf[D_HDR + ONRP_COJP_MSG_MAX];
	static struct onrp_oscore o;
	static struct onrp_cojp_update u;
	struct onrp_member_state st;
	uint64_t ssn;
	size_t n = 0;
	char s[17];
	int err;

	if (join_osc_take(e->long_rd_id, &o, &st) != ESP_OK) {
		return false;
	}
	ssn = join_ssn_now(o.ssn, join_block());
	o.ssn = ssn;
	memset(&u, 0, sizeof(u));
	u.key_index = p->key_index;
	u.seal = p->seal;
	u.has_keys = p->keys;
	if (p->keys) {
		memcpy(u.mac_cipher_key, cipher, 16);
		memcpy(u.mac_integrity_key, integrity, 16);
	}
	if (p->cfg) {
		u.mac_cfg_len = (uint16_t)cfg_len;
		memcpy(u.mac_cfg, cfg, cfg_len);
	}
	err = onrp_member_update_request(&o, &u, s_mid++, &buf[D_HDR], ONRP_COJP_MSG_MAX, &n, bind);
	memset(&u, 0, sizeof(u));
	o.ssn = join_ssn_after(ssn);
	if (err == 0) {
		err = join_osc_put(e->long_rd_id, &o, &st) == ESP_OK ? 0 : -1;
	}
	onrp_oscore_wipe(&o);
	if (err != 0) {
		return false;
	}
	buf[0] = 'D';
	memcpy(&buf[1], e->eui64, 8);
	buf[9] = (uint8_t)(ONRP_CVG_EP_COJP & 0xFFU);
	buf[10] = (uint8_t)(ONRP_CVG_EP_COJP >> 8);
	(void)slip_bridge_send(buf, D_HDR + n);
	memset(buf, 0, sizeof(buf));
	join_eui64_str(e->eui64, s);
	ESP_LOGI(TAG, "%s: %sKey Index %u, settings %s (%u B; it holds %u, seals %u)", s,
		 p->keys && p->seal ? "the pair and the switch to "
		 : p->keys	    ? "the pair under "
		 : p->seal	    ? "the switch to "
				    : "",
		 (unsigned)p->key_index, p->cfg ? "sent" : "as they are", (unsigned)n,
		 (unsigned)st.hold, (unsigned)st.seal);
	if (join_ssn_tell(join_ssn_after(ssn))) {
		join_report_node(JOIN_REPORT_SYNC, e); /* its numbers moved on */
	}
	return true;
}
