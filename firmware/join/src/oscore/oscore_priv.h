// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* OSCORE internals shared by oscore*.c (not an API). */

#ifndef ONRP_JOIN_OSCORE_PRIV_H_
#define ONRP_JOIN_OSCORE_PRIV_H_

#include <onrp/join/oscore.h>

#define AAD_MAX (13U + 2U + 4U + 1U + ONRP_OSCORE_ID_MAX + 1U + ONRP_OSCORE_PIV_MAX + 1U)

/* The nonce (RFC 8613 5.2) of a Partial IV and the ID it belongs to. */
void oscore_nonce(const struct onrp_oscore *o, const uint8_t *id, size_t id_len,
		  const uint8_t *piv, size_t piv_len, uint8_t nonce[ONRP_JOIN_AEAD_NONCE]);
/* Enc_structure with external_aad = [1, [10], h'kid', h'piv', h''] (5.4). */
int oscore_aad(const uint8_t *kid, size_t kid_len, const uint8_t *piv, size_t piv_len,
	       uint8_t *out, size_t cap);
/* The value of an OSCORE option: Partial IV and kid (6.1). */
int oscore_opt_parse(const uint8_t *val, size_t len, const uint8_t **piv, size_t *piv_len,
		     const uint8_t **kid, size_t *kid_len, bool *has_kid);
/* Replay window (7.4): may this SSN be taken; take it. */
bool oscore_replay_ok(const struct onrp_oscore *o, uint64_t ssn);
void oscore_replay_take(struct onrp_oscore *o, uint64_t ssn);

#endif /* ONRP_JOIN_OSCORE_PRIV_H_ */
