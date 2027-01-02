// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The pledge's states and timers (pledge.h):
 *
 *   start ─► EDHOC ─message_2─► JOIN ─ok─────────► JOINED
 *              ▲                  │  ─blocked────► REFUSED
 *              │                  └─pending─► PENDING ─due─► JOIN
 *              └─ no answer in reply_ms (attempts times, then FAILED)
 */

#include <errno.h>
#include <string.h>

#include "pledge_priv.h"

/* Trust on first use (K1): the join server's credential by value; a
 * pinned key must be the same. */
static int network_cred(void *user, const struct onrp_edhoc_peer *peer, uint8_t *cred,
			size_t cap, size_t *len)
{
	struct onrp_pledge *p = user;
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	const uint8_t *kid;
	size_t kid_len;

	if (peer->ccs == NULL || peer->ccs_len > cap ||
	    onrp_edhoc_ccs_parse(peer->ccs, peer->ccs_len, x, y, &kid, &kid_len) != 0) {
		return -ENOENT;
	}
	if (p->cfg->pin_x != NULL && (memcmp(x, p->cfg->pin_x, sizeof(x)) != 0 ||
				      memcmp(y, p->cfg->pin_y, sizeof(y)) != 0)) {
		return -EACCES; /* another network */
	}
	memcpy(p->net_x, x, sizeof(x));
	memcpy(p->net_y, y, sizeof(y));
	memcpy(cred, peer->ccs, peer->ccs_len);
	*len = peer->ccs_len;
	return 0;
}

static void end(struct onrp_pledge *p, enum onrp_pledge_state st, int err)
{
	p->state = st;
	p->err = err;
	onrp_edhoc_wipe(&p->edhoc);
	/* Joined: the context stays for the caller (onrp_pledge_oscore(),
	 * the Parameter Update) until onrp_pledge_wipe(). */
	if (st != ONRP_PLEDGE_JOINED) {
		onrp_oscore_wipe(&p->osc);
	}
}

/* A new EDHOC run (attempt counted by the caller). */
static int begin(struct onrp_pledge *p, uint32_t now_ms, uint8_t *out, size_t cap, size_t *len)
{
	onrp_edhoc_wipe(&p->edhoc);
	onrp_oscore_wipe(&p->osc);

	int err = pledge_msg1(p, out, cap, len);

	if (err) {
		*len = 0;
		end(p, ONRP_PLEDGE_FAILED, err);
		return err == -ENOBUFS ? err : 0;
	}
	p->state = ONRP_PLEDGE_EDHOC;
	p->due_ms = now_ms + p->cfg->reply_ms;
	return 0;
}

static int again(struct onrp_pledge *p, uint32_t now_ms, uint8_t *out, size_t cap, size_t *len,
		 int why)
{
	p->err = why;
	if (++p->attempt >= p->cfg->attempts) {
		*len = 0;
		end(p, ONRP_PLEDGE_FAILED, why);
		return 0;
	}
	return begin(p, now_ms, out, cap, len);
}

int onrp_pledge_start(struct onrp_pledge *p, const struct onrp_pledge_cfg *cfg,
		      uint32_t now_ms, uint8_t *out, size_t cap, size_t *len)
{
	memset(p, 0, sizeof(*p));
	*len = 0;
	if (cfg == NULL || cfg->sk == NULL || cfg->cred == NULL || cfg->attempts == 0U ||
	    cfg->reply_ms == 0U || (cfg->pin_x == NULL) != (cfg->pin_y == NULL)) {
		return -EINVAL;
	}
	p->cfg = cfg;
	p->ecfg = (struct onrp_edhoc_cfg){.sk = cfg->sk,
					  .cred = cfg->cred,
					  .cred_len = cfg->cred_len,
					  .kid = cfg->kid,
					  .kid_len = cfg->kid_len,
					  .by_value = true, /* the join server keeps none to look up */
					  .peer_cred = network_cred,
					  .user = p};

	int err = onrp_join_random((uint8_t *)&p->mid, sizeof(p->mid));

	return err ? err : begin(p, now_ms, out, cap, len);
}

/* The Join Response decided it. */
static void answered(struct onrp_pledge *p, uint32_t now_ms)
{
	switch (p->resp.status) {
	case ONRP_COJP_OK:
		end(p, ONRP_PLEDGE_JOINED, 0);
		break;
	case ONRP_COJP_PENDING: {
		uint32_t s = p->resp.retry_after_s != 0U ? p->resp.retry_after_s : 1U;

		if (s > ONRP_PLEDGE_RETRY_MAX_S) {
			s = ONRP_PLEDGE_RETRY_MAX_S;
		}
		p->state = ONRP_PLEDGE_PENDING;
		p->due_ms = now_ms + s * 1000U;
		break;
	}
	default:
		end(p, ONRP_PLEDGE_REFUSED, -EACCES);
		break;
	}
}

int onrp_pledge_rx(struct onrp_pledge *p, const uint8_t *in, size_t in_len, uint32_t now_ms,
		   uint8_t *out, size_t cap, size_t *len)
{
	struct onrp_coap m;
	int err;

	*len = 0;
	if ((p->state != ONRP_PLEDGE_EDHOC && p->state != ONRP_PLEDGE_JOIN) ||
	    onrp_coap_decode(&m, in, in_len) != 0 || m.tkl != sizeof(p->token) ||
	    memcmp(m.token, p->token, sizeof(p->token)) != 0) {
		return 0; /* not an answer to this exchange */
	}
	if (p->state == ONRP_PLEDGE_JOIN) {
		if (pledge_response(p, in, in_len) == 0) {
			answered(p, now_ms);
		}
		return 0; /* not opened: maybe forged, the timer stays */
	}
	if (m.code != ONRP_COAP_CHANGED || m.payload_len == 0U) {
		return 0;
	}
	err = pledge_msg2(p, &m, out, cap, len);
	if (err == -ENOBUFS) {
		return err;
	}
	if (err == -EACCES) {
		*len = 0;
		end(p, ONRP_PLEDGE_FAILED, err);
		return 0;
	}
	if (err) {
		return again(p, now_ms, out, cap, len, err);
	}
	p->state = ONRP_PLEDGE_JOIN;
	p->due_ms = now_ms + p->cfg->reply_ms;
	return 0;
}

int onrp_pledge_tick(struct onrp_pledge *p, uint32_t now_ms, uint8_t *out, size_t cap,
		     size_t *len)
{
	*len = 0;
	if ((p->state != ONRP_PLEDGE_EDHOC && p->state != ONRP_PLEDGE_JOIN &&
	     p->state != ONRP_PLEDGE_PENDING) ||
	    (int32_t)(now_ms - p->due_ms) < 0) {
		return 0;
	}
	if (p->state == ONRP_PLEDGE_PENDING) {
		int err = pledge_request(p, out, cap, len);

		if (err == -ENOBUFS) {
			return err;
		}
		if (err) {
			return again(p, now_ms, out, cap, len, err);
		}
		p->state = ONRP_PLEDGE_JOIN;
		p->due_ms = now_ms + p->cfg->reply_ms;
		return 0;
	}
	return again(p, now_ms, out, cap, len, -ETIMEDOUT);
}

uint32_t onrp_pledge_due(const struct onrp_pledge *p)
{
	return p->due_ms;
}

enum onrp_pledge_state onrp_pledge_state(const struct onrp_pledge *p)
{
	return p->state;
}

int onrp_pledge_error(const struct onrp_pledge *p)
{
	return p->err;
}

const struct onrp_cojp_resp *onrp_pledge_response(const struct onrp_pledge *p)
{
	return &p->resp;
}

int onrp_pledge_network_key(const struct onrp_pledge *p, uint8_t x[ONRP_JOIN_P256_LEN],
			    uint8_t y[ONRP_JOIN_P256_LEN])
{
	if (p->state != ONRP_PLEDGE_JOINED) {
		return -EAGAIN;
	}
	memcpy(x, p->net_x, ONRP_JOIN_P256_LEN);
	memcpy(y, p->net_y, ONRP_JOIN_P256_LEN);
	return 0;
}

const char *onrp_pledge_state_str(enum onrp_pledge_state s)
{
	static const char *const names[] = {"idle",   "edhoc",   "join",  "pending",
					    "joined", "refused", "failed"};

	return (unsigned int)s < sizeof(names) / sizeof(names[0]) ? names[s] : "?";
}

void onrp_pledge_wipe(struct onrp_pledge *p)
{
	onrp_edhoc_wipe(&p->edhoc);
	onrp_oscore_wipe(&p->osc);
	memset(p, 0, sizeof(*p));
}

const struct onrp_oscore *onrp_pledge_oscore(const struct onrp_pledge *p)
{
	return p->state == ONRP_PLEDGE_JOINED ? &p->osc : NULL;
}
