// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config_keys.h
 * @brief  Enum of every NVS-backed gateway setting.
 *
 * Only NVS-persisted values appear here. Compile-time constants (e.g.
 * the firmware version) are read from CONFIG_ONRP_GW_FIRMWARE_VERSION
 * directly — putting them through the registry would force runtime
 * lookups for values that can't change.
 */
#ifndef CONFIG_CONFIG_KEYS_H
#define CONFIG_CONFIG_KEYS_H

typedef enum {
	CFG_GW_CODE,         /* str ≤16: the gateway's code, given by its cloud */
	CFG_GW_REGION,
	CFG_WIFI_SSID,
	CFG_WIFI_PASSWORD,
	CFG_MQTT_URI,
	CFG_MQTT_USERNAME,
	CFG_MQTT_PASSWORD,
	CFG_COMMISSIONED,    /* bool: has the gateway been provisioned at least once? */

	/* What the cloud gave when it added this gateway (cloud/hello.c),
	 * and the gateway's own key pair (keystore/). */
	CFG_CLOUD_CERT_PEM,        /* blob, ~2 KB */
	CFG_CLOUD_CHAIN_PEM,       /* blob, ~2 KB: the CA chain of the cloud this
	                            * gateway belongs to (its pin, identity.h) */
	CFG_CLOUD_PRIV_KEY_PEM,    /* blob: the gateway's own key pair */
	CFG_CLOUD_BROKER_HOST,     /* str  ≤64 */
	CFG_CLOUD_BROKER_PORT,     /* u32 */
	CFG_CLOUD_CERT_FINGERPRINT,/* str  64 hex chars */
	CFG_CLOUD_CERT_VALID_UNTIL,/* str  ISO-8601 */
	/* Where the cloud answered that added this gateway: asked there
	 * first where it stands (cloud/hello_check.c). */
	CFG_CLOUD_URL,             /* str  ≤127: the base URL of its API */

	/* Cloud-pushed roster of EUI-64 → device_code mappings, retained
	 * on `tb/<gw>/devices/roster`. Binary packing (header + entries)
	 * lives in modules/device_roster — JSON is parsed on receive
	 * and the compact form persisted here for warm-cache boot. */
	CFG_DEVICE_ROSTER,         /* blob  variable — see modules/device_roster */

	/* Manifest for the mesh_ota partition: per-slot metadata (hw_model,
	 * sha256, size, mode, targets, …). The 4 × 512 KB image *bytes*
	 * live in the dedicated mesh_ota flash partition; only the small
	 * manifest is persisted in NVS. See modules/mesh_ota_store/. */
	CFG_MESH_OTA_MANIFEST,     /* blob  ~1 KB — see modules/mesh_ota_store */

	/* The OpenNR+ network pushed to the radio as `!F`
	 * (doc/gateway/host-link.org): Network ID, sink Long RD ID, MAC
	 * keys, channel — from the cloud's NetworkConfig (plan 2.4), or by
	 * hand with the dev shell `radio-net`. */
	CFG_RADIO_NET,             /* blob  42 bytes — see modules/net_config */
	/* What the cloud's NetworkConfig changed in the MAC configuration
	 * (net_config_mac_t); the radio gets the whole configuration made
	 * of it as `!C` (net_config_cfg.c). */
	CFG_RADIO_MAC,             /* blob  — see modules/net_config */
	/* The join part of the cloud's NetworkConfig (plan 3.4c): the
	 * network's join key, this gateway's Long RD ID block and the
	 * nodes' report interval (net_config_join_t, 45 bytes). */
	CFG_JOIN_NET,              /* blob  45 bytes — see modules/net_config */
	/* The roster's nodes the cloud decided on (Known, approved,
	 * blocked; plan 3.4d1), apart from the joined ones. */
	CFG_ROSTER_DECIDED,        /* blob  ≤ 1666 bytes — see modules/device_roster */
	/* The Key Index of the `!F` pair and a second pair during a rekey
	 * (plan 5.5, net_config_keys_t, 34 bytes), pushed to the radio as `!K`. */
	CFG_NET_KEYS,              /* blob  34 bytes — see modules/net_config */
	CFG__COUNT
} config_key_t;

#endif /* CONFIG_CONFIG_KEYS_H */
