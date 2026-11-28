// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file fleet_push.c
 * @brief Push the OpenNR+ network config (`!F`, 44 bytes) to the radio.
 *
 * Content (doc/gateway/host-link.md): Network ID, our own Long RD ID
 * (sink), the MAC security mode 1 keys, the channel. The cloud will hand
 * them out at enrolment (plan task 3.2); until then they come from NVS
 * (CFG_RADIO_NET), set by hand with the dev shell `radio-net`. The
 * enrolment's interim fleet values (PAN, fleet ID, 802.15.4 short
 * address, K1/K2) don't map onto them, so they are not used. Nothing
 * stored → an all-zero `!F`: the radio keeps its MAC down.
 *
 * Triggers: SLIP_EVENT_LINK_ALIVE (first answer of the radio after host
 * boot), SLIP_EVENT_FLEET_REQUESTED (`?F`: the radio rebooted),
 * FLEET_EVENT_UPDATED (cloud fleet change), and every set from the shell.
 * The radio applies `!F` idempotently.
 */

#include "fleet_push.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "fleet_push";

/* NVS layout of CFG_RADIO_NET: the `!F` body without the tag (42 B). */
#define NET_BLOB_LEN (4 + 4 + FLEET_PUSH_KEY_LEN + FLEET_PUSH_KEY_LEN + 2)

static void unpack(const uint8_t *b, fleet_push_net_t *n)
{
	n->network_id = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
	n->sink_long_rd_id = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24;
	memcpy(n->key_cipher, &b[8], FLEET_PUSH_KEY_LEN);
	memcpy(n->key_integrity, &b[24], FLEET_PUSH_KEY_LEN);
	n->channel = (uint16_t)(b[40] | b[41] << 8);
}

static void pack(const fleet_push_net_t *n, uint8_t *b)
{
	for (int i = 0; i < 4; i++) {
		b[i] = (uint8_t)(n->network_id >> (8 * i));
		b[4 + i] = (uint8_t)(n->sink_long_rd_id >> (8 * i));
	}
	memcpy(&b[8], n->key_cipher, FLEET_PUSH_KEY_LEN);
	memcpy(&b[24], n->key_integrity, FLEET_PUSH_KEY_LEN);
	b[40] = (uint8_t)(n->channel & 0xFFu);
	b[41] = (uint8_t)(n->channel >> 8);
}

bool fleet_push_net_get(fleet_push_net_t *out)
{
	uint8_t blob[NET_BLOB_LEN];
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	if (config_get_blob(CFG_RADIO_NET, blob, sizeof(blob), &len) != ESP_OK ||
	    len != NET_BLOB_LEN) {
		return false;
	}
	unpack(blob, out);
	return true;
}

static void push_current_state(void)
{
	fleet_push_net_t n;
	bool stored = fleet_push_net_get(&n);

	/* Never log the keys. */
	ESP_LOGI(TAG, "pushing network config to the radio: %s id=0x%08x "
	              "sink=0x%08x channel=%u",
	         stored ? "stored" : "none (all zero, MAC stays down)",
	         (unsigned)n.network_id, (unsigned)n.sink_long_rd_id,
	         (unsigned)n.channel);
	(void)slip_bridge_send_net_config(n.network_id, n.sink_long_rd_id,
	                                  n.key_cipher, n.key_integrity,
	                                  n.channel);
}

esp_err_t fleet_push_net_set(const fleet_push_net_t *net)
{
	esp_err_t err;

	if (net == NULL) {
		err = config_erase(CFG_RADIO_NET);
		if (err == ESP_ERR_NVS_NOT_FOUND) {
			err = ESP_OK;
		}
	} else {
		uint8_t blob[NET_BLOB_LEN];
		pack(net, blob);
		err = config_set_blob(CFG_RADIO_NET, blob, sizeof(blob));
	}
	if (err == ESP_OK) {
		push_current_state();
	}
	return err;
}

static void on_event(const TyBusEvent *e)
{
	(void)e;
	push_current_state();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, SLIP_EVENT_LINK_ALIVE,      NULL, on_event, NULL, NULL, false },
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_event, NULL, NULL, false },
	{ NULL, FLEET_EVENT_UPDATED,        NULL, on_event, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"fleet_push", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t fleet_push_init(void)
{
	tyBusSubscribe(&s_sub);
	ESP_LOGI(TAG, "armed (push on radio link up / ?F / fleet update)");
	return ESP_OK;
}
