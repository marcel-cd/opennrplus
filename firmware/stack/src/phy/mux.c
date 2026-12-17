// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One radio, two users (<onrp/phy/mux.h>): the operations — handles
 * mapped, the time checked against the other user's (an overlap is a
 * bug), events and HARQ requests back to their owner. The plain getters and setters
 * are in mux_ctrl.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/phy/mux.h>

#include "mux_priv.h"

/* ---- Table ------------------------------------------------------------------- */

struct onrp_phy_mux_op *mux_op_by_id(struct onrp_phy_mux *m, uint32_t id)
{
	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS; i++) {
		if (m->op[i].used && m->op[i].id == id) {
			return &m->op[i];
		}
	}
	return NULL;
}

static struct onrp_phy_mux_op *by_handle(struct onrp_phy_mux *m, uint8_t u, uint32_t handle)
{
	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS; i++) {
		struct onrp_phy_mux_op *o = &m->op[i];

		if (o->used && o->user == u && o->handle == handle) {
			return o;
		}
	}
	return NULL;
}

/* A free entry with a fresh radio handle (never 0 or ONRP_PHY_HANDLE_ALL). */
struct onrp_phy_mux_op *mux_op_new(struct onrp_phy_mux *m, uint8_t u, uint32_t handle)
{
	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS; i++) {
		struct onrp_phy_mux_op *o = &m->op[i];

		if (o->used) {
			continue;
		}
		do {
			m->next_id++;
		} while (m->next_id == 0 || m->next_id == ONRP_PHY_HANDLE_ALL ||
			 mux_op_by_id(m, m->next_id) != NULL);
		*o = (struct onrp_phy_mux_op){.used = true, .user = u, .handle = handle,
					      .id = m->next_id};
		return o;
	}
	m->stats.full++;
	return NULL;
}

/* ---- The other user's time ------------------------------------------------------ */

static uint32_t radio_gap(struct onrp_phy_mux *m)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(m->radio);

	return c->timing_valid ? c->timing[onrp_phy_profile(m->radio)].gap : 0;
}

/* An operation of user u holding the radio [from, end) overlaps one of the
 * other user, the radio's gap included (rule T3: a bug, -EBUSY). end 0
 * (start "now"): the radio decides. */
static int admit(struct onrp_phy_mux *m, uint8_t u, uint64_t from, uint64_t end)
{
	uint32_t gap = radio_gap(m);

	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS && end != 0; i++) {
		const struct onrp_phy_mux_op *o = &m->op[i];

		if (o->used && !o->cancelling && o->user != u && o->end != 0 &&
		    from < o->end + gap && o->from < end + gap) {
			m->stats.overlaps++;
			return -EBUSY;
		}
	}
	return 0;
}

/* An entry for the caller's new operation, its time admitted; NULL and
 * *err if not. */
static struct onrp_phy_mux_op *take(struct onrp_phy *phy, uint32_t handle, uint64_t from,
				    uint64_t end, int *err)
{
	struct onrp_phy_mux_user *us = phy->ctx;
	struct onrp_phy_mux *m = us->mux;
	struct onrp_phy_mux_op *o = NULL;
	unsigned int key;

	*err = 0;
	if (!m->radio_up) {
		*err = -EAGAIN;
		return NULL;
	}
	/* Whole against the responder, which takes entries too. */
	key = mux_lock(m);
	if (by_handle(m, us->ix, handle) != NULL) {
		*err = -EINVAL; /* the handle is in use (port: unique while not done) */
	} else {
		*err = admit(m, us->ix, from, end);
	}
	if (*err == 0) {
		o = mux_op_new(m, us->ix, handle);
		*err = o == NULL ? -ENOMEM : 0;
	}
	if (o != NULL) {
		o->from = from;
		o->end = end;
	}
	mux_unlock(m, key);
	return o;
}

/* ---- Operations ----------------------------------------------------------------- */

static uint64_t tx_end(const struct onrp_phy_mux *m, const struct onrp_phy_tx *tx)
{
	struct onrp_phy_plcf h;

	if (tx->start_time == 0 || onrp_phy_tx_plcf(tx, onrp_phy_network_id(m->radio),
						    onrp_phy_short_id(m->radio), &h) != 0) {
		return 0;
	}
	return tx->start_time + (uint64_t)h.subslots * ONRP_PHY_SUBSLOT_TICKS;
}

int mux_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx)
{
	struct onrp_phy_mux *m = ((struct onrp_phy_mux_user *)phy->ctx)->mux;
	int err;

	if (tx == NULL) {
		return -EINVAL;
	}

	uint64_t end = tx_end(m, tx);
	uint64_t from = end != 0 ? tx->start_time - tx->lbt_period : 0; /* LBT listens first */
	struct onrp_phy_mux_op *o = take(phy, tx->handle, from, end, &err);

	if (o == NULL) {
		return err;
	}

	struct onrp_phy_tx t = *tx;

	t.handle = o->id;
	err = onrp_phy_tx(m->radio, &t);
	o->used = err == 0;
	return err;
}

int mux_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx)
{
	struct onrp_phy_mux *m = ((struct onrp_phy_mux_user *)phy->ctx)->mux;
	int err;

	if (rx == NULL) {
		return -EINVAL;
	}

	uint64_t end = rx->start_time != 0 ? rx->start_time + rx->duration : 0;
	struct onrp_phy_mux_op *o = take(phy, rx->handle, rx->start_time, end, &err);

	if (o == NULL) {
		return err;
	}

	struct onrp_phy_rx r = *rx;

	r.handle = o->id;
	err = onrp_phy_rx(m->radio, &r);
	o->used = err == 0;
	return err;
}

int mux_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi)
{
	struct onrp_phy_mux *m = ((struct onrp_phy_mux_user *)phy->ctx)->mux;
	int err;

	if (rssi == NULL) {
		return -EINVAL;
	}

	uint64_t len = (uint64_t)rssi->subslots * ONRP_PHY_SUBSLOT_TICKS;
	uint64_t end = rssi->start_time != 0 ? rssi->start_time + len : 0;
	struct onrp_phy_mux_op *o = take(phy, rssi->handle, rssi->start_time, end, &err);

	if (o == NULL) {
		return err;
	}

	struct onrp_phy_rssi r = *rssi;

	r.handle = o->id;
	err = onrp_phy_rssi(m->radio, &r);
	o->used = err == 0;
	return err;
}

static void cancel_one(struct onrp_phy_mux *m, struct onrp_phy_mux_op *o)
{
	if (!o->cancelling) {
		o->cancelling = true;
		(void)onrp_phy_cancel(m->radio, o->id);
	}
}

int mux_cancel(struct onrp_phy *phy, uint32_t handle)
{
	struct onrp_phy_mux_user *us = phy->ctx;
	struct onrp_phy_mux *m = us->mux;

	if (handle != ONRP_PHY_HANDLE_ALL) {
		struct onrp_phy_mux_op *o = by_handle(m, us->ix, handle);

		if (o == NULL) {
			return -ENOENT;
		}
		cancel_one(m, o);
		return 0;
	}
	/* Only this user's: the other one's go on. */
	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS; i++) {
		if (m->op[i].used && m->op[i].user == us->ix) {
			cancel_one(m, &m->op[i]);
		}
	}
	return 0;
}

/* ---- From the radio -------------------------------------------------------------- */

void mux_evt(struct onrp_phy *radio, const struct onrp_phy_evt *evt, void *arg)
{
	struct onrp_phy_mux *m = arg;
	struct onrp_phy_mux_op *o = mux_op_by_id(m, evt->handle);

	(void)radio;
	if (o == NULL) {
		m->stats.stray++;
		return;
	}

	struct onrp_phy_mux_user *us = &m->user[o->user];

	m->evt = *evt;
	m->evt.handle = o->handle;
	if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		o->used = false; /* before: the user may reuse the handle at once */
	}
	onrp_phy_deliver(&us->phy, &m->evt);
}

bool mux_harq(struct onrp_phy *radio, const struct onrp_phy_harq_req *req,
	      struct onrp_phy_tx *resp, void *arg)
{
	struct onrp_phy_mux *m = arg;
	const struct onrp_phy_mux_op *rx = mux_op_by_id(m, req->handle);

	(void)radio;
	if (rx == NULL || m->user[rx->user].harq_fn == NULL) {
		return false;
	}

	struct onrp_phy_mux_user *us = &m->user[rx->user];
	struct onrp_phy_harq_req r = *req;

	r.handle = rx->handle;
	if (!us->harq_fn(&us->phy, &r, resp, us->harq_user)) {
		return false;
	}

	/* The response is the owner's, in its own block: no priority check,
	 * but its time counts against the other user's next operations. */
	struct onrp_phy_mux_op *o = mux_op_new(m, us->ix, resp->handle);

	if (o == NULL) {
		return false;
	}

	struct onrp_phy_tx t = *resp;

	t.start_time = resp->start_time != 0 ? resp->start_time : req->resp_time;
	o->from = t.start_time;
	o->end = tx_end(m, &t);
	resp->handle = o->id;
	return true;
}
