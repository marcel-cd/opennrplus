// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The device's identity (plan 4.5n, doc/node/guide.org): its EUI-64
 * and, for joining (CONFIG_ONRP_NODE_JOIN), its P-256 key pair — made at
 * the first start, kept in flash ("id/rec": EUI-64, private key, serial),
 * never logged; its fingerprint is what a label and the join server show.
 * The serial is the product's, opaque here: the app checks its format.
 */

#ifndef ONRP_NODE_ID_H_
#define ONRP_NODE_ID_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Identity */

/** The length of an EUI-64 in octets. */
#define ONRP_NODE_EUI64_LEN   8U
/** The length of a coordinate of the public key (P-256) in octets. */
#define ONRP_NODE_KEY_LEN     32U
/** The longest serial, without its end. */
#define ONRP_NODE_SERIAL_MAX  16U
/** The room for the key's fingerprint as text: 32 hex digits and the end. */
#define ONRP_NODE_FP_STR_LEN  33U
/** The room for an EUI-64 as text: 16 hex digits and the end. */
#define ONRP_NODE_EUI_STR_LEN 17U
/** The lowest temporary Long RD ID; the join server gives the ones below. */
#define ONRP_NODE_TEMP_LONG_ID_MIN 0x00010000U

/**
 * The device's EUI-64: the one recorded with its key pair, else the one
 * made from the chip's device ID.
 *
 * @param out  Filled with the 8 octets.
 */
void onrp_node_id_eui64(uint8_t out[ONRP_NODE_EUI64_LEN]);

/**
 * The EUI-64 made from the chip's device ID (a local address).
 *
 * @param out  Filled with the 8 octets.
 */
void onrp_node_id_chip_eui64(uint8_t out[ONRP_NODE_EUI64_LEN]);

/**
 * Writes an EUI-64 as 16 hex digits.
 *
 * @param eui64  The EUI-64.
 * @param out    Filled with the text and its end.
 */
void onrp_node_id_eui64_str(const uint8_t eui64[ONRP_NODE_EUI64_LEN],
			    char out[ONRP_NODE_EUI_STR_LEN]);

/**
 * The Long RD ID a device uses before the join server gives it one: made
 * from its EUI-64.
 *
 * @return The temporary Long RD ID, at least `ONRP_NODE_TEMP_LONG_ID_MIN`.
 */
uint32_t onrp_node_id_temp_long_id(void);

#if defined(CONFIG_ONRP_NODE_JOIN)
/**
 * Whether the device has its key pair. It makes one at its first start
 * and keeps it in flash; it is never logged. With `CONFIG_ONRP_NODE_JOIN`.
 *
 * @return True when it has one.
 */
bool onrp_node_id_have(void);

/**
 * The device's public key: what a join server may know beforehand.
 *
 * @param x  Filled with the x coordinate, 32 octets.
 * @param y  Filled with the y coordinate, 32 octets.
 * @return 0, or a negative errno when it has no key pair.
 */
int onrp_node_id_public(uint8_t x[ONRP_NODE_KEY_LEN], uint8_t y[ONRP_NODE_KEY_LEN]);

/**
 * The fingerprint of the device's public key: what a label and the join
 * server show.
 *
 * @param out  Filled with 32 hex digits and the end.
 * @return True when it has a key pair.
 */
bool onrp_node_id_fingerprint(char out[ONRP_NODE_FP_STR_LEN]);

/**
 * The device's serial: your product's own, its format the app's.
 *
 * @return The serial; "" when none is set.
 */
const char *onrp_node_id_serial(void);

/**
 * Sets the serial, once; it is stored.
 *
 * @param serial  Up to `ONRP_NODE_SERIAL_MAX` characters.
 * @return 0 when stored, `-EEXIST` when one is set.
 */
int onrp_node_id_serial_set(const char *serial);

/**
 * Makes a new key pair and forgets the serial: a new device to every
 * network.
 *
 * @return 0, or a negative errno.
 */
int onrp_node_id_renew(void);
#else /* without joining: no key pair */
static inline bool onrp_node_id_have(void)
{
	return false;
}

static inline const char *onrp_node_id_serial(void)
{
	return "";
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_ID_H_ */
