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
	CFG_GW_CODE,
	CFG_GW_REGION,
	CFG_WIFI_SSID,
	CFG_WIFI_PASSWORD,
	CFG_MQTT_URI,
	CFG_MQTT_USERNAME,
	CFG_MQTT_PASSWORD,
	CFG_COMMISSIONED,    /* bool: has the gateway been provisioned at least once? */

	/* Identity (factory-stamped via BLE EnrolRequest or UART shell). */
	CFG_FACTORY_SERIAL,        /* str ≤12  ("GW-…") */
	CFG_FACTORY_CLAIM_TOKEN,   /* str 16   (single-use; wiped on success) */

	/* Cloud-assigned identity bundle (post-enrolment). */
	CFG_CLOUD_CERT_PEM,        /* blob, ~2 KB */
	CFG_CLOUD_CHAIN_PEM,       /* blob, ~2 KB */
	CFG_CLOUD_PRIV_KEY_PEM,    /* blob, dev-only — production lives in SE */
	CFG_CLOUD_BROKER_HOST,     /* str  ≤64 */
	CFG_CLOUD_BROKER_PORT,     /* u32 */
	CFG_CLOUD_CERT_FINGERPRINT,/* str  64 hex chars */
	CFG_CLOUD_CERT_VALID_UNTIL,/* str  ISO-8601 */

	/* Per-tenant mesh fleet identity (cloud-assigned, post-enrol).
	 *
	 * The fleet PAN and K2 link key separate this gateway's mesh from
	 * any co-located deployment — see compiled-mixing-patterson.md
	 * Phase A. All three are unset on a fresh gateway; the cloud
	 * populates them on enrolment success (when the gateway's tenant
	 * has a fleet allocation) or via a downlink fleet-update message
	 * if the tenant's fleet rotates. Pre-population, the EFR runs on
	 * the well-known discovery PAN + K1 key so fresh leaves can find
	 * the gateway during the provisioning ceremony. */
	CFG_FLEET_ID,              /* u32   (0 = unset; cloud-assigned otherwise) */
	CFG_FLEET_PAN,             /* u32   (low 16 bits = IEEE 802.15.4 PAN ID) */
	CFG_FLEET_K1_KEY,          /* blob  16 bytes — TSCH EB MIC key (AES-128) */
	CFG_FLEET_K2_KEY,          /* blob  16 bytes — TSCH data ENC+MIC key (AES-128) */
	CFG_FLEET_SHORT_ADDR,      /* u32   (low 16 bits = our 802.15.4 short address; 0 = unset) */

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

	/* OpenNR+ network config pushed to the radio as `!F`
	 * (doc/gateway/host-link.md): Network ID, sink Long RD ID, MAC
	 * keys, channel. Set by hand with the dev shell `radio-net` until
	 * the cloud hands them out (plan task 3.2). */
	CFG_RADIO_NET,             /* blob  42 bytes — see modules/fleet_push */
	CFG__COUNT
} config_key_t;

#endif /* CONFIG_CONFIG_KEYS_H */
