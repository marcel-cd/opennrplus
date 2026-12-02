// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_cfg.c
 * @brief  The MQTT client's configuration: broker URI, credentials,
 *         client ID (the gateway's serial once enrolled, else
 *         CFG_GW_CODE), the mTLS material, the cert-fingerprint user
 *         property, and building the esp-mqtt client from them.
 */
#include "mqtt.h"
#include "mqtt_priv.h"
#include "cloud/identity.h"
#include "config/config.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

static const char *TAG = "mqtt";

/* Cached config. Strings sized to the registry's max_size + 1 so we
 * can use pointer fields in the esp-mqtt config struct without copying.
 * s_client_id doubles as the MQTT v5 ClientID and the `tb/<id>/...`
 * topic prefix; see load_config_cache(). */
static char s_uri      [128 + 1];
static char s_user     [64  + 1];
static char s_pass     [64  + 1];
static char s_client_id[32  + 1];   /* identity.serial, else CFG_GW_CODE */
static char s_fp       [64  + 1];   /* cert fingerprint hex, "" pre-enrol */

/* mTLS material loaded from the post-enrol identity bundle. esp-mqtt
 * holds pointers into these buffers for the lifetime of the client,
 * so they live in BSS rather than on the stack / heap. */
static char   s_cert_pem [4096];
static size_t s_cert_pem_len;
static char   s_chain_pem[4096];
static size_t s_chain_pem_len;
static char   s_key_pem  [512];
static size_t s_key_pem_len;

/* MQTT v5 publish property carrying `cert-fingerprint=<hex>`. Built
 * lazily from s_fp; deleted + rebuilt when s_fp changes. */
static mqtt5_user_property_handle_t s_pub_props;

/* ------------------------------------------------------------------ */
/* User-property handle for `cert-fingerprint=<hex>`                    */
/* ------------------------------------------------------------------ */

static void rebuild_user_property(void)
{
	if (s_pub_props) {
		esp_mqtt5_client_delete_user_property(s_pub_props);
		s_pub_props = NULL;
	}
	if (s_fp[0] == '\0') {
		return;
	}
	esp_mqtt5_user_property_item_t items[] = {
		{ .key = "cert-fingerprint", .value = s_fp },
	};
	esp_err_t err = esp_mqtt5_client_set_user_property(
		&s_pub_props, items,
		sizeof(items) / sizeof(items[0]));
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "set_user_property -> %s", esp_err_to_name(err));
		s_pub_props = NULL;
	}
}

/* ------------------------------------------------------------------ */
/* Config cache                                                         */
/* ------------------------------------------------------------------ */

/* Build the post-enrol broker URI from the cloud-issued host:port,
 * applying the optional Kconfig overrides for dev environments where
 * the gateway can't reach the literal name the cloud reports back. */
static void build_enrolled_uri(char *out, size_t out_size)
{
	char host_buf[65];
	(void)identity_get_broker_host(host_buf, sizeof(host_buf));
	uint16_t port = 8883;
	(void)identity_get_broker_port(&port);

	const char *host = host_buf;
	if (strlen(CONFIG_ONRP_BROKER_HOST_OVERRIDE) > 0) {
		host = CONFIG_ONRP_BROKER_HOST_OVERRIDE;
	}
	if (CONFIG_ONRP_BROKER_PORT_OVERRIDE > 0) {
		port = (uint16_t)CONFIG_ONRP_BROKER_PORT_OVERRIDE;
	}
	snprintf(out, out_size, "mqtts://%s:%u", host, port);
}

/* Reload the cert / chain / key blobs from the identity bundle. Called
 * whenever load_config_cache() detects we transitioned to (or out of)
 * the enrolled state — the mTLS material then becomes a fresh input
 * to esp_mqtt_client_init via build_client. */
static void load_mtls_material(void)
{
	s_cert_pem_len = s_chain_pem_len = s_key_pem_len = 0;
	if (!identity_is_enrolled()) {
		return;
	}
	(void)identity_get_cert_pem (s_cert_pem,  sizeof(s_cert_pem),
	                              &s_cert_pem_len);
	(void)identity_get_chain_pem(s_chain_pem, sizeof(s_chain_pem),
	                              &s_chain_pem_len);
	(void)config_get_blob(CFG_CLOUD_PRIV_KEY_PEM,
	                      s_key_pem, sizeof(s_key_pem),
	                      &s_key_pem_len);
}

/* Pull URI / username / password / identity into the static cache.
 * Returns true if anything changed since the last load. */
bool mqtt_cfg_load(void)
{
	char new_uri [sizeof(s_uri)];
	char new_user[sizeof(s_user)];
	char new_pass[sizeof(s_pass)];
	char new_id  [sizeof(s_client_id)];
	char new_fp  [sizeof(s_fp)];

	/* Pre-enrol creds (BLE-provisioned dev path). */
	(void)config_get_str(CFG_MQTT_USERNAME, new_user, sizeof(new_user), NULL);
	(void)config_get_str(CFG_MQTT_PASSWORD, new_pass, sizeof(new_pass), NULL);

	/* ClientID + topic prefix: prefer cloud-issued serial once we're
	 * enrolled; fall back to CFG_GW_CODE for the dev-only path. */
	if (identity_is_enrolled() &&
	    identity_get_serial(new_id, sizeof(new_id)) == ESP_OK &&
	    new_id[0] != '\0') {
		(void)identity_get_cert_fingerprint(new_fp, sizeof(new_fp));
		build_enrolled_uri(new_uri, sizeof(new_uri));
		/* Mosquitto's `use_identity_as_username` derives username
		 * from the cert CN — leave the explicit user/pass blank so
		 * the broker uses the cert path. */
		new_user[0] = '\0';
		new_pass[0] = '\0';
	} else {
		(void)config_get_str(CFG_MQTT_URI, new_uri, sizeof(new_uri), NULL);
		(void)config_get_str(CFG_GW_CODE,  new_id, sizeof(new_id),  NULL);
		new_fp[0] = '\0';
	}

	bool changed = strcmp(new_uri,  s_uri)        != 0 ||
	               strcmp(new_user, s_user)       != 0 ||
	               strcmp(new_pass, s_pass)       != 0 ||
	               strcmp(new_id,   s_client_id)  != 0 ||
	               strcmp(new_fp,   s_fp)         != 0;

	strlcpy(s_uri,       new_uri,  sizeof(s_uri));
	strlcpy(s_user,      new_user, sizeof(s_user));
	strlcpy(s_pass,      new_pass, sizeof(s_pass));
	strlcpy(s_client_id, new_id,   sizeof(s_client_id));
	strlcpy(s_fp,        new_fp,   sizeof(s_fp));

	load_mtls_material();
	rebuild_user_property();
	return changed;
}

/* ------------------------------------------------------------------ */
/* Client lifecycle                                                     */
/* ------------------------------------------------------------------ */

esp_mqtt_client_handle_t mqtt_cfg_build_client(void)
{
#if CONFIG_ONRP_GW_RELEASE
	/* Release builds refuse plain mqtt:// — only mqtts:// is acceptable.
	 * gateway-firmware-contract §7 / CRA Annex I.E.3. */
	if (strncmp(s_uri, "mqtts://", 8) != 0) {
		ESP_LOGE(TAG,
		         "release build refuses plain MQTT URI \"%s\" "
		         "(see gateway-firmware-contract §7)", s_uri);
		return NULL;
	}
#endif

	if (!identity_is_enrolled()) {
		ESP_LOGI(TAG,
		         "deferring client init: gateway not enrolled yet — "
		         "MQTT will start after gateway_enrol() persists the "
		         "cert bundle (CLOUD_EVENT_ENROLLED triggers a rebuild)");
		return NULL;
	}

	esp_mqtt_client_config_t cfg = {
		.broker = {
			.address = { .uri = s_uri },
		},
		.credentials = {
			/* Empty client_id falls back to esp-mqtt's MAC-derived
			 * default — fine for the brief pre-enrol window. */
			.client_id = (s_client_id[0] != '\0') ? s_client_id : NULL,
			.username  = (s_user[0]      != '\0') ? s_user      : NULL,
			.authentication = {
				.password = (s_pass[0] != '\0') ? s_pass : NULL,
			},
		},
		.session = {
			.keepalive    = 60,
			.protocol_ver = MQTT_PROTOCOL_V_5,
		},
		.network = {
			/* Read/write timeout for individual TLS operations. 5 s
			 * was too tight on a slow-handshake link — manifested as
			 * `errno=119 EINPROGRESS` mid-PINGREQ, with a ~90 s
			 * reconnect cycle (task #28). 15 s is comfortable for
			 * an EC P-256 handshake plus normal TCP retransmissions
			 * while still failing fast enough that our exponential-
			 * backoff timer takes over before the broker's keepalive
			 * grace period (1.5 × keepalive = 90 s) lapses. */
			.timeout_ms = 15000,
			/* WE drive reconnect timing via reconnect_cb(); esp-mqtt
			 * only calls esp_mqtt_client_reconnect() when our timer
			 * fires. Without this the client would also try to
			 * reconnect every 10 s, doubling the load. */
			.disable_auto_reconnect = true,
		},
	};

	/* mTLS material — only present once enrolled. Mosquitto's
	 * `use_identity_as_username` makes the cert CN the MQTT username,
	 * and the ACL `tb/%u/#` pins each gateway to its own topic prefix.
	 * The CA chain we pass for server verification is the same one the
	 * cloud returned in chainPem, since the broker cert is signed by
	 * the same IoT issuing CA as the gateway leaf. */
	if (s_cert_pem_len > 0 && s_chain_pem_len > 0 && s_key_pem_len > 0) {
		cfg.broker.verification.certificate     = s_chain_pem;
		cfg.broker.verification.certificate_len = s_chain_pem_len;
		cfg.credentials.authentication.certificate     = s_cert_pem;
		cfg.credentials.authentication.certificate_len = s_cert_pem_len;
		cfg.credentials.authentication.key             = s_key_pem;
		cfg.credentials.authentication.key_len         = s_key_pem_len;
	}

	return esp_mqtt_client_init(&cfg);
}

const char *mqtt_priv_client_id(void)
{
	return s_client_id;
}

mqtt5_user_property_handle_t mqtt_priv_props(void)
{
	return s_pub_props;
}

const char *mqtt_cfg_uri(void)
{
	return s_uri;
}

const char *mqtt_cfg_fp(void)
{
	return s_fp[0] ? s_fp : "(none)";
}

bool mqtt_cfg_mtls_ready(void)
{
	return s_cert_pem_len > 0 && s_chain_pem_len > 0 && s_key_pem_len > 0;
}
