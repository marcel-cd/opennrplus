// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The cloud's messages with random input, through the firmware's own
 * handlers: each decodes a DownlinkEnvelope with its callbacks and takes
 * what it holds — the network and its settings (net_config_mqtt.c with
 * net_config_take.c, net_config_owner.c, net_config_settings.c, and what
 * net_config_cfg.c makes of the stored settings for the radio), the join
 * commands and records (join_cmd.c), messages for nodes (mesh_down.c,
 * mesh_peer_down.c), the update's control (update_ctl.c), diagnostics
 * (gw_diag.c), the roster (device_roster_decode.c). What they hand on —
 * to the flash, the radio, the join server — is checked in cloud_world.c.
 *
 * The input: the gateway as the message finds it (1: bit 0 it follows
 * another's network, bits 1-2 its nodes, bit 3 it has no network yet),
 * the topic (1), the message. */

#include <stdlib.h>
#include <string.h>

#include "cloud_world.h"
#include "fuzz_common.h"
#include "modules/device_roster/device_roster_priv.h"
#include "modules/gw_diag/gw_diag.h"
#include "modules/join_server/join_priv.h"
#include "modules/mesh_relay/mesh_peer.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/net_config/net_config_priv.h"
#include "modules/update/update_priv.h"

void join_cmd_init(void);
void mesh_peer_down_subscribe(void);

static struct roster_blob s_blob;
static struct roster_decided_list s_dec;

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	net_config_mqtt_init();
	join_cmd_init();
	mesh_down_init();
	mesh_peer_down_subscribe();
	update_ctl_init();
	FUZZ_CHECK(gw_diag_init() == ESP_OK && net_config_cfg_init() == ESP_OK);
	FUZZ_CHECK(w_topics == 6U);
	return 0;
}

/* The roster: no more nodes than its tables hold, each with an ID and a
 * state the firmware knows. */
static void roster(const uint8_t *msg, size_t len)
{
	memset(&s_blob, 0xA5, sizeof(s_blob));
	memset(&s_dec, 0xA5, sizeof(s_dec));
	if (!roster_decode(msg, len, &s_blob, &s_dec)) {
		return;
	}
	FUZZ_CHECK(s_blob.hdr.magic == ROSTER_MAGIC && s_blob.hdr.version == ROSTER_VERSION);
	FUZZ_CHECK(s_blob.hdr.count <= DEVICE_ROSTER_MAX_ENTRIES);
	FUZZ_CHECK(s_dec.count <= DEVICE_ROSTER_DECIDED_MAX);
	for (unsigned int i = 0; i < s_blob.hdr.count; i++) {
		FUZZ_CHECK(s_blob.entries[i].long_rd_id <= 0xFFFFFFFDU);
	}
	for (unsigned int i = 0; i < s_dec.count; i++) {
		FUZZ_CHECK(s_dec.e[i].state <= DEVICE_ROSTER_BLOCKED && s_dec.e[i].has_fp <= 1U);
	}
}

/* Whatever the cloud's settings were: the network runs on a valid MAC
 * configuration, and the radio gets one (checked where it is sent). */
static void settings(void)
{
	struct onrp_mac_cfg c;
	const char *why = NULL;

	net_config_cfg(&c);
	FUZZ_CHECK(onrp_mac_cfg_validate(&c, &why) == 0);
	net_config_cfg_push();
}

/* What the handlers' files keep from the input before, as after a start:
 * the update's control as the empty flash gives it (none), no round of
 * diagnostics running (the cloud's "off": a DownlinkEnvelope with an
 * empty DiagCommand), an invalid configuration not said yet. */
static void as_started(void)
{
	static const uint8_t off[] = {0xD2, 0x01, 0x00};

	update_ctl_init();
	for (unsigned int i = 0; i < w_topics; i++) {
		if (strcmp(w_topic[i].suffix, "diag/cmd") == 0) {
			w_topic[i].handler(w_topic[i].suffix, strlen(w_topic[i].suffix), off, sizeof(off),
					   w_topic[i].user);
		}
	}
	net_config_cfg_changed();
	FUZZ_CHECK(w_topics == 6U && update_ctl_image() < 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	uint8_t how = fuzz_u8(&in);
	unsigned int topic = fuzz_u8(&in) % (w_topics + 1U);
	uint8_t *msg = fuzz_copy(in.p, in.left);

	as_started();
	w_start((how & 1U) != 0U ? NET_CONFIG_FOLLOWER : NET_CONFIG_OWNER, (how >> 1) & 3U,
		(how & 8U) == 0U);
	if (topic == w_topics) {
		roster(msg, in.left);
	} else {
		const struct w_topic *t = &w_topic[topic];

		t->handler(t->suffix, strlen(t->suffix), msg, in.left, t->user);
		/* Only the network's own topic changes the network. */
		FUZZ_CHECK(topic == 0U || (W.sets == 0U && W.adopts == 0U));
		settings();
	}
	free(msg);
	return 0;
}
