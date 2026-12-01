// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity — see identity.h. What every build has: the chip's EUI-64,
 * the hardware model, the temporary Long RD ID. The key pair and the
 * serial live in identity_key.c (with the flash store).
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/crc.h>

#include <onrp/mac/hdr.h>

#include "identity.h"

void identity_eui64_str(const uint8_t eui64[IDENTITY_EUI64_LEN], char out[IDENTITY_EUI64_STR_LEN])
{
	for (size_t i = 0; i < IDENTITY_EUI64_LEN; i++) {
		(void)snprintf(&out[2 * i], 3, "%02x", eui64[i]);
	}
}

bool identity_serial_valid(const char *s)
{
	static const char prefix[] = "DNR-";
	size_t n = strlen(s), p = sizeof(prefix) - 1U;

	if (n <= p || n > IDENTITY_SERIAL_MAX || strncmp(s, prefix, p) != 0) {
		return false;
	}
	for (size_t i = p; i < n; i++) {
		if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) {
			return false;
		}
	}
	return true;
}

void identity_chip_eui64(uint8_t out[IDENTITY_EUI64_LEN])
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));

	memset(out, 0, IDENTITY_EUI64_LEN);
	if (n >= (ssize_t)IDENTITY_EUI64_LEN) {
		memcpy(out, id, IDENTITY_EUI64_LEN);
	} else if (n > 0) {
		memcpy(&out[IDENTITY_EUI64_LEN - (size_t)n], id, (size_t)n);
	}
	/* IEEE 802c SLAP: U/L = 1 (local), I/G = 0, AAI quadrant (Y = Z = 0). */
	out[0] = (uint8_t)((out[0] & 0xF0U) | 0x02U);
}

void identity_eui64(uint8_t out[IDENTITY_EUI64_LEN])
{
	if (!identity_rec_eui64(out)) {
		identity_chip_eui64(out);
	}
}

uint8_t identity_hw_model(void)
{
	/* cloud/packages/shared/src/entities/hw-models.ts */
#if defined(CONFIG_BOARD_THINGY91X)
	return 64U; /* Node-Thingy91X */
#elif defined(CONFIG_BOARD_NRF9151DK)
	return 65U; /* Node-nRF9151DK */
#else
	return 0U;
#endif
}

uint32_t identity_temp_long_id(void)
{
	uint8_t e[IDENTITY_EUI64_LEN];

	identity_eui64(e);

	uint32_t v = crc32_ieee(e, sizeof(e));

	if (v < IDENTITY_TEMP_LONG_ID_MIN) {
		v += IDENTITY_TEMP_LONG_ID_MIN;
	}
	if (v >= ONRP_MAC_LONG_ID_BACKEND) {
		v -= 2U; /* 0xFFFFFFFE backend, 0xFFFFFFFF broadcast (4.2.3.2) */
	}
	return v;
}

#if !defined(CONFIG_ONRP_NODE_IDENTITY_STORE)
int identity_init(void)
{
	return 0; /* the chip's EUI-64 only */
}
#endif
