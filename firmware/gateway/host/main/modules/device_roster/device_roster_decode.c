// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A DevicesRoster push decoded (device_roster_priv.h). The entries are a
 * repeated submessage inside the envelope's oneof: nanopb zeroes the
 * variant when it picks it, so the entry callback is installed by the
 * envelope's submsg_callback hook (cloud-downlink_001.options), after
 * that, and gets the context through cb_payload.arg.
 */

#include <string.h>

#include "esp_log.h"

#include "cloud-downlink_001.pb.h"
#include "pb_decode.h"

#include "device_roster_priv.h"

static const char *TAG = "device_roster";

/* 0xFFFFFFFE is the backend, 0xFFFFFFFF broadcast (TS 103 636-4
 * table 4.2.3.2-1). */
#define LONG_RD_ID_MAX 0xFFFFFFFDu

struct ctx {
	struct roster_blob *next;
	struct roster_decided_list *dec;
	unsigned int over_joined, over_decided, bad;
};

static void take_decided(struct ctx *c, const onrp_cloud_DeviceRosterEntry *in)
{
	struct roster_decided *d;

	if (in->state > onrp_cloud_DeviceRosterEntry_State_STATE_BLOCKED) {
		c->bad++;
		return;
	}
	if (c->dec->count >= DEVICE_ROSTER_DECIDED_MAX) {
		c->over_decided++;
		return;
	}
	d = &c->dec->e[c->dec->count++];
	memcpy(d->eui64, in->eui64, 8);
	d->state = (uint8_t)in->state;
	d->has_fp = in->key_fp.size == DEVICE_ROSTER_FP_LEN;
	if (d->has_fp) {
		memcpy(d->fp, in->key_fp.bytes, DEVICE_ROSTER_FP_LEN);
	}
}

static void take_joined(struct ctx *c, const onrp_cloud_DeviceRosterEntry *in)
{
	struct roster_entry *e;

	if (c->next->hdr.count >= DEVICE_ROSTER_MAX_ENTRIES) {
		c->over_joined++;
		return;
	}
	e = &c->next->entries[c->next->hdr.count++];
	memcpy(e->eui64, in->eui64, 8);
	e->hw_model = (uint8_t)in->hw_model;
	e->long_rd_id = in->long_rd_id <= LONG_RD_ID_MAX ? in->long_rd_id : 0U;
}

static bool on_entry(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	onrp_cloud_DeviceRosterEntry in = onrp_cloud_DeviceRosterEntry_init_zero;
	struct ctx *c = *arg;

	(void)field;
	if (!pb_decode(stream, onrp_cloud_DeviceRosterEntry_fields, &in)) {
		ESP_LOGW(TAG, "an entry: %s", PB_GET_ERROR(stream));
		return false;
	}
	if (in.state == onrp_cloud_DeviceRosterEntry_State_STATE_JOINED) {
		take_joined(c, &in);
	} else {
		take_decided(c, &in);
	}
	return true;
}

static bool on_variant(pb_istream_t *s, const pb_field_t *field, void **arg)
{
	(void)s;
	if (field->tag == onrp_cloud_DownlinkEnvelope_devices_roster_tag) {
		onrp_cloud_DevicesRoster *dr = field->pData;

		dr->devices.funcs.decode = on_entry;
		dr->devices.arg = *arg;
	}
	return true;
}

bool roster_decode(const uint8_t *body, size_t len, struct roster_blob *next,
		   struct roster_decided_list *dec)
{
	onrp_cloud_DownlinkEnvelope env = onrp_cloud_DownlinkEnvelope_init_zero;
	struct ctx c = {.next = next, .dec = dec};
	pb_istream_t stream = pb_istream_from_buffer(body, len);
	const onrp_cloud_DevicesRoster *dr = &env.payload.devices_roster;

	memset(next, 0, sizeof(*next));
	memset(dec, 0, sizeof(*dec));
	next->hdr.magic = ROSTER_MAGIC;
	next->hdr.version = ROSTER_VERSION;
	env.cb_payload.funcs.decode = on_variant;
	env.cb_payload.arg = &c;
	if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, &env)) {
		ESP_LOGW(TAG, "not decoded: %s", PB_GET_ERROR(&stream));
		return false;
	}
	if (env.which_payload != onrp_cloud_DownlinkEnvelope_devices_roster_tag) {
		ESP_LOGW(TAG, "not a roster (variant %u)", (unsigned int)env.which_payload);
		return false;
	}
	if (c.over_joined != 0U || c.over_decided != 0U || c.bad != 0U) {
		ESP_LOGW(TAG, "%u joined and %u decided-on nodes over the limit, %u unknown states",
			 c.over_joined, c.over_decided, c.bad);
	}
	next->hdr.generated_at_unix_s =
		dr->has_generated_at && dr->generated_at.seconds > 0
			? (uint64_t)dr->generated_at.seconds
			: 0U;
	return true;
}
