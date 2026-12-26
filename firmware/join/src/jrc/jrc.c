// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server (jrc.h): its set-up, and which request goes where.
 */

#include <errno.h>
#include <string.h>

#include "jrc_priv.h"

/*
 * A pledge sends its credential by value (doc/join/protocol.org): a CCS
 * whose kid is its EUI-64. Taken here before the pledge proved its key
 * (RFC 9528 permits it); the admission comes after message_3 (admit()).
 */
static int pledge_cred(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred, size_t cap,
		       size_t *len)
{
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	const uint8_t *kid;
	size_t kid_len;

	(void)user;
	if (peer->ccs == NULL) {
		return -ENOENT; /* by kid: this join server keeps no credential to look up */
	}
	if (peer->ccs_len > cap ||
	    onrp_edhoc_ccs_parse(peer->ccs, peer->ccs_len, x, y, &kid, &kid_len) != 0 ||
	    kid_len != ONRP_JRC_EUI64_LEN) {
		return -EPERM;
	}
	memcpy(cred, peer->ccs, peer->ccs_len);
	*len = peer->ccs_len;
	return 0;
}

int onrp_jrc_init(struct onrp_jrc *j, const struct onrp_jrc_cfg *cfg)
{
	memset(j, 0, sizeof(*j));
	if (cfg == NULL || cfg->admit == NULL || cfg->sk == NULL || cfg->cred == NULL ||
	    cfg->waiting == NULL || cfg->n_waiting == 0U || cfg->session_ms == 0U || cfg->unproven_ms == 0U) {
		return -EINVAL;
	}
	j->cfg = cfg;
	j->w = cfg->waiting;
	memset(j->w, 0, cfg->n_waiting * sizeof(j->w[0]));
	j->ecfg = (struct onrp_edhoc_cfg){.sk = cfg->sk,
					  .cred = cfg->cred,
					  .cred_len = cfg->cred_len,
					  .kid = cfg->kid,
					  .kid_len = cfg->kid_len,
					  .by_value = true, /* a first join pins it */
					  .peer_cred = pledge_cred,
					  .user = j};
	return onrp_join_random((uint8_t *)&j->mid, sizeof(j->mid));
}

void jrc_event(const struct onrp_jrc *j, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	if (j->cfg->event != NULL) {
		j->cfg->event(j->cfg->user, peer, ev, err);
	}
}

static int stray(const struct onrp_jrc *j, uint64_t peer, int err)
{
	jrc_event(j, peer, ONRP_JRC_EV_STRAY, err);
	return 0;
}

int onrp_jrc_rx(struct onrp_jrc *j, uint64_t via, uint64_t peer, const uint8_t *in, size_t len,
		uint32_t now_ms, uint8_t *out, size_t cap, size_t *out_len)
{
	const struct jrc_from f = {.via = via, .peer = peer, .now_ms = now_ms};
	struct onrp_jrc_waiting *w;
	struct onrp_jrc_session *s;
	struct onrp_coap m;
	const uint8_t *kid;
	size_t kid_len;

	*out_len = 0;
	(void)onrp_jrc_sweep(j, now_ms); /* a run whose time is over is no run any more */
	if (onrp_coap_decode(&m, in, len) != 0 || m.code != ONRP_COAP_POST) {
		return stray(j, peer, -EBADMSG);
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) == NULL) {
		return onrp_cojp_is_edhoc_path(&m) ? jrc_msg1(j, &f, &m, out, cap, out_len)
						   : stray(j, peer, -ENOENT);
	}
	/* The kid is the C_R this join server gave the run (RFC 9528 A.1):
	 * which of the pledge's runs, whatever path it takes now. */
	if (onrp_oscore_request_kid(in, len, &kid, &kid_len) != 0 || kid_len != 1U) {
		return stray(j, peer, -EBADMSG);
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_EDHOC) != NULL) {
		w = jrc_wait_find(j, &f, kid[0]);
		return w != NULL ? jrc_msg3(j, &f, w, in, len, out, cap, out_len)
				 : stray(j, peer, -ESRCH);
	}
	s = jrc_session_find(j, &f, kid[0]);
	return s != NULL ? jrc_again(j, &f, s, in, len, out, cap, out_len)
			 : stray(j, peer, -ESRCH);
}
