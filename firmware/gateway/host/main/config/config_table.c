// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   config_table.c
 * @brief  The config registry's key table (config_keys.h): name, type,
 *         NVS namespace and key, default, size. See config.c.
 */
#include "config.h"

#include "sdkconfig.h"

/* Per-feature namespaces. Default is "cfg" for legacy keys; cloud-
 * assigned material lives in "cloud" so a `factory reset preserve
 * pairing` could wipe it independently of user prefs (future-proofing
 * — today config_erase_all() iterates every distinct namespace). */
#define NS_DEFAULT "cfg"
#define NS_CLOUD   "cloud"
#define NS_FLEET   "fleet"
#define NS_RADIO   "radio"
#define NS_GW      "gw"

/* Designated-initialiser table; `[CFG_KEY] = { ... }` keeps the
 * descriptor array in sync with the enum even as keys are reordered. */
static const config_descriptor_t kDescriptors[CFG__COUNT] = {
	/* The gateway's code: only the cloud that added it gives one
	 * (HelloResponse.gateway_code) — no default. */
	[CFG_GW_CODE] = {
		.key = CFG_GW_CODE,
		.name = "gw.code",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "gw_code",
		.max_size = 16 + 1,
	},
	[CFG_GW_REGION] = {
		.key = CFG_GW_REGION,
		.name = "gw.region",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "gw_region",
		.max_size = 32 + 1,
		.default_str = CONFIG_ONRP_GW_REGION,
	},
	[CFG_WIFI_SSID] = {
		.key = CFG_WIFI_SSID,
		.name = "wifi.ssid",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "wifi_ssid",
		.max_size = 32 + 1,
		.default_str = CONFIG_ONRP_GW_WIFI_SSID,
	},
	[CFG_WIFI_PASSWORD] = {
		.key = CFG_WIFI_PASSWORD,
		.name = "wifi.password",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "wifi_psk",
		.secret = true,
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_WIFI_PASSWORD,
	},
	[CFG_MQTT_URI] = {
		.key = CFG_MQTT_URI,
		.name = "mqtt.uri",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_uri",
		.max_size = 128 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_URI,
	},
	[CFG_MQTT_USERNAME] = {
		.key = CFG_MQTT_USERNAME,
		.name = "mqtt.username",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_user",
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_USERNAME,
	},
	[CFG_MQTT_PASSWORD] = {
		.key = CFG_MQTT_PASSWORD,
		.name = "mqtt.password",
		.type = CFG_TYPE_STR,
		.ns = NS_DEFAULT,
		.nvs_key = "mqtt_pass",
		.secret = true,
		.max_size = 64 + 1,
		.default_str = CONFIG_ONRP_GW_MQTT_PASSWORD,
	},
	[CFG_COMMISSIONED] = {
		.key = CFG_COMMISSIONED,
		.name = "commissioned",
		.type = CFG_TYPE_BOOL,
		.ns = NS_DEFAULT,
		.nvs_key = "commissioned",
		.default_bool = false,
	},

	/* ---- Cloud-assigned (from the answer to /gateways/hello) ---- */
	[CFG_CLOUD_CERT_PEM] = {
		.key = CFG_CLOUD_CERT_PEM,
		.name = "cloud.cert_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "cert_pem",
		.max_size = 4096,
	},
	[CFG_CLOUD_CHAIN_PEM] = {
		.key = CFG_CLOUD_CHAIN_PEM,
		.name = "cloud.chain_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "chain_pem",
		.max_size = 4096,
	},
	[CFG_CLOUD_PRIV_KEY_PEM] = {
		.key = CFG_CLOUD_PRIV_KEY_PEM,
		.name = "cloud.priv_key_pem",
		.type = CFG_TYPE_BLOB,
		.ns = NS_CLOUD,
		.nvs_key = "priv_key_pem",
		.secret = true,
		.max_size = 512,
	},
	[CFG_CLOUD_BROKER_HOST] = {
		.key = CFG_CLOUD_BROKER_HOST,
		.name = "cloud.broker_host",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "broker_host",
		.max_size = 64 + 1,
	},
	[CFG_CLOUD_BROKER_PORT] = {
		.key = CFG_CLOUD_BROKER_PORT,
		.name = "cloud.broker_port",
		.type = CFG_TYPE_U32,
		.ns = NS_CLOUD,
		.nvs_key = "broker_port",
		.default_u32 = 8883,
	},
	[CFG_CLOUD_CERT_FINGERPRINT] = {
		.key = CFG_CLOUD_CERT_FINGERPRINT,
		.name = "cloud.cert_fp",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "cert_fp",
		.max_size = 64 + 1,
	},
	[CFG_CLOUD_CERT_VALID_UNTIL] = {
		.key = CFG_CLOUD_CERT_VALID_UNTIL,
		.name = "cloud.cert_until",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "cert_until",
		.max_size = 32,
	},
	[CFG_CLOUD_URL] = {
		.key = CFG_CLOUD_URL,
		.name = "cloud.url",
		.type = CFG_TYPE_STR,
		.ns = NS_CLOUD,
		.nvs_key = "url",
		.max_size = 128, /* CLOUD_URL_MAX, cloud/cloud_url.h */
	},
	[CFG_CLOUD_URL_GIVEN] = {
		.key = CFG_CLOUD_URL_GIVEN,
		.name = "cloud.url_given",
		.type = CFG_TYPE_U32,
		.ns = NS_CLOUD,
		.nvs_key = "url_given",
		.default_u32 = 0,
	},

	[CFG_DEVICE_ROSTER] = {
		.key = CFG_DEVICE_ROSTER,
		.name = "fleet.device_roster",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "dev_roster",
		.secret = false,
		/* Header (20 B) + 500 joined nodes × 13 B (EUI-64,
		 * hw_model, Long RD ID) = 6520 B — device_roster_priv.h.
		 * The cap stays at its older, larger value. */
		.max_size = 11500,
	},
	[CFG_RADIO_NET] = {
		.key = CFG_RADIO_NET,
		.name = "radio.net",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "net",
		.secret = true,   /* carries the MAC keys */
		.max_size = 42,
	},
	[CFG_RADIO_MAC] = {
		.key = CFG_RADIO_MAC,
		.name = "radio.mac",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "mac",
		.secret = false,
		/* net_config_mac_t up to its length: the version, the length
		 * and the encoded MacConfig (ONRP_MAC_CFG_PB_MAX). An older
		 * blob fails the length check: none, until the cloud's
		 * retained NetworkConfig comes again. */
		.max_size = 392,
	},
	[CFG_JOIN_NET] = {
		.key = CFG_JOIN_NET,
		.name = "join.net",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "join",
		.secret = true,   /* carries the network's join key */
		.max_size = 45,   /* net_config_join.c */
	},
	[CFG_NET_KEYS] = {
		.key = CFG_NET_KEYS,
		.name = "radio.keys",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "keys",
		.secret = true,   /* carries the second MAC key pair */
		.max_size = 34,   /* net_config.c */
	},
	[CFG_NET_ROLE] = {
		.key = CFG_NET_ROLE,
		.name = "radio.role",
		.type = CFG_TYPE_U32,
		.ns = NS_RADIO,
		.nvs_key = "role",
		.default_u32 = 0, /* the gateway runs its own network */
	},
	[CFG_NET_PHASE] = {
		.key = CFG_NET_PHASE,
		.name = "radio.phase",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "phase",
		.secret = false,  /* the phase, its reasons, counts: no key */
		.max_size = 76,   /* net_config_rekey_priv.h */
	},
	[CFG_BACKUP_AT] = {
		.key = CFG_BACKUP_AT,
		.name = "radio.backup_at",
		.type = CFG_TYPE_U32,
		.ns = NS_RADIO,
		.nvs_key = "backup_at",
		.default_u32 = 0xFFFFFFFFu, /* none downloaded yet */
	},
	[CFG_RADIO_IMG] = {
		.key = CFG_RADIO_IMG,
		.name = "radio.img",
		.type = CFG_TYPE_BLOB,
		.ns = NS_RADIO,
		.nvs_key = "img",
		.secret = false,  /* an image's SHA-256 */
		.max_size = 32,
	},
	[CFG_GW_OTA_WHY] = {
		.key = CFG_GW_OTA_WHY,
		.name = "gw.ota_why",
		.type = CFG_TYPE_STR,
		.ns = NS_GW,
		.nvs_key = "ota_why",
		.max_size = 16,
		/* What an absent key means: no reason written. */
		.default_str = "did not start",
	},
	[CFG_ROSTER_DECIDED] = {
		.key = CFG_ROSTER_DECIDED,
		.name = "fleet.roster_decided",
		.type = CFG_TYPE_BLOB,
		.ns = NS_FLEET,
		.nvs_key = "roster_dec",
		.secret = false,
		/* count (2 B) + 64 entries × 26 B, device_roster_decided.c */
		.max_size = 1666,
	},
};

const config_descriptor_t *config_descriptor_for(config_key_t key)
{
	if ((unsigned)key >= CFG__COUNT) return NULL;
	return &kDescriptors[key];
}

const config_descriptor_t *config_all_descriptors(size_t *count)
{
	if (count) *count = CFG__COUNT;
	return kDescriptors;
}
