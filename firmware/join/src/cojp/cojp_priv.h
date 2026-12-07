// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The CoJP codec's internals (cojp.c, cojp_update.c; not an API). */

#ifndef ONRP_JOIN_COJP_PRIV_H_
#define ONRP_JOIN_COJP_PRIV_H_

#include <stdint.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

/* Join Response / Parameter Update keys: a wire contract, never
 * renumbered (doc/cloud/cojp.org). */
enum {
	K_STATUS = 1,
	K_MAC_INTEGRITY_KEY = 2,
	K_MAC_CIPHER_KEY = 3,
	K_NETWORK_ID = 4,
	K_ISSUED_AT = 8,
	K_RETRY_AFTER_S = 10,
	K_LONG_RD_ID = 11,
	K_REASON = 13,
	K_CFG = 14,
	K_KEY_INDEX = 15,         /* the MAC keys' Key Index (K2) */
	KC_REPORT_INTERVAL_S = 1, /* inside cfg */
	KC_MAC_CFG = 2,           /* inside cfg: onrp.cfg.MacConfig (4.5d-3c) */
	K_SEAL = 16,              /* update: seal with K_KEY_INDEX now (K2) */
	KQ_HW_MODEL = 15,         /* Join Request */
};

int cojp_get_key(struct onrp_cbor_r *r, uint8_t out[ONRP_COJP_KEY_LEN]);
int cojp_get_u32(struct onrp_cbor_r *r, uint32_t *out);
/* A Key Index (0..3, TS 103 636-4 6.4.3.1). */
int cojp_get_key_index(struct onrp_cbor_r *r, uint8_t *out);

#endif /* ONRP_JOIN_COJP_PRIV_H_ */
