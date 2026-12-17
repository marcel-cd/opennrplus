// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The device's identity, what every build has (<onrp/node_id.h>): the
 * chip's EUI-64, the temporary Long RD ID. The key pair: node_id_key.c.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/crc.h>

#include <onrp/mac/hdr.h>
#include <onrp/node_id.h>

#include "node_zephyr_priv.h"

void onrp_node_id_eui64_str(const uint8_t eui64[ONRP_NODE_EUI64_LEN],
			    char out[ONRP_NODE_EUI64_STR_LEN])
{
	for (size_t i = 0; i < ONRP_NODE_EUI64_LEN; i++) {
		(void)snprintf(&out[2 * i], 3, "%02x", eui64[i]);
	}
}

void onrp_node_id_chip_eui64(uint8_t out[ONRP_NODE_EUI64_LEN])
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));

	memset(out, 0, ONRP_NODE_EUI64_LEN);
	if (n >= (ssize_t)ONRP_NODE_EUI64_LEN) {
		memcpy(out, id, ONRP_NODE_EUI64_LEN);
	} else if (n > 0) {
		memcpy(&out[ONRP_NODE_EUI64_LEN - (size_t)n], id, (size_t)n);
	}
	/* IEEE 802c SLAP: U/L = 1 (local), I/G = 0, AAI quadrant (Y = Z = 0). */
	out[0] = (uint8_t)((out[0] & 0xF0U) | 0x02U);
}

void onrp_node_id_eui64(uint8_t out[ONRP_NODE_EUI64_LEN])
{
	if (!node_id_rec_eui64(out)) {
		onrp_node_id_chip_eui64(out);
	}
}

uint32_t onrp_node_id_temp_long_id(void)
{
	uint8_t e[ONRP_NODE_EUI64_LEN];
	uint32_t v;

	onrp_node_id_eui64(e);
	v = crc32_ieee(e, sizeof(e));
	if (v < ONRP_NODE_TEMP_LONG_ID_MIN) {
		v += ONRP_NODE_TEMP_LONG_ID_MIN;
	}
	if (v >= ONRP_MAC_LONG_ID_BACKEND) {
		v -= 2U; /* 0xFFFFFFFE backend, 0xFFFFFFFF broadcast (4.2.3.2) */
	}
	return v;
}
