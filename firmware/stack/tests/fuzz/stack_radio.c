// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fuzz_stack.c: a frame from a stranger arrives at a node's radio
 * (stack.h). The frame is not put on the simulator's medium — it would
 * collide with the network's own, and a run would test jamming — but
 * handed to the radio as the simulator's backend hands over a reception
 * (sim/src/sim_rx.c): in a window the radio has open, the header two
 * symbols after its start (the radio's filters, the HARQ responder),
 * the payload at its end, each as the radio would give it. While it
 * arrives the radio hears nothing else; a transmission of its own or the
 * window's end loses it. The checks of stack_check.c stand right around
 * the two moments the stack sees the frame.
 *
 * A node with its link listens for a millisecond or two around its
 * appointments and is deaf in between, most of the time. So a frame
 * waits for the radio: with no window open or planned, the network runs
 * on until the radio plans its next one, and the frame comes at that
 * window's start.
 */

#include <string.h>

#include <sanitizer/asan_interface.h>

#include <onrp/node_adv.h>

#include "../../sim/src/sim_priv.h"
#include "fuzz_common.h"
#include "stack.h"

#define NOT_ON_AIR UINT16_MAX /* the lock's place on the medium: none */
/* How long a frame waits for the radio to listen: longer than the longest
 * time a started node of this network has no window (below 2 s, a router
 * that searches its parent). A radio without one for so long is off. */
#define WAIT_MS    2000U

struct onrp_mac *stack_radio_mac(int node, uint32_t handle)
{
	struct onrp_node *n = &stack.node[node].dev;

	if (!n->cfg.may_route || n->cfg.role == ONRP_NODE_ROLE_SINK) {
		return n->pt != NULL ? n->pt : n->ft;
	}
	/* Two instances on one radio: the multiplexer knows whose it is. */
	for (unsigned int i = 0; i < ONRP_PHY_MUX_OPS; i++) {
		if (n->mux.op[i].used && n->mux.op[i].id == handle) {
			return n->mux.op[i].user == 0 ? n->pt : n->ft;
		}
	}
	return NULL;
}

/* The n-th reception window the radio has, the earliest first; -1 none. */
static int window(const struct sim_node *r, uint8_t n)
{
	int ix[SIM_MAX_OPS], count = 0;

	for (int i = 0; i < SIM_MAX_OPS; i++) {
		const struct sim_op *o = &r->ops[i];
		int k = count;

		if (o->kind != SIM_OP_RX || o->closing || o->end <= r->w->now) {
			continue;
		}
		while (k > 0 && r->ops[ix[k - 1]].start > o->start) {
			ix[k] = ix[k - 1];
			k--;
		}
		ix[k] = i;
		count++;
	}
	return count != 0 ? ix[n % count] : -1;
}

/* The same, after the network ran on until the radio has one, a
 * millisecond at a time: every window of this network is planned or open
 * for longer than that, so none is passed by. -1: none within WAIT_MS. */
static int window_wait(const struct sim_node *r, uint8_t n)
{
	int ix = window(r, n);

	for (uint32_t ms = 0; ix < 0 && ms < WAIT_MS; ms++) {
		onrp_sim_run_for(&stack.w, STACK_MS(1));
		ix = window(r, n);
	}
	return ix;
}

static bool sending(const struct sim_node *r)
{
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		if (r->ops[i].kind == SIM_OP_TX && r->ops[i].active) {
			return true;
		}
	}
	return false;
}

/* The radio is still on this frame, in the window it began in. */
static bool on_frame(const struct sim_node *r, int ix, uint32_t gen)
{
	const struct sim_op *o = &r->ops[ix];

	return r->lock.active && r->lock.tx == NOT_ON_AIR && r->lock.tx_id == stack.frame_id &&
	       o->kind == SIM_OP_RX && o->gen == gen && o->active;
}

static void event(struct onrp_phy_evt *e, enum onrp_phy_evt_type type, const struct sim_node *r,
		  uint32_t handle, uint64_t stf, const struct sim_quality *q)
{
	memset(e, 0, offsetof(struct onrp_phy_evt, rx) + offsetof(struct onrp_phy_rx_info, data));
	e->type = type;
	e->handle = handle;
	e->time = sim_now_local(r);
	e->rx.stf_time = sim_local(r, stf);
	e->rx.rssi_2 = q->rssi_q1;
	e->rx.snr = q->snr_q2;
}

/* What the radio drops without a word (sim_rx.c): another network,
 * another receiver, and a header that asks for feedback in continuous RX. */
static bool filtered(const struct sim_node *r, const struct sim_op *o, const struct onrp_phy_plcf *h)
{
	return (!o->rx.any_network && h->short_network_id != (r->network_id & 0xFFU)) ||
	       (o->rx.filter != 0 && h->type == ONRP_PHY_PLCF_TYPE_2 &&
		h->receiver_id != o->rx.filter && h->receiver_id != ONRP_PHY_SHORT_ID_BROADCAST) ||
	       (o->rx.mode == ONRP_PHY_RX_CONTINUOUS && h->type == ONRP_PHY_PLCF_TYPE_2 &&
		h->format == ONRP_PHY_FMT_HARQ);
}

bool stack_radio_rx(const struct stack_frame *f, bool *any_member)
{
	static struct onrp_phy_evt e;
	static struct sim_tx t; /* the frame as the HARQ path names it: its start, its number */
	struct onrp_sim *w = &stack.w;
	struct sim_node *r = &w->node[f->node];
	const bool weak = (f->flags & STACK_F_WEAK) != 0;
	const struct sim_quality q = {.rssi_q1 = weak ? -190 : -110, .snr_q2 = weak ? 24 : 100,
				      .clean = true};
	int ix = window_wait(r, f->window);
	struct onrp_phy_plcf h;
	struct sim_op *o;
	struct onrp_mac *mac;
	uint64_t stf, end;
	uint32_t gen, handle;
	uint16_t len;
	uint8_t mode;
	bool ok, member;

	if (ix < 0) {
		return false;
	}
	o = &r->ops[ix];
	gen = o->gen;
	/* Its start: the window's, or now, and up to three subslots later. */
	stf = (o->start > w->now ? o->start : w->now) +
	      (uint64_t)(f->peer >> 3) * ONRP_PHY_SUBSLOT_TICKS;
	onrp_sim_run_until(w, stf);
	if (o->kind != SIM_OP_RX || o->gen != gen || !o->active || r->lock.active || sending(r) ||
	    r->power != ONRP_PHY_POWER_ON) {
		return false;
	}
	stack.frame_id++;
	r->lock = (struct sim_rx_lock){.active = true, .op = (uint8_t)ix, .op_gen = gen,
				       .tx = NOT_ON_AIR, .tx_id = stack.frame_id};
	onrp_sim_run_until(w, stf + SIM_PCC_TICKS);
	if (!on_frame(r, ix, gen)) {
		return false;
	}
	handle = o->handle;
	if ((f->flags & STACK_F_BAD_HDR) != 0) {
		event(&e, ONRP_PHY_EVT_RX_ERR, r, handle, stf, &q);
		e.rx_err = ONRP_PHY_RX_ERR_HEADER;
		sim_rx_abort(r);
		stack_check_before();
		sim_deliver(r, &e);
		stack_check_after(false, "a header that failed its check");
		return true;
	}
	(void)onrp_phy_plcf_unpack((f->flags & STACK_F_TYPE1) != 0 ? ONRP_PHY_PLCF_TYPE_1
								   : ONRP_PHY_PLCF_TYPE_2,
				   f->plcf, &h);
	mac = stack_radio_mac(f->node, handle);
	len = mac != NULL ? stack_frame_payload(f, mac, &h, handle, e.rx.data, sizeof(e.rx.data)) : 0U;
	if (mac == NULL || filtered(r, o, &h)) {
		sim_rx_abort(r);
		return false;
	}
	t.id = stack.frame_id;
	t.start = stf;
	stack_check_before();
	sim_harq_respond(r, &t, &h, &q);
	stack_check_after(false, "the header");

	end = stf + (uint64_t)h.subslots * ONRP_PHY_SUBSLOT_TICKS;
	onrp_sim_run_until(w, end);
	if (!on_frame(r, ix, gen)) {
		return false;
	}
	mode = o->rx.mode;
	ok = (f->flags & STACK_F_BAD_CRC) == 0;
	sim_rx_abort(r);
	event(&e, ok ? ONRP_PHY_EVT_RX : ONRP_PHY_EVT_RX_ERR, r, handle, stf, &q);
	e.rx.plcf = h;
	member = false;
	if (ok) {
		e.rx.len = len; /* made at the header, with the link's counters as they were */
		/* A member's, new to this node: it may change what a member may. */
		member = stack_seal_valid(mac, e.rx.data, len) &&
			 !stack_seal_again(f->node, e.rx.data, len);
		*any_member |= member;
		sim_harq_ack(r, stack.frame_id);
	} else {
		e.rx_err = ONRP_PHY_RX_ERR_PAYLOAD;
	}
	/* The octets behind the payload are not the frame's: where the event
	 * is handed on as it is (no second instance on the radio copies it),
	 * a read past the payload is a report. */
	if (!stack.node[f->node].dev.cfg.may_route) {
		ASAN_POISON_MEMORY_REGION(&e.rx.data[e.rx.len], sizeof(e.rx.data) - e.rx.len);
	}
	stack_check_before();
	sim_deliver(r, &e);
	stack_check_after(member, ok ? "the payload" : "a payload that failed its check");
	ASAN_UNPOISON_MEMORY_REGION(e.rx.data, sizeof(e.rx.data));
	/* Single-shot ends with a good packet, semi-continuous with a good
	 * unicast to this radio (<onrp/phy/ops.h>). */
	if (ok && o->kind == SIM_OP_RX && o->gen == gen &&
	    (mode == ONRP_PHY_RX_SINGLE_SHOT ||
	     (mode == ONRP_PHY_RX_SEMICONTINUOUS && h.receiver_id == r->short_id))) {
		sim_op_finish(r, ix, ONRP_PHY_OK);
	}
	return true;
}
