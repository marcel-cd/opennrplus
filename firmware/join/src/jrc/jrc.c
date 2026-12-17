// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server (jrc.h): its sessions, one per pledge in the middle of
 * a join, and which request goes where.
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
	    cfg->session_ms == 0U) {
		return -EINVAL;
	}
	j->cfg = cfg;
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

static bool live(const struct onrp_jrc *j, const struct onrp_jrc_session *s, uint32_t now_ms)
{
	return s->used && (uint32_t)(now_ms - s->last_ms) < j->cfg->session_ms;
}

void jrc_free(struct onrp_jrc_session *s)
{
	onrp_edhoc_wipe(&s->edhoc);
	onrp_oscore_wipe(&s->osc);
	memset(s, 0, sizeof(*s));
}

struct onrp_jrc_session *jrc_find(struct onrp_jrc *j, uint64_t peer, uint32_t now_ms)
{
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		struct onrp_jrc_session *s = &j->s[i];

		if (live(j, s, now_ms) && s->peer == peer) {
			s->last_ms = now_ms;
			return s;
		}
	}
	return NULL;
}

struct onrp_jrc_session *jrc_take(struct onrp_jrc *j, uint64_t peer, uint32_t now_ms)
{
	struct onrp_jrc_session *s = jrc_find(j, peer, now_ms);

	for (size_t i = 0; s == NULL && i < ONRP_JRC_SESSIONS; i++) {
		if (!live(j, &j->s[i], now_ms)) {
			s = &j->s[i];
		}
	}
	if (s != NULL) {
		jrc_free(s);
		s->used = true;
		s->peer = peer;
		s->last_ms = now_ms;
		s->node.peer = peer;
	}
	return s;
}

void jrc_event(const struct onrp_jrc *j, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	if (j->cfg->event != NULL) {
		j->cfg->event(j->cfg->user, peer, ev, err);
	}
}

int onrp_jrc_rx(struct onrp_jrc *j, uint64_t peer, const uint8_t *in, size_t len,
		uint32_t now_ms, uint8_t *out, size_t cap, size_t *out_len)
{
	struct onrp_coap m;
	struct onrp_jrc_session *s;

	*out_len = 0;
	if (onrp_coap_decode(&m, in, len) != 0 || m.code != ONRP_COAP_POST) {
		jrc_event(j, peer, ONRP_JRC_EV_STRAY, -EBADMSG);
		return 0;
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) == NULL) {
		if (!onrp_cojp_is_edhoc_path(&m)) {
			jrc_event(j, peer, ONRP_JRC_EV_STRAY, -ENOENT);
			return 0;
		}
		return jrc_msg1(j, peer, &m, now_ms, out, cap, out_len);
	}
	s = jrc_find(j, peer, now_ms);
	if (s == NULL) {
		jrc_event(j, peer, ONRP_JRC_EV_STRAY, -ESRCH);
		return 0;
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_EDHOC) != NULL) {
		return jrc_msg3(j, s, in, len, out, cap, out_len);
	}
	if (!s->oscore) {
		jrc_event(j, peer, ONRP_JRC_EV_STRAY, -EPROTO);
		return 0;
	}
	return jrc_join(j, s, in, len, out, cap, out_len);
}

void onrp_jrc_drop(struct onrp_jrc *j, uint64_t peer)
{
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		if (j->s[i].used && j->s[i].peer == peer) {
			jrc_free(&j->s[i]);
		}
	}
}

unsigned int onrp_jrc_active(const struct onrp_jrc *j, uint32_t now_ms)
{
	unsigned int n = 0;

	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		n += live(j, &j->s[i], now_ms) ? 1U : 0U;
	}
	return n;
}

void onrp_jrc_wipe(struct onrp_jrc *j)
{
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		jrc_free(&j->s[i]);
	}
}
