// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * device_roster — the gateway's copy of the cloud's node registry, the
 * retained `tb/<gw>/devices/roster` (DevicesRoster,
 * proto/cloud-downlink_001; doc/cloud/cojp.org). Two parts:
 *
 *   - the joined nodes: EUI-64, hardware model, Long RD ID (TS 103 636-4
 *     4.2.3.2). The radio's fleet table maps the Long RD ID to the EUI-64
 *     with them (slip_fleet, the change listener).
 *   - the nodes the cloud decided on (plan 3.4d1, doc/architecture.org J2):
 *     Known and approved ones with their key's fingerprint, blocked ones.
 *     The join server asks for them (device_roster_decision).
 *
 * Both in NVS, so they hold from boot on, before the broker is up; a
 * push replaces them whole. ROSTER_EVENT_CHANGED after each push.
 * EUI-64s MSB first, as in the topics. Both erased when the gateway's
 * cloud is forgotten (CLOUD_EVENT_FORGOTTEN).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Joined nodes one gateway tracks. The radio's twin is
 * ONRP_RADIO_FLEET_SIZE (radio/Kconfig, also 500): keep them in step. */
#define DEVICE_ROSTER_MAX_ENTRIES 500u
/* Nodes the cloud decided on, besides (the cloud sends at most this). */
#define DEVICE_ROSTER_DECIDED_MAX 64u
#define DEVICE_ROSTER_FP_LEN      16u

/* = onrp.cloud.DeviceRosterEntry.State */
typedef enum {
	DEVICE_ROSTER_JOINED = 0,
	DEVICE_ROSTER_KNOWN = 1,    /* admitted whenever joining is open */
	DEVICE_ROSTER_APPROVED = 2, /* approved by the operator (Remote) */
	DEVICE_ROSTER_BLOCKED = 3,  /* refused */
} device_roster_state_t;

/* The cloud's decision on a node that is not joined. */
typedef struct {
	uint8_t state; /* device_roster_state_t, not JOINED */
	bool has_fp;   /* Known, approved: the key the node must prove */
	uint8_t fp[DEVICE_ROSTER_FP_LEN]; /* SHA-256(x || y), the first 16 octets */
} device_roster_decision_t;

/* Load both parts from NVS; subscribe once enrolled. */
esp_err_t device_roster_init(void);

/* The cloud's decision on eui64, false if it has none. Any task. */
bool device_roster_decision(const uint8_t eui64[8], device_roster_decision_t *out);

/* Whether the cloud lists eui64 as joined. Any task. */
bool device_roster_joined(const uint8_t eui64[8]);

/* Every joined node (eui64, hw_model 0 = unknown, long_rd_id 0 = none),
 * until visit returns false. Any task. */
typedef bool (*device_roster_visit_fn)(const uint8_t eui64[8], uint8_t hw_model,
				       uint32_t long_rd_id, void *user);
void device_roster_iter(device_roster_visit_fn visitor, void *user);

/* Once per joined node a push adds, changes or drops (removed: its last
 * values). On the MQTT task, before the new roster replaces the old. */
typedef void (*device_roster_change_fn)(const uint8_t eui64[8], uint8_t hw_model,
					uint32_t long_rd_id, bool removed);

/* The single change listener (slip_fleet). NULL clears it. */
void device_roster_set_change_cb(device_roster_change_fn cb);

#ifdef __cplusplus
}
#endif
