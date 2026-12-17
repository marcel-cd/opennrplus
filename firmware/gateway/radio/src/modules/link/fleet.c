// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fleet.c — the fleet table (EUI-64 ↔ hardware model ↔ Long RD ID),
 * filled by the host's `F` frames, and the node identity on top of it:
 * fleet entry, else the pseudo EUI-64 (doc/gateway/host-link.org).
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <onrp/id.h>

#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define FLEET_HW_MODEL     0x01U
#define FLEET_SYNC_REQUEST 0x02U
#define FLEET_REMOVE       0x03U
#define FLEET_HW_MODEL_LEN (1U + LINK_EUI64_LEN + 1U + 4U)
#define FLEET_REMOVE_LEN   (1U + LINK_EUI64_LEN)

BUILD_ASSERT(LINK_EUI64_LEN == ONRP_ID_EUI64_LEN, "one EUI-64 length");

struct fleet_entry {
	uint8_t eui64[LINK_EUI64_LEN];
	uint8_t hw_model;
	uint32_t long_rd_id;
	bool used;
};
static K_MUTEX_DEFINE(fleet_mutex);
static struct fleet_entry fleet[CONFIG_ONRP_RADIO_FLEET_SIZE];

/* ---- Table ---------------------------------------------------------------------- */

static struct fleet_entry *fleet_find(const uint8_t eui64[LINK_EUI64_LEN])
{
	for (size_t i = 0; i < ARRAY_SIZE(fleet); i++) {
		if (fleet[i].used && memcmp(fleet[i].eui64, eui64, LINK_EUI64_LEN) == 0) {
			return &fleet[i];
		}
	}
	return NULL;
}

static void fleet_upsert(const uint8_t eui64[LINK_EUI64_LEN], uint8_t hw_model,
			 uint32_t long_rd_id)
{
	k_mutex_lock(&fleet_mutex, K_FOREVER);
	struct fleet_entry *e = fleet_find(eui64);

	if (e == NULL) {
		for (size_t i = 0; i < ARRAY_SIZE(fleet); i++) {
			if (!fleet[i].used) {
				e = &fleet[i];
				break;
			}
		}
	}
	if (e == NULL) {
		LOG_WRN("fleet table full (%d)", CONFIG_ONRP_RADIO_FLEET_SIZE);
	} else {
		memcpy(e->eui64, eui64, LINK_EUI64_LEN);
		e->hw_model = hw_model;
		e->long_rd_id = long_rd_id;
		e->used = true;
	}
	k_mutex_unlock(&fleet_mutex);
}

static void fleet_remove(const uint8_t eui64[LINK_EUI64_LEN])
{
	k_mutex_lock(&fleet_mutex, K_FOREVER);
	struct fleet_entry *e = fleet_find(eui64);

	if (e != NULL) {
		e->used = false;
	}
	k_mutex_unlock(&fleet_mutex);
}

/* ---- `F` frames (link work queue) ------------------------------------------------ */

void link_fleet_on_frame(const uint8_t *p, size_t len)
{
	if (len < 1) {
		return;
	}
	switch (p[0]) {
	case FLEET_HW_MODEL:
		if (len >= FLEET_HW_MODEL_LEN) {
			fleet_upsert(&p[1], p[1 + LINK_EUI64_LEN],
				     sys_get_le32(&p[2 + LINK_EUI64_LEN]));
		}
		break;
	case FLEET_REMOVE:
		if (len >= FLEET_REMOVE_LEN) {
			fleet_remove(&p[1]);
		}
		break;
	default:
		LOG_WRN("unexpected fleet sub-type 0x%02x", p[0]);
		break;
	}
}

/* ---- API ------------------------------------------------------------------------ */

size_t link_fleet_count(void)
{
	size_t n = 0;

	k_mutex_lock(&fleet_mutex, K_FOREVER);
	for (size_t i = 0; i < ARRAY_SIZE(fleet); i++) {
		n += fleet[i].used ? 1U : 0U;
	}
	k_mutex_unlock(&fleet_mutex);
	return n;
}

bool link_fleet_eui_for(uint32_t long_rd_id, uint8_t eui64[LINK_EUI64_LEN])
{
	bool found = false;

	k_mutex_lock(&fleet_mutex, K_FOREVER);
	for (size_t i = 0; i < ARRAY_SIZE(fleet); i++) {
		if (fleet[i].used && fleet[i].long_rd_id == long_rd_id) {
			memcpy(eui64, fleet[i].eui64, LINK_EUI64_LEN);
			found = true;
			break;
		}
	}
	k_mutex_unlock(&fleet_mutex);
	return found;
}

void link_fleet_foreach(bool (*visit)(const uint8_t eui64[LINK_EUI64_LEN],
				      uint8_t hw_model, uint32_t long_rd_id,
				      void *user),
			void *user)
{
	k_mutex_lock(&fleet_mutex, K_FOREVER);
	for (size_t i = 0; i < ARRAY_SIZE(fleet); i++) {
		if (fleet[i].used &&
		    !visit(fleet[i].eui64, fleet[i].hw_model, fleet[i].long_rd_id, user)) {
			break;
		}
	}
	k_mutex_unlock(&fleet_mutex);
}

static bool long_id_in_fleet(const uint8_t eui64[LINK_EUI64_LEN], uint32_t *long_rd_id)
{
	bool found = false;

	k_mutex_lock(&fleet_mutex, K_FOREVER);
	const struct fleet_entry *e = fleet_find(eui64);

	if (e != NULL) {
		*long_rd_id = e->long_rd_id;
		found = true;
	}
	k_mutex_unlock(&fleet_mutex);
	return found;
}

void link_eui_of(uint32_t long_rd_id, uint8_t eui64[LINK_EUI64_LEN])
{
	if (!link_fleet_eui_for(long_rd_id, eui64)) {
		onrp_id_pseudo_eui(long_rd_id, eui64);
	}
}

bool link_long_id_of(const uint8_t eui64[LINK_EUI64_LEN], uint32_t *long_rd_id)
{
	return onrp_id_pseudo_long_id(eui64, long_rd_id) || long_id_in_fleet(eui64, long_rd_id);
}
