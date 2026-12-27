// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fuzz_stack.c: what must hold (stack.h). Right before the stack sees a
 * frame, note() takes what a frame without the network's keys must not
 * change; right after, the same is taken again and compared (rules S1 and
 * J1 of the architecture, the list of inputs from outside):
 *
 *  - the keys, the network's settings, the configuration data;
 *  - the sink's routes, the route a cell tells;
 *  - the update: its control, its file, every write and erase of a store;
 *  - nothing for the app, the configuration data or the update's events,
 *    no child that came or went, nothing passed on by a router;
 *  - a secured link: its ends' identities, the counter of what it
 *    received (but for own_resync() below), and at a child what only its
 *    parent's sealed word says — the slot, the route, the next channel,
 *    the HARQ feedback delay.
 *
 * For every frame, a member's too: the keys stay, and a link's own
 * transmit counter never goes back. At the end, unless a member's frame
 * was among them, the nodes that had their link still get a message to
 * the gateway, and one comes down.
 */

#include <string.h>

#include <onrp/node_adv.h>

#include "fuzz_common.h"
#include "stack.h"

#define END_MS   30000U /* a message through within this after the last frame */
#define AFTER_MS 5000U  /* ... or the network just runs on this long */

/* One end of a secured link. */
struct link {
	bool on;
	uint32_t peer;
	uint16_t peer_short;
	uint64_t tx;                /* its own (HPC, sequence number): only forward */
	struct onrp_sec_rx_ctr rx;  /* what it received */
	uint32_t a, b, c, d;        /* what only the sealed word changes (see take_*()) */
};

struct note {
	struct {
		uint8_t keys[sizeof(stack.node[0].dev.key)];
		int8_t seal;
		struct onrp_mac_cfg settings;
		struct onrp_cdc cdc;
		struct onrp_ota_ctl ctl;
		struct onrp_ota_file file;
		uint32_t got, writes, erases;
		struct stack_seen seen;
		struct link up;                           /* to its parent */
		struct link down[ONRP_MAC_CHILD_MAX];     /* to its children */
		uint32_t route_sink;
		uint8_t route_cost;
	} n[STACK_NODES];
	struct onrp_net_reg reg[ONRP_NET_REG_MAX];
};

static struct note was, is;

static uint64_t at(const struct onrp_sec_tx_ctr *c)
{
	return ((uint64_t)c->hpc << 12) | c->next_sn;
}

static void take_up(const struct onrp_mac *mac, struct link *l)
{
	const struct onrp_mac_pt_state *pt = mac->pt;

	memset(l, 0, sizeof(*l));
	if (pt->as.state != ONRP_MAC_ASSOC_DONE || mac->pledge || mac->env->fixed.security != 1U) {
		return;
	}
	l->on = true;
	l->peer = pt->ft.long_id;
	l->peer_short = pt->ft.short_id;
	l->tx = at(&pt->as.tx);
	l->rx = pt->d.rx;
	/* The slot and the feedback delay are the sealed Association
	 * Response's; the route once the parent gave it sealed (S1). */
	l->a = pt->as.alloc.valid ? ((uint32_t)pt->as.alloc.block << 16) |
					    ((uint32_t)pt->as.alloc.part << 8) | pt->as.alloc.repeat
				  : 0U;
	l->b = pt->ra.ft_delay;
	l->c = pt->d.vouched ? pt->ft.route_sink : 0U;
	l->d = pt->d.vouched ? ((uint32_t)pt->ft.route_cost << 16) | pt->ft.carrier : 0U;
}

static void take_down(const struct onrp_mac *mac, const struct onrp_mac_child *c, struct link *l)
{
	memset(l, 0, sizeof(*l));
	if (!c->used || c->sec == ONRP_MAC_LINK_PLAIN || mac->env->fixed.security != 1U) {
		return;
	}
	l->on = true;
	l->peer = c->long_id;
	l->peer_short = c->short_id;
	l->tx = at(&c->tx);
	l->rx = c->d.rx;
	l->a = ((uint32_t)c->ft_mode << 1) | c->power_const;
	l->b = c->req_hpc;
	l->c = c->req_psn;
}

static void note(struct note *t)
{
	memset(t, 0, sizeof(*t));
	for (int i = 0; i < STACK_NODES; i++) {
		struct stack_node *nd = &stack.node[i];
		struct onrp_node *n = &nd->dev;

		memcpy(t->n[i].keys, n->key, sizeof(n->key));
		t->n[i].seal = n->seal;
		t->n[i].settings = n->settings;
		t->n[i].cdc = n->cdd.cdc;
		t->n[i].ctl = n->ota.ctl;
		t->n[i].file = n->ota.file;
		t->n[i].got = n->ota.pull.got;
		t->n[i].writes = nd->store.writes;
		t->n[i].erases = nd->store.erases;
		t->n[i].seen = nd->seen;
		if (n->pt != NULL) {
			take_up(n->pt, &t->n[i].up);
		}
		for (unsigned int k = 0; n->ft != NULL && n->ft->running && k < ONRP_MAC_CHILD_MAX; k++) {
			take_down(n->ft, &n->ft->ft->child[k], &t->n[i].down[k]);
		}
		if (n->ft != NULL) {
			t->n[i].route_sink = n->ft->ft->route_sink;
			t->n[i].route_cost = n->ft->ft->route_cost;
		}
	}
	memcpy(t->reg, stack.node[GW].dev.net.reg, sizeof(t->reg));
}

void stack_check_before(void)
{
	note(&was);
}

/* A link's transmit counter only goes forward, whoever sent the frame. */
static void forward(const struct link *a, const struct link *b, int node, const char *where)
{
	if (a->on && b->on && a->peer == b->peer) {
		FUZZ_CHECK(b->tx >= a->tx, "%s: node %d: its transmit counter to 0x%08x went back",
			   where, node, (unsigned int)a->peer);
	}
}

#define SAME(field, what)                                                                          \
	FUZZ_CHECK(memcmp(&was.n[i].field, &is.n[i].field, sizeof(was.n[i].field)) == 0,           \
		   "%s: node %d: %s changed", where, i, what)

/* The one change of a receive counter that no seal stands behind. The
 * physical header is not sealed (TS 103 636-4 6.2.1), and the HARQ
 * feedback in it is believed from whoever bears the parent's Short RD ID
 * (open in doc/notes/outside-inputs.org). An ACK there ends the child's
 * own block; when that block bore its Resynchronizing HPC (5.9.1.3), the
 * child expects its parent on that counter from then on: its own, above
 * every PDU it took. Until the stack asks more of an ACK than a header,
 * this step passes here; any other change is a fault. */
static bool own_resync(const struct link *a, const struct link *b)
{
	struct onrp_sec_rx_ctr own;

	onrp_sec_rx_expect(&own, (uint32_t)(b->tx >> 12));
	return own.hpc > a->rx.hpc && b->rx.hpc == own.hpc && b->rx.psn == own.psn &&
	       b->rx.window == own.window && b->rx.state == own.state;
}

/* up: the link to its parent. */
static void same_link(const struct link *a, const struct link *b, int i, const char *where, bool up)
{
	if (!a->on) {
		return; /* no secured link there: a new one needs a valid seal, see the hooks */
	}
	FUZZ_CHECK(b->on && b->peer == a->peer, "%s: node %d: its secured link with 0x%08x ended",
		   where, i, (unsigned int)a->peer);
	FUZZ_CHECK(b->peer_short == a->peer_short, "%s: node %d: its peer's Short RD ID changed",
		   where, i);
	FUZZ_CHECK(memcmp(&a->rx, &b->rx, sizeof(a->rx)) == 0 || (up && own_resync(a, b)),
		   "%s: node %d: the counter of what it received from 0x%08x changed", where, i,
		   (unsigned int)a->peer);
	FUZZ_CHECK(a->a == b->a && a->b == b->b && a->c == b->c && a->d == b->d,
		   "%s: node %d: what only 0x%08x's sealed word says changed", where, i,
		   (unsigned int)a->peer);
}

void stack_check_after(bool sealed, const char *where)
{
	note(&is);
	for (int i = 0; i < STACK_NODES; i++) {
		SAME(keys, "the keys");
		SAME(seal, "the key that seals");
		forward(&was.n[i].up, &is.n[i].up, i, where);
		for (unsigned int k = 0; k < ONRP_MAC_CHILD_MAX; k++) {
			forward(&was.n[i].down[k], &is.n[i].down[k], i, where);
		}
		if (sealed) {
			continue;
		}
		SAME(settings, "the network's settings");
		SAME(cdc, "the configuration data");
		SAME(ctl, "the update's control");
		SAME(file, "the update's file");
		SAME(got, "how much of the update it has");
		SAME(writes, "its update store (written)");
		SAME(erases, "its update store (erased)");
		SAME(seen.app, "what its app got");
		SAME(seen.children, "its children");
		SAME(seen.forwarded, "what it passed on");
		SAME(seen.config, "the configuration data it was told");
		SAME(seen.update, "the update's events");
		SAME(seen.take, "an image taken into use");
		SAME(route_sink, "the sink its cell tells");
		SAME(route_cost, "the cost its cell tells");
		same_link(&was.n[i].up, &is.n[i].up, i, where, true);
		for (unsigned int k = 0; k < ONRP_MAC_CHILD_MAX; k++) {
			same_link(&was.n[i].down[k], &is.n[i].down[k], i, where, false);
		}
	}
	if (!sealed) {
		FUZZ_CHECK(memcmp(was.reg, is.reg, sizeof(was.reg)) == 0, "%s: the sink's routes changed",
			   where);
	}
}

/* ---- At the end ------------------------------------------------------------------ */

static void probe(int from, uint32_t to)
{
	const uint8_t msg[4] = {'p', 'r', 'b', (uint8_t)from};

	(void)onrp_node_send(&stack.node[from].dev, to, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, msg,
			     sizeof(msg));
}

void stack_check_end(uint8_t linked, bool member)
{
	uint8_t up = linked; /* whose message has not arrived at the gateway yet */
	bool down = false;
	int last = -1;

	/* A holder of the keys may end a link or send a node away as its
	 * parent may: what follows only has to run. So has a start from a
	 * state in which nobody was linked. */
	if (member || linked == 0) {
		onrp_sim_run_for(&stack.w, STACK_MS(AFTER_MS));
		return;
	}
	for (int i = 0; i < STACK_NODES; i++) {
		stack.node[i].seen.probe = 0;
	}
	stack.probing = true;
	/* Each sends until one of its messages arrives (one without
	 * confirmation may get lost on a link that was disturbed); then the
	 * gateway sends down to the last of them until that arrives. */
	for (uint32_t t = 0; t < END_MS && !down; t += 500U) {
		for (int i = ROUTER; i <= CHILD; i++) {
			if ((up & (1U << i)) == 0) {
				continue;
			}
			if (stack.node[i].seen.probe != 0) {
				up &= (uint8_t)~(1U << i);
				last = i;
			} else if (stack.node[i].seen.up) {
				probe(i, ONRP_NODE_BACKEND);
			}
		}
		if (up == 0) {
			down = stack.node[GW].seen.probe != 0;
			if (!down) {
				probe(GW, STACK_ID(last));
			}
		}
		onrp_sim_run_for(&stack.w, STACK_MS(500));
	}
	stack.probing = false;
	FUZZ_CHECK(up == 0, "no message to the gateway within %u s after the last frame (nodes 0x%02x)",
		   END_MS / 1000U, up);
	FUZZ_CHECK(down, "no message from the gateway to node %d within %u s after the last frame",
		   last, END_MS / 1000U);
}
