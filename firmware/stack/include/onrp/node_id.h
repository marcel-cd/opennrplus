// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The device's identity (plan 4.5n, doc/developer/node.org): its EUI-64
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

#define ONRP_NODE_EUI64_LEN   8U
#define ONRP_NODE_KEY_LEN     32U /* a P-256 private key, a coordinate */
#define ONRP_NODE_SERIAL_MAX  16U
#define ONRP_NODE_FP_STR_LEN  33U /* a 16-octet fingerprint as hex, NUL */
#define ONRP_NODE_EUI_STR_LEN 17U /* 16 hex digits, NUL */
/* The lowest temporary Long RD ID (below: the join server's block). */
#define ONRP_NODE_TEMP_LONG_ID_MIN 0x00010000U

/* The EUI-64: the recorded one (joining), else the chip's — IEEE 802c
 * SLAP, local, from the device ID. */
void onrp_node_id_eui64(uint8_t out[ONRP_NODE_EUI64_LEN]);
void onrp_node_id_chip_eui64(uint8_t out[ONRP_NODE_EUI64_LEN]);
void onrp_node_id_eui64_str(const uint8_t eui64[ONRP_NODE_EUI64_LEN],
			    char out[ONRP_NODE_EUI_STR_LEN]);
/* The Long RD ID before the join server gives one (TS 103 636-4
 * 4.2.3.2): from the EUI-64, never the backend or broadcast address. */
uint32_t onrp_node_id_temp_long_id(void);

#if defined(CONFIG_ONRP_NODE_JOIN)
/* The key pair. */
bool onrp_node_id_have(void);
int onrp_node_id_public(uint8_t x[ONRP_NODE_KEY_LEN], uint8_t y[ONRP_NODE_KEY_LEN]);
bool onrp_node_id_fingerprint(char out[ONRP_NODE_FP_STR_LEN]);
/* The serial: "" none; set once (-EEXIST), stored. */
const char *onrp_node_id_serial(void);
int onrp_node_id_serial_set(const char *serial);
/* A new key pair (and no serial): a new device to the network. */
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
