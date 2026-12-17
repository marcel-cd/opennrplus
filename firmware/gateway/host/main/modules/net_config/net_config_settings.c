// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_settings.c
 * @brief The version of the network's settings (rule C2): what the nodes
 *        are sent by. A follower takes the owner's with its MacConfig; an
 *        owner counts it itself (doc/architecture.org J3) — the cloud's
 *        settings that differ from the stored ones, the version field
 *        aside, are the stored version + 1; the same ones change nothing.
 *        The MacConfig's octets stay as they came (fields this firmware
 *        does not know among them), only its field 1 is written anew.
 */

#include <stdlib.h>
#include <string.h>

#include "pb_decode.h"
#include "pb_encode.h"
#include "mac-config_001.pb.h"

#include "net_config.h"
#include "net_config_priv.h"

uint32_t net_config_mac_version(const net_config_mac_t *m)
{
	pb_istream_t s = pb_istream_from_buffer(m->pb, m->len);
	pb_wire_type_t wt;
	uint32_t tag, v;
	bool eof;

	while (pb_decode_tag(&s, &wt, &tag, &eof)) {
		if (tag == onrp_cfg_MacConfig_version_tag && wt == PB_WT_VARINT) {
			return pb_decode_varint32(&s, &v) ? v : 0U;
		}
		if (!pb_skip_field(&s, wt)) {
			break;
		}
	}
	return 0U;
}

/* The octets of pb without field 1 into out: their number, -1 if they do
 * not decode or fit. */
static int without_version(const uint8_t *pb, size_t len, uint8_t *out, size_t cap)
{
	pb_istream_t s = pb_istream_from_buffer(pb, len);
	size_t n = 0;

	while (s.bytes_left > 0) {
		size_t at = len - s.bytes_left, flen;
		pb_wire_type_t wt;
		uint32_t tag;
		bool eof;

		if (!pb_decode_tag(&s, &wt, &tag, &eof) || !pb_skip_field(&s, wt)) {
			return -1;
		}
		flen = (len - s.bytes_left) - at;
		if (tag == onrp_cfg_MacConfig_version_tag) {
			continue;
		}
		if (n + flen > cap) {
			return -1;
		}
		memcpy(&out[n], &pb[at], flen);
		n += flen;
	}
	return (int)n;
}

int net_config_settings_count(const net_config_mac_t *stored, net_config_mac_t *mac)
{
	uint8_t *was = malloc(2U * ONRP_MAC_CFG_PB_MAX); /* briefly: not a static */
	uint8_t *now = was + ONRP_MAC_CFG_PB_MAX;
	uint8_t head[8];
	pb_ostream_t o = pb_ostream_from_buffer(head, sizeof(head));
	int n_was, n_now, rc = -1;

	if (was == NULL) {
		return -1;
	}
	n_was = without_version(stored->pb, stored->len, was, ONRP_MAC_CFG_PB_MAX);
	n_now = without_version(mac->pb, mac->len, now, ONRP_MAC_CFG_PB_MAX);
	if (n_now >= 0 && n_was == n_now && memcmp(was, now, (size_t)n_now) == 0) {
		*mac = *stored;
		rc = 0;
	} else if (n_now >= 0 && pb_encode_tag(&o, PB_WT_VARINT, onrp_cfg_MacConfig_version_tag) &&
		   pb_encode_varint(&o, stored->version + 1U) &&
		   o.bytes_written + (size_t)n_now <= sizeof(mac->pb)) {
		mac->version = stored->version + 1U;
		memcpy(mac->pb, head, o.bytes_written);
		memcpy(&mac->pb[o.bytes_written], now, (size_t)n_now);
		mac->len = (uint16_t)(o.bytes_written + (size_t)n_now);
		rc = 1;
	}
	free(was);
	return rc;
}
