// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity — who this node is to the join server (plan 01, 5.1;
 * doc/node/identity.md):
 *
 *   EUI-64   its name: OSCORE ID Context and kid of the join
 *            (doc/cloud/cojp.md), the cloud's key for the device
 *   PSK_JRC  32 octets, the OSCORE Master Secret it shares with the
 *            join server alone
 *   serial   as printed on the device: `DNR-` + 1..12 of [A-Z0-9]
 *
 * Written once by the lab tool (`id set`, firmware/node/tools/lab) and
 * kept apart from the MAC keys: `mac keys clear` leaves it. The hardware
 * model comes from the build. No Network ID: a pledge looks for any
 * network that takes pledges, the Join Response names the network
 * (decided 2026-12-01, rule J1).
 *
 * Without an identity the node still has an EUI-64, the one derived
 * from the chip, and a temporary Long RD ID from it.
 */

#ifndef IDENTITY_H_
#define IDENTITY_H_

#include <stdbool.h>
#include <stdint.h>

#define IDENTITY_EUI64_LEN     8U
#define IDENTITY_PSK_LEN       32U
#define IDENTITY_SERIAL_MAX    16U /* "DNR-" + 12 */
#define IDENTITY_EUI64_STR_LEN 17U /* 16 hex digits + NUL */
#define IDENTITY_CHECK_STR_LEN 14U /* "xxxxxx/xxxxxx" + NUL */

/* Above the join server's Long RD IDs (0x0001-0xEFFF, doc/cloud/cojp.md):
 * a temporary one never names a joined node. */
#define IDENTITY_TEMP_LONG_ID_MIN 0x00010000U

/* Load the stored identity. Before node_mac_init() (the temporary Long
 * RD ID comes from it). 0 also when there is none yet. */
int identity_init(void);

/* A stored identity exists. */
bool identity_have(void);

/* The node's EUI-64: the stored one, else the chip's. */
void identity_eui64(uint8_t out[IDENTITY_EUI64_LEN]);

/* The chip's: its 64-bit device ID with the first octet's low nibble
 * set to 0x2 — locally administered, unicast, IEEE 802c AAI quadrant. */
void identity_chip_eui64(uint8_t out[IDENTITY_EUI64_LEN]);

/* "" without an identity. */
const char *identity_serial(void);

/* The PSK_JRC into out; -ENOENT without an identity. The caller wipes it. */
int identity_psk(uint8_t out[IDENTITY_PSK_LEN]);

/* Check value of the PSK_JRC: the key check value (onrp_sec_key_check_value(),
 * AES-128(k, 0^128), 3 octets) of each 16-octet half, "xxxxxx/xxxxxx".
 * The lab tool compares it; the key itself is never printed. */
bool identity_psk_check(char out[IDENTITY_CHECK_STR_LEN]);

/* The hardware model code of this build (cloud: hw-models.ts), 0 unknown. */
uint8_t identity_hw_model(void);

/* TS 103 636-4 4.2.3.2: the Long RD ID until the join server assigns
 * one — an application defined value, here a CRC-32 of the EUI-64,
 * moved to IDENTITY_TEMP_LONG_ID_MIN or above and off the reserved
 * 0xFFFFFFFE / 0xFFFFFFFF. */
uint32_t identity_temp_long_id(void);

/* `DNR-` + 1..12 of [A-Z0-9] (the cloud's DeviceCode). */
bool identity_serial_valid(const char *s);

/* Write the identity, once: -EEXIST while one is stored, -EINVAL for a
 * bad EUI-64 (multicast, all zero or all one) or serial, -ENOTSUP
 * without the flash store, else the settings subsystem's errno. */
int identity_set(const uint8_t eui64[IDENTITY_EUI64_LEN], const char *serial,
		 const uint8_t psk[IDENTITY_PSK_LEN]);

/* Delete it (flash and RAM). */
int identity_erase(void);

/* 16 lowercase hex digits. */
void identity_eui64_str(const uint8_t eui64[IDENTITY_EUI64_LEN], char out[IDENTITY_EUI64_STR_LEN]);

#endif /* IDENTITY_H_ */
