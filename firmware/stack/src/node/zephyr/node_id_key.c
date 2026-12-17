// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The device's key pair and serial (<onrp/node_id.h>, CONFIG_ONRP_NODE_JOIN):
 * made at the first start, kept in Zephyr's settings, the public key and
 * its fingerprint derived at boot. The private key is never logged.
 *
 *   id/rec  version 2: EUI-64 (8), P-256 private key (32), serial (17, NUL
 *           padded). Version 1 had a PSK in place of the key
 *           (before the rework): taken without it, a key pair made, saved
 *           as version 2. The node firmware wrote this record before the
 *           stack did: its boards keep their identity.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <onrp/join/crypto.h>
#include <onrp/join/edhoc.h>
#include <onrp/node_id.h>

#include "node_zephyr_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define REC_V1_PSK 1U
#define REC_V2     2U
#define OFF_EUI    1U
#define OFF_KEY    (OFF_EUI + ONRP_NODE_EUI64_LEN)
#define OFF_SERIAL (OFF_KEY + ONRP_NODE_PUBLIC_KEY_LEN)
#define REC_LEN    (OFF_SERIAL + ONRP_NODE_SERIAL_LEN_MAX + 1U)

static struct {
	uint8_t eui64[ONRP_NODE_EUI64_LEN];
	uint8_t sk[ONRP_NODE_PUBLIC_KEY_LEN];
	char serial[ONRP_NODE_SERIAL_LEN_MAX + 1U];
} rec;
static uint8_t pub_x[ONRP_NODE_PUBLIC_KEY_LEN], pub_y[ONRP_NODE_PUBLIC_KEY_LEN];
static uint8_t buf[REC_LEN];
static bool loaded, have;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (!settings_name_steq(name, "rec", &next) || next != NULL) {
		return -ENOENT;
	}
	if (len != REC_LEN || read_cb(cb_arg, buf, REC_LEN) != (ssize_t)REC_LEN ||
	    (buf[0] != REC_V1_PSK && buf[0] != REC_V2)) {
		memset(buf, 0, sizeof(buf));
		LOG_ERR("stored identity unreadable (%u octets)", (unsigned int)len);
		return -EINVAL;
	}
	loaded = true;
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(onrp_node_id, "id", NULL, on_set, NULL, NULL);

static int save(void)
{
	uint8_t v[REC_LEN] = {REC_V2};
	int err;

	memcpy(&v[OFF_EUI], rec.eui64, ONRP_NODE_EUI64_LEN);
	memcpy(&v[OFF_KEY], rec.sk, ONRP_NODE_PUBLIC_KEY_LEN);
	strncpy((char *)&v[OFF_SERIAL], rec.serial, ONRP_NODE_SERIAL_LEN_MAX);
	err = settings_save_one("id/rec", v, sizeof(v));
	memset(v, 0, sizeof(v));
	return err;
}

/* A new key pair (EUI-64 and serial as they are), stored. */
static int make_key(void)
{
	int err = onrp_join_p256_keygen(rec.sk, pub_x, pub_y);

	return err ? err : save();
}

static void log_identity(const char *what)
{
	char e[ONRP_NODE_EUI64_STR_LEN], fp[ONRP_NODE_FINGERPRINT_STR_LEN];

	onrp_node_id_eui64_str(rec.eui64, e);
	if (onrp_node_id_fingerprint(fp)) {
		LOG_INF("identity %s: EUI-64 %s, key %s, serial %s", what, e, fp,
			rec.serial[0] ? rec.serial : "-");
	}
}

int node_id_init(void)
{
	int err = onrp_join_crypto_init();
	bool v2;

	err = err ? err : settings_subsys_init();
	err = err ? err : settings_load_subtree("id");
	if (err) {
		LOG_ERR("no identity (%d): the chip's EUI-64 only", err);
		return err;
	}
	v2 = loaded && buf[0] == REC_V2;
	memset(&rec, 0, sizeof(rec));
	if (loaded) {
		memcpy(rec.eui64, &buf[OFF_EUI], ONRP_NODE_EUI64_LEN);
		memcpy(rec.serial, &buf[OFF_SERIAL], ONRP_NODE_SERIAL_LEN_MAX);
		if (v2) {
			memcpy(rec.sk, &buf[OFF_KEY], ONRP_NODE_PUBLIC_KEY_LEN);
		}
	} else {
		onrp_node_id_chip_eui64(rec.eui64); /* the first start */
	}
	memset(buf, 0, sizeof(buf));
	err = v2 ? onrp_join_p256_public(rec.sk, pub_x, pub_y) : make_key();
	have = err == 0;
	if (!have) {
		memset(&rec, 0, sizeof(rec));
		LOG_ERR("no identity (%d): the chip's EUI-64 only", err);
		return err;
	}
	log_identity(!loaded ? "created" : v2 ? "loaded" : "made (the PSK dropped)");
	return 0;
}

bool node_id_rec_eui64(uint8_t out[ONRP_NODE_EUI64_LEN])
{
	if (have) {
		memcpy(out, rec.eui64, ONRP_NODE_EUI64_LEN);
	}
	return have;
}

int node_id_private(uint8_t sk[ONRP_NODE_PUBLIC_KEY_LEN])
{
	if (!have) {
		return -ENOENT;
	}
	memcpy(sk, rec.sk, ONRP_NODE_PUBLIC_KEY_LEN);
	return 0;
}

int node_id_cred(uint8_t *out, size_t cap)
{
	char e[ONRP_NODE_EUI64_STR_LEN];

	if (!have) {
		return -ENOENT;
	}
	onrp_node_id_eui64_str(rec.eui64, e);
	/* kid = the EUI-64: unique, and what the join server files it under */
	return onrp_edhoc_ccs_build(e, rec.eui64, ONRP_NODE_EUI64_LEN, pub_x, pub_y, out, cap);
}

bool onrp_node_id_have(void)
{
	return have;
}

int onrp_node_id_public(uint8_t x[ONRP_NODE_PUBLIC_KEY_LEN], uint8_t y[ONRP_NODE_PUBLIC_KEY_LEN])
{
	if (!have) {
		return -ENOENT;
	}
	memcpy(x, pub_x, ONRP_NODE_PUBLIC_KEY_LEN);
	memcpy(y, pub_y, ONRP_NODE_PUBLIC_KEY_LEN);
	return 0;
}

bool onrp_node_id_fingerprint(char out[ONRP_NODE_FINGERPRINT_STR_LEN])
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

const char *onrp_node_id_serial(void)
{
	return have ? rec.serial : "";
}

int onrp_node_id_serial_set(const char *serial)
{
	int err;

	if (!have) {
		return -ENOENT;
	}
	if (rec.serial[0] != '\0') {
		return -EEXIST;
	}
	if (serial == NULL || strlen(serial) == 0U || strlen(serial) > ONRP_NODE_SERIAL_LEN_MAX) {
		return -EINVAL;
	}
	strncpy(rec.serial, serial, ONRP_NODE_SERIAL_LEN_MAX);
	err = save();
	if (err) {
		rec.serial[0] = '\0';
	}
	return err;
}

int onrp_node_id_renew(void)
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
