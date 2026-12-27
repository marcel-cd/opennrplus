// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fuzz_stack.c: its first inputs (stack.h; the format: stack_frame.c).
 *
 *  - heard-<state>: the network's own frames of the three seconds after a
 *    state, as they were on the air, handed to their receivers: before
 *    the network sends them they are new to the node, valid members'
 *    frames; after it, in a later state or a second time, they are what
 *    a stranger recorded and plays again.
 *  - member-<what>: PDUs a holder of the network's keys could send in a
 *    neighbour's name, of every kind the stack takes behind the seal.
 */

#include <string.h>

#include <onrp/cdd.h>
#include <onrp/cvg/ep.h>
#include <onrp/mac/pdu.h>
#include <onrp/net.h>
#include <onrp/ota_msg.h>

#include "fuzz_common.h"
#include "stack.h"

#define WAIT_32_MS 0x48U /* 8 times 4 ms */

static uint8_t out[4096];
static size_t out_n;
static unsigned int heard;

static void frame(uint8_t node, uint8_t window, uint8_t make, uint8_t pick, const uint8_t *plcf,
		  size_t plcf_len, const uint8_t *data, size_t len)
{
	if (out_n + 5U + plcf_len + len > sizeof(out)) {
		return;
	}
	out[out_n++] = (uint8_t)(node | (window << 3) | (make << 5) | (plcf_len == 5U ? 0x80U : 0U));
	out[out_n++] = (uint8_t)(pick << 3);
	out[out_n++] = WAIT_32_MS;
	memcpy(&out[out_n], plcf, plcf_len);
	out_n += plcf_len;
	out[out_n++] = (uint8_t)(len >> 8);
	out[out_n++] = (uint8_t)len;
	memcpy(&out[out_n], data, len);
	out_n += len;
}

static void on_air(void *user, const struct onrp_sim_air *a)
{
	const struct sim_tx *t = stack_seal_frame(a);

	(void)user;
	if (t != NULL && heard++ < 8U) {
		frame(a->node, 0, STACK_AS_IS, 0, t->plcf, t->plcf_type == ONRP_PHY_PLCF_TYPE_1 ? 5U : 10U,
		      t->data, t->len);
	}
}

static void heard_in(enum stack_state s, const char *name)
{
	stack_restore(s);
	onrp_sim_air_watch(&stack.w, on_air, NULL);
	out[0] = (uint8_t)s;
	out_n = 1;
	heard = 0;
	onrp_sim_run_for(&stack.w, STACK_MS(3000));
	fuzz_seed(name, out, out_n);
	stack_seal_watch();
}

/* ---- A member's PDUs -------------------------------------------------------------- */

static struct onrp_mac_pdu_builder ies; /* the IEs, behind a DATA header that is cut off */
static uint8_t ie_buf[512];

static void ies_begin(void)
{
	const struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_DATA};

	(void)onrp_mac_pdu_begin(&ies, ie_buf, sizeof(ie_buf), &h);
}

/* An SDU of the data service of `from` to `dst` on ep, as one flow's IE. */
static void sdu(uint32_t from, bool sink, uint32_t dst, uint16_t ep, const uint8_t *pay, size_t len)
{
	static const struct onrp_net_ep eps[] = {
		{ONRP_CVG_EP_APP, false}, {ONRP_CVG_EP_CDD_REQ, false}, {ONRP_CVG_EP_CDD_RESP, false},
		{ONRP_CVG_EP_OTA, false}, {ONRP_CVG_EP_PEER, false}, {ONRP_CVG_EP_ALL, false},
	};
	static struct onrp_net net;
	uint8_t pdu[300];
	size_t taken = 0;
	int n;

	onrp_net_init(&net, from, sink, eps, sizeof(eps) / sizeof(eps[0]), NULL);
	n = onrp_net_pdu_build(&net, dst, ep, 100, 5, 0, pay, len, 0, 200, pdu, sizeof(pdu), &taken);
	FUZZ_CHECK(n > 0, "a seed's SDU does not build (%d)", n);
	(void)onrp_mac_pdu_add_sdu(&ies, ONRP_MAC_IE_UP_FLOW1, pdu, (size_t)n);
}

/* The IEs so far as frames of the seed being made: to node `to`, sealed
 * (make), twice. feedback: the first asks for HARQ feedback — the second
 * never does, so that a window of continuous reception takes it too. */
static void member(uint8_t to, uint8_t make, bool feedback)
{
	struct onrp_phy_plcf h = {
		.type = ONRP_PHY_PLCF_TYPE_2, .format = feedback ? ONRP_PHY_FMT_HARQ : ONRP_PHY_FMT_NO_HARQ,
		.tx_power = 9, .transmitter_id = 1, .receiver_id = 2, .mcs = 3, .subslots = 4,
		.harq = {.ndi = 1}, .fb = {.format = ONRP_PHY_FB_FORMAT_1, .info = 0x100},
	};
	uint8_t plcf[ONRP_PHY_PLCF_MAX_LEN];

	for (uint8_t w = 0; w < 2U; w++) {
		(void)onrp_phy_plcf_pack(&h, plcf);
		frame(to, w, make, w, plcf, sizeof(plcf), &ie_buf[ONRP_MAC_HDR_LEN_DATA],
		      onrp_mac_pdu_len(&ies) - ONRP_MAC_HDR_LEN_DATA);
		h.format = ONRP_PHY_FMT_NO_HARQ;
	}
}

/* The frames so far are the seed `name`, from state s on. */
static void seed(const char *name, enum stack_state s)
{
	out[0] = (uint8_t)s;
	fuzz_seed(name, out, out_n);
	out_n = 1;
}

static void add(const struct onrp_mac_ie_val *v)
{
	FUZZ_CHECK(onrp_mac_pdu_add(&ies, v) == 0, "a seed's IE 0x%02x does not build", v->type);
}

static void members(void)
{
	static const uint8_t hello[] = {'h', 'e', 'l', 'l', 'o'};
	static const uint8_t cdd_req[] = {ONRP_CDD_REQ_COMPLETE};
	static const uint8_t block[120] = {1, 2, 3};
	static const uint8_t to_child[] = {0, 0, 0, 4, 0, 0x1C, 0x74, 0, 1, 'h', 'i'};
	static const uint8_t to_all[] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0x1C, 0x74, 0, 2, 'h', 'i'};
	static const uint8_t from_peer[] = {1, 0, 0, 2, 0, 0x1C, 0x74, 2, 0, 0, 1, 0, 'h', 'i'};
	static const uint8_t word[] = {2, 0, 1, 1};
	static const uint8_t all[] = {0, 0x1C, 0x74, 0, 9, 1, 'h', 'i'};
	const struct onrp_ota_ctl *ctl = &stack.node[NODE].dev.ota.ctl;
	uint8_t msg[200];
	struct onrp_cdc cdc;
	int n;

	/* Data: up to the gateway, down to the node, up through the router. */
	ies_begin();
	sdu(STACK_ID(NODE), false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP, hello, sizeof(hello));
	member(GW, STACK_DATA, true);
	ies_begin();
	sdu(STACK_GW_ID, true, STACK_ID(NODE), ONRP_CVG_EP_APP, hello, sizeof(hello));
	member(NODE, STACK_DATA, false);
	ies_begin();
	sdu(STACK_ID(CHILD), false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP, hello, sizeof(hello));
	member(ROUTER, STACK_DATA, true);
	seed("member-data", STACK_CHILD);

	/* From node to node and to all (<onrp/node_peer.h>, <onrp/node_all.h>):
	 * up to the sink for the child, for all; down from another node, the
	 * sink's word, a message to all from the backend. */
	ies_begin();
	sdu(STACK_ID(NODE), false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_PEER, to_child, sizeof(to_child));
	member(GW, STACK_DATA, true);
	ies_begin();
	sdu(STACK_ID(NODE), false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_PEER, to_all, sizeof(to_all));
	member(GW, STACK_DATA, true);
	ies_begin();
	sdu(STACK_GW_ID, true, STACK_ID(NODE), ONRP_CVG_EP_PEER, from_peer, sizeof(from_peer));
	sdu(STACK_GW_ID, true, STACK_ID(NODE), ONRP_CVG_EP_PEER, word, sizeof(word));
	sdu(STACK_GW_ID, true, STACK_ID(NODE), ONRP_CVG_EP_ALL, all, sizeof(all));
	member(NODE, STACK_DATA, false);
	seed("member-node-to-node", STACK_CHILD);

	/* Configuration data: a request, and a content with two items. */
	ies_begin();
	sdu(STACK_ID(NODE), false, STACK_GW_ID, ONRP_CVG_EP_CDD_REQ, cdd_req, sizeof(cdd_req));
	member(GW, STACK_DATA, true);
	onrp_cdc_clear(&cdc);
	cdc.valid = true;
	cdc.sink = STACK_GW_ID;
	cdc.seq = 9;
	n = onrp_ota_ctl_encode(ctl, msg, sizeof(msg));
	(void)onrp_cdc_item_set(&cdc, ONRP_CVG_EP_OTA, msg, (size_t)n);
	(void)onrp_cdc_item_set(&cdc, ONRP_CVG_EP_CFG, (const uint8_t *)"\x08\x05", 2);
	n = onrp_cdd_content_encode(&cdc, msg, sizeof(msg));
	ies_begin();
	sdu(STACK_GW_ID, true, STACK_ID(NODE), ONRP_CVG_EP_CDD_RESP, msg, (size_t)n);
	member(NODE, STACK_DATA, false);
	seed("member-config", STACK_CHILD);

	/* The update: each of its messages, to the node that fetches or to
	 * the gateway that serves. */
	for (uint8_t id = 0; id <= ONRP_OTA_MSG_COMPLETED; id++) {
		const struct onrp_ota_msg m = {.id = id, .process = ctl->process_id, .image = ctl->image_id,
					       .length = ctl->image_len, .offset = 4096, .data = block,
					       .data_len = sizeof(block)};
		const bool down = id == ONRP_OTA_MSG_AVAILABLE || id == ONRP_OTA_MSG_FIRST ||
				  id == ONRP_OTA_MSG_BLOCK || id == ONRP_OTA_MSG_FAILURE;

		n = onrp_ota_msg_encode(&m, msg, sizeof(msg));
		ies_begin();
		sdu(down ? STACK_GW_ID : STACK_ID(NODE), down, down ? STACK_ID(NODE) : STACK_GW_ID,
		    ONRP_CVG_EP_OTA, msg, (size_t)n);
		member(down ? NODE : GW, STACK_DATA, !down);
	}
	seed("member-update", STACK_UPDATE);
}

/* The MAC's own IEs behind the seal, and a route registration. */
static void mac_ies(void)
{
	const struct onrp_mac_ie_val ka = {.type = ONRP_MAC_IE_KEEP_ALIVE};
	const struct onrp_mac_ie_val st = {.type = ONRP_MAC_IE_RD_STATUS,
		.rd_status = {.status = ONRP_MAC_RD_STATUS_MEMORY_FULL, .duration = 3}};
	const struct onrp_mac_ie_val rel = {.type = ONRP_MAC_IE_ASSOC_RELEASE,
					    .assoc_rel = {.cause = ONRP_MAC_RELEASE_TERMINATION}};
	const struct onrp_mac_ie_val req = {.type = ONRP_MAC_IE_ASSOC_REQ,
		.assoc_req = {.n_flows = 1, .harq_tx = {1, 4}, .harq_rx = {1, 4}, .flow_ids = {3}}};
	const struct onrp_mac_ie_val cap = {.type = ONRP_MAC_IE_RD_CAP,
		.rd_cap = {.release = 2, .op_modes = ONRP_MAC_OP_FT_PT, .mac_security = 1,
			   .phy = {.max_mcs = 4, .harq_fb_delay = 2}}};
	const struct onrp_mac_ie_val tok = {.type = ONRP_MAC_IE_ACCESS_TOKEN, .access_token = {7}};
	const struct onrp_mac_ie_val resp = {.type = ONRP_MAC_IE_ASSOC_RESP,
					     .assoc_resp = {.accepted = true, .n_flows = 7}};
	const struct onrp_mac_ie_val alloc = {.type = ONRP_MAC_IE_RES_ALLOC,
		.res_alloc = {.alloc_type = ONRP_MAC_ALLOC_DL_UL, .repeat = ONRP_MAC_REPEAT_FRAMES,
			      .sfn = true, .res = {{20, false, 4}, {12, false, 4}}, .repetition = 50,
			      .validity = 0xFF, .sfn_value = 9}};
	const struct onrp_mac_ie_val route = {.type = ONRP_MAC_IE_ROUTE_INFO,
		.route_info = {.sink_addr = 0x999, .route_cost = 40, .app_seq = 77}};
	const struct onrp_mac_ie_val own = {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ROUTE,
					    .route = {.route = true, .n_ch = 1, .ch = {1669}}};
	const struct onrp_mac_ie_val air = {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_AIRTIME,
					    .airtime = {.length = 4, .listen_every = 1, .mcs = 3}};
	const struct onrp_mac_ie_val cb = {.type = ONRP_MAC_IE_CLUSTER_BEACON,
		.cb = {.next_channel = true, .time_to_next = true, .nb_period = 2, .cb_period = 3,
		       .next_cluster_channel = 1671, .time_to_next_us = 300000}};
	const struct onrp_dlc_ext reg = {.kind = ONRP_DLC_EXT_ROUTE_REG, .sr_id = STACK_ID(NODE),
		.route = {.qos = ONRP_DLC_QOS_SIGNALLING, .dest_add = ONRP_DLC_ADDR_TO_BACKEND,
			  .hops = ONRP_DLC_HOPS_COUNT, .src = STACK_ID(CHILD), .hop_count = 2}};
	uint8_t pdu[64];
	int n;

	ies_begin();
	add(&ka);
	add(&st);
	member(GW, STACK_DATA, true);
	n = onrp_dlc_hdr1_ext_encode(ONRP_DLC_SI_COMPLETE, 7, 0, pdu, sizeof(pdu));
	n += onrp_dlc_ext_encode(&reg, &pdu[n], sizeof(pdu) - (size_t)n);
	ies_begin();
	(void)onrp_mac_pdu_add_sdu(&ies, ONRP_MAC_IE_UP_FLOW1, pdu, (size_t)n);
	member(GW, STACK_DATA, true);
	seed("member-keep-alive-route", STACK_CHILD);
	ies_begin();
	add(&rel);
	member(GW, STACK_SEALED, false);
	member(CHILD, STACK_SEALED, false);
	seed("member-release", STACK_CHILD);
	ies_begin();
	add(&req);
	add(&cap);
	add(&tok);
	member(GW, STACK_SEALED, false);
	seed("member-request", STACK_LINKED);
	ies_begin();
	add(&resp);
	add(&alloc);
	add(&air);
	add(&tok);
	member(NODE, STACK_SEALED, false);
	seed("member-response", STACK_LINKING);
	ies_begin();
	add(&alloc);
	add(&route);
	add(&own);
	add(&cb);
	(void)onrp_mac_pdu_add_time_corr_ref(&ies, 5, 0, ONRP_MAC_JOINING_OPEN, -40);
	member(NODE, STACK_DATA, false);
	member(CHILD, STACK_SEALED, false);
	seed("member-word", STACK_WINDOW);
}

void stack_seeds(void)
{
	static const char *const name[STACK_STATES] = {"heard-no-link", "heard-linking", "heard-linked",
						       "heard-child", "heard-update", "heard-window"};

	for (int s = 0; s < STACK_STATES; s++) {
		heard_in((enum stack_state)s, name[s]);
	}
	stack_restore(STACK_UPDATE); /* the update's control as the node holds it */
	out_n = 1;
	members();
	mac_ies();
}
