// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node (<onrp/node.h>) in the simulator: a sink and a
 * member, the hooks in their order, a message each way, the refusals, the
 * keys by Key Index, a new identity, a first sequence number at random.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "scenario.h"

#define SINK_ID   0x00000100U
#define MEMBER_ID 0x00000201U

struct seen {
	char log[96]; /* one letter per hook, in order */
	unsigned int n;
	bool refuse_start;
	bool refuse_send;
	uint8_t got[16];
	size_t got_len;
	uint32_t got_from;
	int got_tx_dbm, got_rssi_dbm, got_snr_db;
	int sent_handle;
	bool sent_ok;
	uint32_t child;
	unsigned int events;
	unsigned int data_events;
};

static struct onrp_sim w;
static struct onrp_node sink, member;
static struct seen s_sink, s_member;

static void mark(struct seen *s, char c)
{
	if (s->n + 1U < sizeof(s->log)) {
		s->log[s->n++] = c;
	}
}

static int before_start(void *u)
{
	struct seen *s = u;

	mark(s, 'b');
	return s->refuse_start ? ONRP_NODE_REFUSE : ONRP_NODE_GO;
}

static void started(void *u)
{
	mark(u, 'S');
}

static void stopped(void *u, int why)
{
	(void)why;
	mark(u, 'X');
}

static void link(void *u, enum onrp_node_link st)
{
	mark(u, st == ONRP_NODE_LINK_UP ? 'U' : st == ONRP_NODE_LINK_SEARCHING ? 's' : 'o');
}

static void parent(void *u, const struct onrp_node_parent *ft)
{
	zassert_equal(ft->long_id, SINK_ID);
	mark(u, 'P');
}

static int before_send(void *u, struct onrp_node_out *m)
{
	static const uint8_t other[] = "changed";
	struct seen *s = u;

	if (s->refuse_send) {
		return ONRP_NODE_REFUSE;
	}
	m->data = other; /* the app may rewrite it */
	m->len = sizeof(other);
	return ONRP_NODE_GO;
}

static void sent(void *u, int handle, bool delivered)
{
	struct seen *s = u;

	s->sent_handle = handle;
	s->sent_ok = delivered;
	mark(s, 'T');
}

static void data(void *u, const struct onrp_node_msg *m)
{
	struct seen *s = u;

	s->got_len = MIN(m->len, sizeof(s->got));
	memcpy(s->got, m->data, s->got_len);
	s->got_from = m->from;
	s->got_tx_dbm = m->tx_power_dbm;
	s->got_rssi_dbm = m->rssi_dbm;
	s->got_snr_db = m->snr_db;
	mark(s, 'D');
}

static void child(void *u, const struct onrp_node_child *c)
{
	struct seen *s = u;

	s->child = c->event == ONRP_NODE_CHILD_CAME ? c->long_id : 0;
	mark(s, c->event == ONRP_NODE_CHILD_CAME ? 'C' : 'c');
}

/* Every indication formatted, as the apps log them; a data indication
 * comes without its octets. */
static void event(void *u, const struct onrp_mac_ind *ind)
{
	struct seen *s = u;
	char line[200];

	zassert_true(onrp_mac_ind_format(ind, line, sizeof(line)) > 0);
	s->events++;
	if (ind->type == ONRP_MAC_IND_DATA) {
		zassert_is_null(ind->data.sdu);
		s->data_events++;
	}
}

static const struct onrp_node_hooks hooks = {
	.event = event,
	.before_start = before_start,
	.started = started,
	.stopped = stopped,
	.link = link,
	.parent = parent,
	.before_send = before_send,
	.sent = sent,
	.received = data,
	.child = child,
};

static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};

/* A node on simulator node ix, as after its boot. */
static void node_up(struct onrp_node *n, int ix, enum onrp_node_role role, uint32_t id,
		    struct seen *s)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};
	const struct onrp_node_cfg nc = {
		.role = role,
		.long_id = id,
		.channel = TEST_CHANNEL(0),
		.settings = &cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &hooks,
		.user = s,
	};

	zassert_ok(onrp_sim_node_env(&w, ix, n, &nc, &ec));
	zassert_ok(onrp_node_keys_set(n, 0, test_cipher_key, test_integrity_key));
}

static void setup_pair(void)
{
	world_init(&w, 5, 0);
	memset(&s_sink, 0, sizeof(s_sink));
	memset(&s_member, 0, sizeof(s_member));
	node_up(&sink, node_at(&w, 0, 0), ONRP_NODE_ROLE_SINK, SINK_ID, &s_sink);
	node_up(&member, node_at(&w, 20, 0), ONRP_NODE_ROLE_NODE, MEMBER_ID, &s_member);
}

ZTEST(node, test_hooks_and_messages)
{
	static const uint8_t up[] = "up";
	struct onrp_node_status st;

	setup_pair();
	zassert_ok(onrp_node_start(&sink));
	zassert_ok(onrp_node_start(&member));
	zassert_equal(onrp_node_start(&member), -EALREADY);
	onrp_sim_run_for(&w, MS(15000));
	zassert_ok(onrp_node_status(&member, &st));
	zassert_true(st.linked && st.parent == SINK_ID, "parent 0x%08x", st.parent);
	zassert_equal(st.cost, 0, "the sink's cost: %u", st.cost);
	zassert_mem_equal(s_member.log, "bSsUP", 5, "%s", s_member.log);
	zassert_equal(s_sink.child, MEMBER_ID);

	/* Up, rewritten by before_send; down to the member. */
	zassert_true(onrp_node_send(&member, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
			ONRP_NODE_QOS_0, up, 2) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(s_sink.got_from, MEMBER_ID);
	zassert_mem_equal(s_sink.got, "changed", 8);
	zassert_true(s_member.sent_ok && s_member.sent_handle > 0);
	zassert_true(onrp_node_send(&sink, MEMBER_ID, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_0, up, 2) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(s_member.got_from, ONRP_NODE_BACKEND);
	zassert_mem_equal(s_member.got, "changed", 8);
	/* The last hop as the radio saw it: the sender's power, the level it
	 * arrived with (20 m apart: some loss), the ratio to the noise. */
	zassert_equal(s_member.got_tx_dbm, cfg_firmware().radio.tx_power_dbm, "%d dBm",
		      s_member.got_tx_dbm);
	zassert_true(s_member.got_rssi_dbm < s_member.got_tx_dbm - 20 &&
		     s_member.got_rssi_dbm > -100, "%d dBm", s_member.got_rssi_dbm);
	zassert_true(s_member.got_snr_db > 0, "%d dB", s_member.got_snr_db);
	zassert_equal(s_sink.got_tx_dbm, cfg_firmware().radio.tx_power_dbm);
	zassert_true(s_sink.data_events >= 1 && s_member.data_events >= 1);
	zassert_true(s_sink.events > 10 && s_member.events > 10);

	/* Refused by the app. */
	s_member.refuse_send = true;
	zassert_equal(onrp_node_send(&member, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP,
			ONRP_NODE_QOS_0, up, 2), -EPERM);

	/* Stop: stopped, the link off; no new identity while running. */
	zassert_equal(onrp_node_identity_set(&sink, 0x300, 0), -EBUSY);
	zassert_ok(onrp_node_stop(&member));
	zassert_equal(onrp_node_stop(&member), -EALREADY);
	zassert_equal(s_member.log[s_member.n - 2], 'X');
	zassert_equal(s_member.log[s_member.n - 1], 'o');
	s_member.refuse_start = true;
	zassert_equal(onrp_node_start(&member), -ECANCELED);
	zassert_false(member.running);
}

ZTEST(node, test_keys)
{
	static const uint8_t k1[16] = {1}, k2[16] = {2}, k3[16] = {3};

	setup_pair();
	zassert_equal(onrp_node_keys_set(&member, 4, k1, k1), -EINVAL); /* 2 bits */
	zassert_equal(member.key[member.seal].index, 0);
	/* A second pair opens; seal with it; the first may go then. */
	zassert_ok(onrp_node_keys_set(&member, 1, k1, k1));
	zassert_equal(onrp_node_keys_drop(&member, 0), -EBUSY);
	zassert_ok(onrp_node_keys_use(&member, 1));
	zassert_equal(onrp_mac_keys_index(member.pt), 1);
	/* A third replaces the one not sealing (0), as in the MAC. */
	zassert_ok(onrp_node_keys_set(&member, 2, k2, k2));
	zassert_equal(onrp_node_keys_use(&member, 0), -ENOENT);
	zassert_ok(onrp_node_keys_use(&member, 2));
	zassert_ok(onrp_node_keys_drop(&member, 1));
	zassert_equal(onrp_node_keys_drop(&member, 1), -ENOENT);
	/* The instances get them anew with a new identity. */
	zassert_ok(onrp_node_identity_set(&member, 0x0202, 0));
	zassert_equal(onrp_mac_keys_index(member.pt), 2);
	zassert_equal(member.pt->long_id, 0x0202);
	/* Forget all: not while running. */
	zassert_ok(onrp_node_start(&member));
	zassert_equal(onrp_node_keys_clear(&member), -EBUSY);
	zassert_ok(onrp_node_stop(&member));
	zassert_ok(onrp_node_keys_clear(&member));
	zassert_equal(onrp_mac_keys_index(member.pt), -ENOENT);
	zassert_ok(onrp_node_keys_set(&member, 3, k3, k3)); /* the first seals again */
	zassert_equal(onrp_mac_keys_index(member.pt), 3);
}

ZTEST(node, test_pledge_and_role)
{
	struct onrp_node_status st;

	setup_pair();
	/* A pledge: no keys, no Power Const; then its keys again. */
	zassert_ok(onrp_node_power_constrained_set(&member, true));
	zassert_ok(onrp_node_start_pledge(&member, NULL));
	zassert_ok(onrp_node_status(&member, &st));
	zassert_true(st.joining);
	zassert_equal(onrp_mac_keys_index(member.pt), -ENOENT);
	zassert_true(member.pt->pledge);
	zassert_false(member.pt->power_const);
	zassert_ok(onrp_node_stop(&member));
	zassert_ok(onrp_node_start(&member));
	zassert_equal(onrp_mac_keys_index(member.pt), 0);
	zassert_false(member.pt->pledge);
	zassert_true(member.pt->power_const);
	zassert_ok(onrp_node_stop(&member));

	/* The member becomes a sink (a bench FT) and back. */
	zassert_ok(onrp_node_role_set(&member, ONRP_NODE_ROLE_SINK));
	zassert_is_null(onrp_node_pt(&member));
	zassert_equal(onrp_node_ft(&member)->role, ONRP_MAC_ROLE_FT);
	zassert_equal(onrp_mac_keys_index(member.ft), 0, "its keys kept");
	zassert_ok(onrp_node_start(&member));
	zassert_equal(onrp_node_role_set(&member, ONRP_NODE_ROLE_NODE), -EBUSY);
	zassert_ok(onrp_node_stop(&member));
	zassert_ok(onrp_node_role_set(&member, ONRP_NODE_ROLE_NODE));
	zassert_equal(onrp_node_pt(&member)->role, ONRP_MAC_ROLE_PT);
}

/* The number its QoS 1 flow to the backend goes on with. */
static uint16_t q1_sn(const struct onrp_node *n)
{
	for (unsigned int i = 0; i < ONRP_NET_FLOW_MAX; i++) {
		const struct onrp_net_flow *f = &n->net.flow[i];

		if (f->used && f->ep == ONRP_CVG_EP_APP_Q1) {
			return f->tx_sn;
		}
	}
	ztest_test_fail();
	return 0;
}

/* A node's first message, queued before its start (its info at boot):
 * its flow begins at a random sequence number. On the bench of 2026-12-10
 * it began at 0 after every boot: the sink, which keeps the flows of a
 * node behind a router, took it for a repeat, confirmed it and dropped
 * it. Two members as after their boot (the simulator restarts none). */
/* An app's endpoints: each with the number of its QoS 1 messages, the
 * stack's choice (Q1); an odd number, which is such a one, is refused. */
ZTEST(node, test_endpoints)
{
	static const uint16_t two[] = {ONRP_NODE_ENDPOINT_APP, 0x2000};
	static const uint16_t odd[] = {0x2000, 0x2001};
	static const uint16_t many[ONRP_NODE_ENDPOINTS_MAX + 1] = {0x2000, 0x2002, 0x2004, 0x2006, 0x2008};
	const struct onrp_sim_node_env_cfg ec = {.fixed = test_fixed, .phy = test_phy_cfg()};
	struct onrp_node_cfg nc = {.role = ONRP_NODE_ROLE_NODE, .long_id = MEMBER_ID,
				   .channel = TEST_CHANNEL(0), .endpoints = two, .endpoint_count = 2};
	unsigned int q1 = 0;

	world_init(&w, 5, 0);
	zassert_ok(onrp_sim_node_env(&w, node_at(&w, 0, 0), &member, &nc, &ec));
	for (unsigned int i = 0; i < member.n_eps; i++) {
		q1 += member.eps[i].arq && (member.eps[i].ep == ONRP_CVG_EP_APP_Q1 ||
					    member.eps[i].ep == 0x2001);
	}
	zassert_equal(q1, 2);
	nc.endpoints = odd;
	zassert_equal(onrp_sim_node_env(&w, node_at(&w, 20, 0), &sink, &nc, &ec), -EINVAL);
	nc.endpoints = many;
	nc.endpoint_count = ARRAY_SIZE(many);
	zassert_equal(onrp_sim_node_env(&w, node_at(&w, 20, 0), &sink, &nc, &ec), -EINVAL);
}

ZTEST(node, test_first_number_random)
{
	static const uint8_t hi[] = "hi";
	static struct onrp_node again;
	static struct seen s_again;

	setup_pair();
	memset(&s_again, 0, sizeof(s_again));
	node_up(&again, node_at(&w, 40, 0), ONRP_NODE_ROLE_NODE, MEMBER_ID, &s_again);
	zassert_true(onrp_node_send(&member, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_1,
				    hi, 2) > 0);
	zassert_true(onrp_node_send(&again, ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP, ONRP_NODE_QOS_1,
				    hi, 2) > 0);
	zassert_not_equal(q1_sn(&member), q1_sn(&again), "both began at %u", q1_sn(&member));
}

/* The environment runs an event (<onrp/node_env.h>) without a node, or a
 * node without an event: nothing happens. */
ZTEST(node, test_event_run_without_node_or_event)
{
	static struct onrp_node none;
	const struct onrp_node_evt route = {.type = ONRP_NODE_EVT_ROUTE, .route = true};

	onrp_node_evt_run(NULL, &route);
	onrp_node_evt_run(&none, NULL);
}

ZTEST_SUITE(node, NULL, NULL, NULL, NULL, NULL);
