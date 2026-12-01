// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity_key — the key pair and the serial (identity.h, with
 * CONFIG_ONRP_NODE_IDENTITY_STORE): created at the first start, kept in
 * flash (identity_store.c), the public key and its fingerprint derived
 * at boot. The private key is never logged or printed.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/join/crypto.h>
#include <onrp/join/edhoc.h>

#include "identity.h"
#include "identity_store.h"

LOG_MODULE_REGISTER(identity, CONFIG_APP_LOG_LEVEL);

static struct identity_rec rec;
static uint8_t pub_x[IDENTITY_KEY_LEN], pub_y[IDENTITY_KEY_LEN];
static bool have;

/* A new key pair into rec (EUI-64 and serial as they are), stored. */
static int make_key(void)
{
	int err = onrp_join_p256_keygen(rec.sk, pub_x, pub_y);

	if (err == 0) {
		rec.has_key = true;
		err = identity_store_save(&rec);
	}
	return err;
}

static void log_identity(const char *what)
{
	char e[IDENTITY_EUI64_STR_LEN], fp[IDENTITY_FP_STR_LEN];

	identity_eui64_str(rec.eui64, e);
	if (identity_fingerprint(fp)) {
		LOG_INF("%s: EUI-64 %s, key %s, serial %s", what, e, fp,
			rec.serial[0] ? rec.serial : "-");
	}
}

int identity_init(void)
{
	int err = onrp_join_crypto_init();
	int load = err ? err : identity_store_load(&rec);

	if (load == -ENOENT) { /* the first start */
		memset(&rec, 0, sizeof(rec));
		identity_chip_eui64(rec.eui64);
		err = make_key();
		have = err == 0;
		log_identity("created");
	} else if (load == 0 && !rec.has_key) { /* a version 1 record */
		rec.serial[IDENTITY_SERIAL_MAX] = '\0';
		err = make_key();
		have = err == 0;
		log_identity("PSK dropped, key pair created");
	} else if (load == 0) {
		rec.serial[IDENTITY_SERIAL_MAX] = '\0';
		err = onrp_join_p256_public(rec.sk, pub_x, pub_y);
		have = err == 0;
		log_identity("loaded");
	} else {
		err = load;
	}
	if (!have) {
		memset(&rec, 0, sizeof(rec));
		LOG_ERR("no identity (%d): only the chip's EUI-64", err);
	}
	return err;
}

bool identity_have(void)
{
	return have;
}

bool identity_rec_eui64(uint8_t out[IDENTITY_EUI64_LEN])
{
	if (have) {
		memcpy(out, rec.eui64, IDENTITY_EUI64_LEN);
	}
	return have;
}

const char *identity_serial(void)
{
	return have ? rec.serial : "";
}

int identity_serial_set(const char *serial)
{
	if (!have) {
		return -ENOENT;
	}
	if (rec.serial[0] != '\0') {
		return -EEXIST;
	}
	if (!identity_serial_valid(serial)) {
		return -EINVAL;
	}
	strncpy(rec.serial, serial, IDENTITY_SERIAL_MAX);

	int err = identity_store_save(&rec);

	if (err) {
		rec.serial[0] = '\0';
	}
	return err;
}

int identity_public(uint8_t x[IDENTITY_KEY_LEN], uint8_t y[IDENTITY_KEY_LEN])
{
	if (!have) {
		return -ENOENT;
	}
	memcpy(x, pub_x, IDENTITY_KEY_LEN);
	memcpy(y, pub_y, IDENTITY_KEY_LEN);
	return 0;
}

int identity_private(uint8_t sk[IDENTITY_KEY_LEN])
{
	if (!have) {
		return -ENOENT;
	}
	memcpy(sk, rec.sk, IDENTITY_KEY_LEN);
	return 0;
}

bool identity_fingerprint(char out[IDENTITY_FP_STR_LEN])
{
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];

	if (!have || onrp_edhoc_fingerprint(pub_x, pub_y, fp) != 0) {
		return false;
	}
	for (size_t i = 0; i < sizeof(fp); i++) {
		(void)snprintf(&out[2 * i], 3, "%02x", fp[i]);
	}
	return true;
}

int identity_cred(uint8_t *out, size_t cap)
{
	char e[IDENTITY_EUI64_STR_LEN];

	if (!have) {
		return -ENOENT;
	}
	identity_eui64_str(rec.eui64, e);
	/* kid = the EUI-64: unique, and what the join server files it under */
	return onrp_edhoc_ccs_build(e, rec.eui64, IDENTITY_EUI64_LEN, pub_x, pub_y, out, cap);
}

int identity_renew(void)
{
	int err;

	if (!have) {
		return -ENOENT;
	}
	rec.serial[0] = '\0';
	err = make_key();
	if (err) {
		have = false;
		memset(&rec, 0, sizeof(rec));
		return err;
	}
	log_identity("renewed");
	return 0;
}
