// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Pseudo EUI-64 of a Long RD ID (<onrp/id.h>).
 */

#include <string.h>

#include <onrp/id.h>

const uint8_t onrp_id_pseudo_prefix[4] = {0x02, 0x4F, 0x4E, 0x52};

void onrp_id_pseudo_eui(uint32_t long_id, uint8_t eui[ONRP_ID_EUI64_LEN])
{
	memcpy(eui, onrp_id_pseudo_prefix, sizeof(onrp_id_pseudo_prefix));
	eui[4] = (uint8_t)(long_id >> 24);
	eui[5] = (uint8_t)(long_id >> 16);
	eui[6] = (uint8_t)(long_id >> 8);
	eui[7] = (uint8_t)long_id;
}

bool onrp_id_pseudo_long_id(const uint8_t eui[ONRP_ID_EUI64_LEN], uint32_t *long_id)
{
	uint32_t v;

	if (memcmp(eui, onrp_id_pseudo_prefix, sizeof(onrp_id_pseudo_prefix)) != 0) {
		return false;
	}
	v = ((uint32_t)eui[4] << 24) | ((uint32_t)eui[5] << 16) | ((uint32_t)eui[6] << 8) | eui[7];
	/* TS 103 636-4 Table 4.2.3.2-1: 0 is reserved, 0xFFFFFFFE / 0xFFFFFFFF
	 * are the backend and broadcast addresses. */
	if (v == 0x00000000U || v >= 0xFFFFFFFEU) {
		return false;
	}
	*long_id = v;
	return true;
}
