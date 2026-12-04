// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity — who this node is (plan 01 5.1, reworked 2026-12-01 for
 * doc/architecture.org K1; doc/node/identity.org):
 *
 *   EUI-64    its name: the chip's 64-bit device ID, locally
 *             administered (IEEE 802c AAI)
 *   key pair  P-256, created at the first start; the private key never
 *             leaves the node, the public key is its credential for the
 *             join (EDHOC, firmware/join) and is no secret
 *   serial    optional, as printed on the device (DNR-...); the lab
 *             tool sets it for Known nodes (J2), a node without one gets
 *             its serial from the cloud
 *
 * Stored in the settings tree "id", apart from the MAC keys: `mac keys
 * clear` leaves it. `id renew` (identity_renew()) makes a new key pair:
 * to the network a new device. No Network ID: a pledge searches (J1).
 *
 * The key pair needs CONFIG_ONRP_NODE_IDENTITY_STORE (off in the
 * measurement builds: the key calls are stubs there, and the node has
 * only the chip's EUI-64 and the temporary Long RD ID from it).
 */

#ifndef IDENTITY_H_
#define IDENTITY_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IDENTITY_EUI64_LEN     8U
#define IDENTITY_KEY_LEN       32U /* a P-256 private key, a coordinate */
#define IDENTITY_SERIAL_MAX    16U /* "DNR-" + 12 */
#define IDENTITY_EUI64_STR_LEN 17U /* 16 hex digits + NUL */
#define IDENTITY_FP_STR_LEN    33U /* 16-octet fingerprint as hex + NUL */
#define IDENTITY_CRED_MAX      128U

/* Above the join server's Long RD IDs (0x0001-0xEFFF, doc/cloud/cojp.org). */
#define IDENTITY_TEMP_LONG_ID_MIN 0x00010000U

/* Load the identity, or create it at the first start (the chip's EUI-64
 * and a new key pair). Before node_mac_init(). */
int identity_init(void);

/* The node's EUI-64 (the stored one, else the chip's). */
void identity_eui64(uint8_t out[IDENTITY_EUI64_LEN]);
void identity_chip_eui64(uint8_t out[IDENTITY_EUI64_LEN]);
void identity_eui64_str(const uint8_t eui64[IDENTITY_EUI64_LEN], char out[IDENTITY_EUI64_STR_LEN]);

/* The hardware model code of this build (cloud: hw-models.ts), 0 unknown. */
uint8_t identity_hw_model(void);

/* TS 103 636-4 4.2.3.2: the Long RD ID until the join server gives one:
 * CRC-32 of the EUI-64, IDENTITY_TEMP_LONG_ID_MIN or above, off the
 * reserved 0xFFFFFFFE / 0xFFFFFFFF. */
uint32_t identity_temp_long_id(void);

/* `DNR-` + 1..12 of [A-Z0-9] (the cloud's DeviceCode). */
bool identity_serial_valid(const char *s);

#if defined(CONFIG_ONRP_NODE_IDENTITY_STORE)

/* A key pair exists. */
bool identity_have(void);
/* The stored EUI-64, if any (identity_eui64() falls back to the chip's). */
bool identity_rec_eui64(uint8_t out[IDENTITY_EUI64_LEN]);
/* "" without one. */
const char *identity_serial(void);
/* Set the serial once: -EEXIST when one is set, -EINVAL a bad one. */
int identity_serial_set(const char *serial);
int identity_public(uint8_t x[IDENTITY_KEY_LEN], uint8_t y[IDENTITY_KEY_LEN]);
/* For the join client only; the caller wipes it. */
int identity_private(uint8_t sk[IDENTITY_KEY_LEN]);
/* onrp_edhoc_fingerprint() of the public key, as 32 hex digits. */
bool identity_fingerprint(char out[IDENTITY_FP_STR_LEN]);
/* The credential (CCS): subject and kid the EUI-64. Its length or an errno. */
int identity_cred(uint8_t *out, size_t cap);
/* A new key pair, the serial cleared: a new device to the network. */
int identity_renew(void);

#else /* !CONFIG_ONRP_NODE_IDENTITY_STORE */

static inline bool identity_have(void)
{
	return false;
}
static inline bool identity_rec_eui64(uint8_t out[IDENTITY_EUI64_LEN])
{
	(void)out;
	return false;
}
static inline const char *identity_serial(void)
{
	return "";
}
static inline int identity_serial_set(const char *serial)
{
	(void)serial;
	return -ENOTSUP;
}
static inline bool identity_fingerprint(char out[IDENTITY_FP_STR_LEN])
{
	(void)out;
	return false;
}
static inline int identity_renew(void)
{
	return -ENOTSUP;
}

#endif /* CONFIG_ONRP_NODE_IDENTITY_STORE */

#endif /* IDENTITY_H_ */
