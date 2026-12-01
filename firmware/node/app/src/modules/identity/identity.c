// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity — see identity.h. The record in RAM, the chip's EUI-64, the
 * temporary Long RD ID and the PSK check value; identity_store.c keeps
 * the record in flash. The PSK is never logged.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/crc.h>

#include <onrp/mac/hdr.h>
#include <onrp/mac/sec.h>

#include "identity.h"
#include "identity_store.h"

LOG_MODULE_REGISTER(identity, CONFIG_APP_LOG_LEVEL);

#define SERIAL_PREFIX     "DNR-"
#define SERIAL_PREFIX_LEN 4U

static struct identity_rec rec;
static bool have;

void identity_eui64_str(const uint8_t eui64[IDENTITY_EUI64_LEN], char out[IDENTITY_EUI64_STR_LEN])
{
	for (size_t i = 0; i < IDENTITY_EUI64_LEN; i++) {
		(void)snprintf(&out[2 * i], 3, "%02x", eui64[i]);
	}
}

bool identity_serial_valid(const char *s)
{
	size_t n = strlen(s);

	if (n <= SERIAL_PREFIX_LEN || n > IDENTITY_SERIAL_MAX ||
	    strncmp(s, SERIAL_PREFIX, SERIAL_PREFIX_LEN) != 0) {
		return false;
	}
	for (size_t i = SERIAL_PREFIX_LEN; i < n; i++) {
		if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) {
			return false;
		}
	}
	return true;
}

/* Unicast, neither all zero nor all one. */
static bool eui64_valid(const uint8_t e[IDENTITY_EUI64_LEN])
{
	uint8_t or_all = 0U, and_all = 0xFFU;

	for (size_t i = 0; i < IDENTITY_EUI64_LEN; i++) {
		or_all |= e[i];
		and_all &= e[i];
	}
	return (e[0] & 0x01U) == 0U && or_all != 0U && and_all != 0xFFU;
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

int identity_init(void)
{
	char e[IDENTITY_EUI64_STR_LEN];
	int err = identity_store_load(&rec);

	if (err == 0 && (!eui64_valid(rec.eui64) || !identity_serial_valid(rec.serial))) {
		LOG_ERR("stored identity invalid: 'id erase', then the lab tool again");
		err = -EINVAL;
	}
	have = err == 0;
	if (!have) {
		memset(&rec, 0, sizeof(rec));
	}
	if (have) {
		identity_eui64_str(rec.eui64, e);
		LOG_INF("EUI-64 %s, serial %s", e, rec.serial);
	} else if (err == -ENOENT) {
		uint8_t chip[IDENTITY_EUI64_LEN];

		identity_chip_eui64(chip);
		identity_eui64_str(chip, e);
		LOG_INF("no identity yet (lab tool, 'id set'): chip EUI-64 %s", e);
	}
	return (err == -ENOENT) ? 0 : err;
}

bool identity_have(void)
{
	return have;
}

void identity_eui64(uint8_t out[IDENTITY_EUI64_LEN])
{
	if (have) {
		memcpy(out, rec.eui64, IDENTITY_EUI64_LEN);
	} else {
		identity_chip_eui64(out);
	}
}

const char *identity_serial(void)
{
	return have ? rec.serial : "";
}

int identity_psk(uint8_t out[IDENTITY_PSK_LEN])
{
	if (!have) {
		return -ENOENT;
	}
	memcpy(out, rec.psk, IDENTITY_PSK_LEN);
	return 0;
}

bool identity_psk_check(char out[IDENTITY_CHECK_STR_LEN])
{
	uint8_t a[ONRP_SEC_KCV_LEN], b[ONRP_SEC_KCV_LEN];

	BUILD_ASSERT(ONRP_SEC_KCV_LEN == 3U, "the format below prints 3 octets per half");
	if (!have) {
		return false;
	}
	onrp_sec_key_check_value(&rec.psk[0], a);
	onrp_sec_key_check_value(&rec.psk[16], b);
	(void)snprintf(out, IDENTITY_CHECK_STR_LEN, "%02x%02x%02x/%02x%02x%02x", a[0], a[1], a[2],
		       b[0], b[1], b[2]);
	return true;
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

int identity_set(const uint8_t eui64[IDENTITY_EUI64_LEN], const char *serial,
		 const uint8_t psk[IDENTITY_PSK_LEN])
{
	struct identity_rec r = {0};

	if (have) {
		return -EEXIST;
	}
	if (!eui64_valid(eui64) || !identity_serial_valid(serial)) {
		return -EINVAL;
	}
	memcpy(r.eui64, eui64, IDENTITY_EUI64_LEN);
	memcpy(r.psk, psk, IDENTITY_PSK_LEN);
	strncpy(r.serial, serial, IDENTITY_SERIAL_MAX);

	int err = identity_store_save(&r);

	if (err == 0) {
		rec = r;
		have = true;
	}
	memset(&r, 0, sizeof(r));
	return err;
}

int identity_erase(void)
{
	int err = identity_store_erase();

	if (err == 0) {
		memset(&rec, 0, sizeof(rec));
		have = false;
	}
	return err;
}
