// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config_keys.h
 * @brief  Enum of every NVS-backed gateway setting.
 *
 * Only NVS-persisted values appear here. What is fixed in the build is
 * read where it is: CONFIG_ONRP_GW_*, the firmware version from
 * esp_app_get_description() (git's, host/CMakeLists.txt).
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
	/* That address came with a pairing code, from a person: one found in
	 * the LAN does not take its place (cloud/hello_where.c). */
	CFG_CLOUD_URL_GIVEN,       /* u32  1 given; 0 or absent: found, or not known */

	/* Cloud-pushed roster of EUI-64 → device_code mappings, retained
	 * on `tb/<gw>/devices/roster`. Binary packing (header + entries)
	 * lives in modules/device_roster — JSON is parsed on receive
	 * and the compact form persisted here for warm-cache boot. */
	CFG_DEVICE_ROSTER,         /* blob  variable — see modules/device_roster */


	/* The OpenNR+ network pushed to the radio as `!F`
	 * (doc/gateway/host-link.org): Network ID, sink Long RD ID, MAC
	 * keys, channel — from the cloud's NetworkConfig, or by
	 * hand with the dev shell `radio-net`. */
	CFG_RADIO_NET,             /* blob  42 bytes — see modules/net_config */
	/* What the cloud's NetworkConfig changed in the MAC configuration
	 * (net_config_mac_t); the radio gets the whole configuration made
	 * of it as `!C` (net_config_cfg.c). */
	CFG_RADIO_MAC,             /* blob  — see modules/net_config */
	/* The join part of the cloud's NetworkConfig: the
	 * network's join key, this gateway's Long RD ID block and the
	 * nodes' report interval (net_config_join_t, 45 bytes). */
	CFG_JOIN_NET,              /* blob  45 bytes — see modules/net_config */
	/* The roster's nodes the cloud decided on (Known, approved,
	 * blocked), apart from the joined ones. */
	CFG_ROSTER_DECIDED,        /* blob  ≤ 1666 bytes — see modules/device_roster */
	/* The Key Index of the `!F` pair and a second pair during a rekey
	 * (net_config_keys_t, 34 bytes), pushed to the radio as `!K`. */
	CFG_NET_KEYS,              /* blob  34 bytes — see modules/net_config */
	/* What the gateway takes of its cloud's NetworkConfig
	 * (doc/architecture.org J3): 0 it runs its own network, 1 it
	 * follows another gateway's (net_config_role_t). */
	CFG_NET_ROLE,              /* u32 — see modules/net_config */
	/* A key change of the network it runs (K2): its phase, why it
	 * began, the cloud's requests taken, its followers, a start that
	 * waits for them (net_config_rekey_priv.h, 76 bytes). */
	CFG_NET_PHASE,             /* blob  76 bytes — see modules/net_config */
	/* The registry's changes counted at the last backup downloaded
	 * (modules/backup). */
	CFG_BACKUP_AT,             /* u32 */
	/* The hash of the radio image this host confirmed on its radio
	 * (rule U1, modules/radio_image); none while an upload runs. */
	CFG_RADIO_IMG,             /* blob  32 bytes — see modules/radio_image */
	/* Why a new host image on trial gave up (rule U1, modules/gw_image):
	 * "radio", "host link", "cloud"; "" once the old image reported it.
	 * Absent: none written — the new image did not start. */
	CFG_GW_OTA_WHY,            /* str  ≤16 — see modules/gw_image */
	CFG__COUNT
} config_key_t;

#endif /* CONFIG_CONFIG_KEYS_H */
