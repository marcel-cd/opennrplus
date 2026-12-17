// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The EDHOC context: set-up, the results after the exchange (peer
 * credential, connection identifier, EDHOC_Exporter, OSCORE
 * parameters) and wiping.
 */

#include <errno.h>
#include <string.h>

#include "edhoc_priv.h"

int onrp_edhoc_init(struct onrp_edhoc *e, bool initiator, const struct onrp_edhoc_cfg *cfg,
		    const uint8_t *c_own, size_t c_own_len)
{
	memset(e, 0, sizeof(*e));
	if (cfg == NULL || cfg->sk == NULL || cfg->cred == NULL || cfg->peer_cred == NULL ||
	    cfg->cred_len == 0U || cfg->cred_len > ONRP_EDHOC_CRED_MAX ||
	    cfg->kid_len > ONRP_EDHOC_KID_MAX || c_own_len == 0U ||
	    c_own_len > ONRP_EDHOC_CID_MAX) {
		return -EINVAL;
	}
	e->cfg = cfg;
	e->initiator = initiator;
	memcpy(e->c_own, c_own, c_own_len);
	e->c_own_len = (uint8_t)c_own_len;
	e->state = ST_NEW;
	return 0;
}

void onrp_edhoc_set_ephemeral(struct onrp_edhoc *e, const uint8_t sk[ONRP_JOIN_P256_LEN])
{
	memcpy(e->eph_sk, sk, ONRP_JOIN_P256_LEN);
	e->eph_given = true;
}

void onrp_edhoc_set_suites(struct onrp_edhoc *e, const uint8_t *suites_i, size_t len)
{
	e->suites_i = suites_i;
	e->suites_len = len;
}

bool onrp_edhoc_done(const struct onrp_edhoc *e)
{
	return e->state == ST_DONE;
}

const uint8_t *onrp_edhoc_peer_cred(const struct onrp_edhoc *e, size_t *len)
{
	*len = onrp_edhoc_done(e) ? e->peer_cred_len : 0U;
	return *len ? e->peer_cred : NULL;
}

const uint8_t *onrp_edhoc_peer_cid(const struct onrp_edhoc *e, size_t *len)
{
	*len = onrp_edhoc_done(e) ? e->c_peer_len : 0U;
	return *len ? e->c_peer : NULL;
}

int onrp_edhoc_exporter(const struct onrp_edhoc *e, uint8_t label, const uint8_t *ctx,
			size_t ctx_len, uint8_t *out, size_t len)
{
	uint8_t prk_exporter[ONRP_JOIN_HASH_LEN];

	if (!onrp_edhoc_done(e)) {
		return -EBADMSG;
	}

	/* PRK_exporter = EDHOC_KDF(PRK_out, 10, h'', hash_length) */
	int err = edhoc_kdf(e->prk_out, 10, NULL, 0, prk_exporter, sizeof(prk_exporter));

	if (err == 0) {
		err = edhoc_kdf(prk_exporter, label, ctx, ctx_len, out, len);
	}
	memset(prk_exporter, 0, sizeof(prk_exporter));
	return err;
}

int onrp_edhoc_oscore(const struct onrp_edhoc *e, uint8_t secret[16], uint8_t salt[8])
{
	int err = onrp_edhoc_exporter(e, 0, NULL, 0, secret, 16);

	return err ? err : onrp_edhoc_exporter(e, 1, NULL, 0, salt, 8);
}

void onrp_edhoc_wipe(struct onrp_edhoc *e)
{
	const struct onrp_edhoc_cfg *cfg = e->cfg;
	uint8_t state = e->state;

	memset(e, 0, sizeof(*e));
	e->cfg = cfg;
	e->state = state;
}
