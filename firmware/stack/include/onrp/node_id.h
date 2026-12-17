// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The device's identity (doc/node/guide.org): its EUI-64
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

/** The length of an EUI-64 in bytes. */
#define ONRP_NODE_EUI64_LEN           8U
/** The length of a coordinate of the public key (P-256) in bytes. */
#define ONRP_NODE_PUBLIC_KEY_LEN      32U
/** The longest serial: its length in characters, without its end (a 0 byte). */
#define ONRP_NODE_SERIAL_LEN_MAX      16U
/** The room for the key's fingerprint as text: 32 hex digits and the end. */
#define ONRP_NODE_FINGERPRINT_STR_LEN 33U
/** The room for an EUI-64 as text: 16 hex digits and the end. */
#define ONRP_NODE_EUI64_STR_LEN       17U
/** The lowest temporary Long RD ID; the join server gives the ones below. */
#define ONRP_NODE_TEMP_LONG_ID_MIN 0x00010000U

/**
 * The device's EUI-64: its unique 64-bit name, the same in every network.
 * The cloud lists a device by it. It is made from the chip's device ID at
 * the first start and kept with the key pair.
 *
 * @param eui64 Where the 8 bytes are written. Must not be NULL.
 */
void onrp_node_id_eui64(uint8_t eui64[ONRP_NODE_EUI64_LEN]);

/**
 * The EUI-64 made from the chip's device ID (a local address).
 *
 * @param eui64 Where the 8 bytes are written.
 */
void onrp_node_id_chip_eui64(uint8_t eui64[ONRP_NODE_EUI64_LEN]);

/**
 * Writes an EUI-64 as 16 hex digits.
 *
 * @param eui64  The EUI-64.
 * @param text   Where the text is written, with its end (a 0 byte).
 */
void onrp_node_id_eui64_str(const uint8_t eui64[ONRP_NODE_EUI64_LEN],
			    char text[ONRP_NODE_EUI64_STR_LEN]);

/**
 * The Long RD ID a device uses until it has joined: made from its EUI-64.
 * Joining replaces it with the one the network gives.
 *
 * @return The temporary Long RD ID, `ONRP_NODE_TEMP_LONG_ID_MIN` or
 *         higher.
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
 * The device's public key, to register the device with a network before
 * it joins. The private key never leaves the device.
 *
 * @param x  Where the key's x coordinate is written, 32 bytes.
 * @param y  Where the key's y coordinate is written, 32 bytes.
 * @return 0, or `-ENOENT` when it has no key pair.
 */
int onrp_node_id_public(uint8_t x[ONRP_NODE_PUBLIC_KEY_LEN], uint8_t y[ONRP_NODE_PUBLIC_KEY_LEN]);

/**
 * The fingerprint of the device's public key: a short form to print on a
 * label. The cloud shows the same for a device that asks to join, so an
 * operator can compare the two.
 *
 * @param text Where the 32 hex digits are written, with the end (a 0 byte).
 * @return True when it has a key pair; false: `text` is not filled.
 */
bool onrp_node_id_fingerprint(char text[ONRP_NODE_FINGERPRINT_STR_LEN]);

/**
 * The device's serial: your product's own, its format the app's.
 *
 * @return The serial; "" when none is set.
 */
const char *onrp_node_id_serial(void);

/**
 * Sets the device's serial, once, at production. It is kept in flash
 * with the key pair; the network does not use it.
 *
 * @param serial  1 to `ONRP_NODE_SERIAL_LEN_MAX` characters, in your
 *                product's own format.
 * @return 0 when stored, else a negative errno of the flash.
 * @retval -EEXIST  A serial is set already; only `onrp_node_id_renew()`
 *                  removes it.
 * @retval -EINVAL  NULL, empty or too long.
 * @retval -ENOENT  The device has no key pair yet.
 */
int onrp_node_id_serial_set(const char *serial);

/**
 * Makes a new key pair and forgets the serial: every network sees a new
 * device and has to let it in again. For a device that changes hands.
 *
 * @return 0, else a negative errno of the flash.
 * @retval -ENOENT  The device has no key pair yet.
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
