// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network of fuzz_stack.c (stack.h): five nodes in the stack's
 * simulator, each a node (<onrp/node.h>) on a simulated device as the
 * simulator's tests and the simulator program set them up. The network
 * is brought up once; on the way its whole state — the world, the nodes,
 * their update stores — is copied at six moments. A run starts from one
 * of the copies: nothing in the stack allocates, so the copy put back is
 * the network as it was.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#include <onrp/ota_store.h>
#include <onrp/sim/node_env.h>
#include <onrp/sink.h>

#include "fuzz_common.h"
#include "stack.h"

#define NETWORK_ID 0x00DECE01U
#define CELL_GW    1657U /* band 1 as the sim radio has it: 1657, 1659, ... */
#define CELL_R     1661U
#define CELL_NODE  1665U /* the node's, should the gateway make it a router */
#define MODEL      65U
#define IMAGE_LEN  (8U * 1024U)

struct stack stack;
static struct stack kept[STACK_STATES];
static uint8_t linked[STACK_STATES];

const uint8_t stack_key_cipher[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
				      0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
const uint8_t stack_key_integrity[16] = {0x0F, 0x0E, 0x0D, 0x0C, 0x0B, 0x0A, 0x09, 0x08,
					 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};
static const uint8_t vendor[16] = {0x6f, 0x6e, 0x72, 0x70, 0x2d, 0x66, 0x75, 0x7a,
				   0x7a, 0x2d, 0x41, 0x00, 0x11, 0x22, 0x33, 0x44};
static const uint16_t eps[] = {ONRP_NODE_ENDPOINT_APP};

/* ---- The app's hooks: counted ---------------------------------------------------- */

static void on_received(void *user, const struct onrp_node_msg *m)
{
	struct stack_node *nd = user;

	FUZZ_CHECK(m->len <= ONRP_NET_SDU_MAX && (m->data != NULL || m->len == 0),
		   "a message of %zu octets to the app", m->len);
	if (m->join) {
		nd->seen.join++;
	} else if (stack.probing && m->len == 4 && memcmp(m->data, "prb", 3) == 0 &&
		   m->data[3] < STACK_NODES) {
		stack.node[m->data[3]].seen.probe++; /* the run's own (stack_check_end()) */
	} else {
		nd->seen.app++;
	}
}

static void on_link(void *user, enum onrp_node_link state)
{
	struct stack_node *nd = user;

	nd->seen.up = state == ONRP_NODE_LINK_UP;
	nd->seen.links++;
}

static void on_child(void *user, const struct onrp_node_child *c)
{
	struct stack_node *nd = user;

	nd->seen.children += c->join ? 0U : 1U;
}

static void on_forwarded(void *user, uint32_t from, bool up)
{
	(void)(from + up);
	((struct stack_node *)user)->seen.forwarded++;
}

static void on_config(void *user, uint16_t ep, const uint8_t *data, size_t len)
{
	(void)ep;
	FUZZ_CHECK(len <= 255U && (data != NULL || len == 0), "a configuration item of %zu octets", len);
	((struct stack_node *)user)->seen.config++;
}

static void on_update(void *user, const struct onrp_ota_evt *e)
{
	struct stack_node *nd = user;

	nd->seen.update += e->type != ONRP_OTA_EVT_TAKE ? 1U : 0U;
	nd->seen.take += e->type == ONRP_OTA_EVT_TAKE ? 1U : 0U;
}

static const struct onrp_node_hooks hooks = {
	.received = on_received, .link = on_link, .child = on_child, .forwarded = on_forwarded,
	.config_data = on_config, .update = on_update, .take_update = on_update,
};

/* ---- The nodes -------------------------------------------------------------------- */

static void add(int i, int32_t x_m, int32_t y_m, uint16_t up, uint16_t cell, bool may_route)
{
	const struct onrp_sim_node_cfg where = {.x_mm = x_m * 1000, .y_mm = y_m * 1000};
	struct stack_node *nd = &stack.node[i];
	const struct onrp_node_cfg nc = {
		.role = i == GW ? ONRP_NODE_ROLE_SINK : ONRP_NODE_ROLE_NODE,
		.may_route = may_route,
		.long_id = STACK_ID(i),
		.settings = &nd->cfg,
		.endpoints = eps,
		.endpoint_count = 1,
		.hooks = &hooks,
		.user = nd,
		.product_uuid = i == GW ? NULL : vendor,
		.hw_model = i == ROUTER ? MODEL + 1U : MODEL, /* the router only passes the file on */
	};
	/* The firmware's settings file: MCS3, parts of 4 subslots, a door of 8. */
	const struct onrp_sim_node_env_cfg ec = {
		.fixed = {.mcs = 3, .part_len = 4, .door = 8, .security = 1},
		.phy = {.network_id = NETWORK_ID, .carrier = CELL_GW, .profile = ONRP_PHY_PROFILE_IMMEDIATE},
		.channels = true,
		.channel = {i == GW ? cell : up, cell},
	};

	FUZZ_CHECK(onrp_sim_node_add(&stack.w, &where) == i, "node %d", i);
	onrp_mac_cfg_defaults(&nd->cfg);
	FUZZ_CHECK(onrp_sim_node_env(&stack.w, i, &nd->dev, &nc, &ec) == 0, "node %d: environment", i);
	onrp_sim_store_init(&nd->store, nd->mem, sizeof(nd->mem));
	FUZZ_CHECK(onrp_node_update_store(&nd->dev, onrp_sim_store_ops(&nd->store)) == 0, "store %d", i);
	if (i != PLEDGE) {
		FUZZ_CHECK(onrp_node_keys_set(&nd->dev, 0, stack_key_cipher, stack_key_integrity) == 0,
			   "node %d: keys", i);
	}
}

/* Run in steps of 1 ms until done() or for at most ms. */
static void until(bool (*done)(void), uint32_t ms, const char *what)
{
	for (uint32_t t = 0; t < ms; t++) {
		if (done()) {
			return;
		}
		onrp_sim_run_for(&stack.w, STACK_MS(1));
	}
	fuzz_fail(__FILE__, __LINE__, "the network did not get to: %s", what);
}

static bool link_hpc(int i)
{
	struct onrp_mac_status st;

	return stack.node[i].seen.up &&
	       onrp_mac_status_get(onrp_node_pt(&stack.node[i].dev), &st) == 0 && st.data.link;
}

static bool asked(void)
{
	return onrp_node_pt(&stack.node[NODE].dev)->pt->as.state == ONRP_MAC_ASSOC_WAIT;
}

static bool both_linked(void)
{
	return link_hpc(NODE) && link_hpc(ROUTER);
}

static bool child_known(void)
{
	uint8_t item[8], seq = 0;

	/* Its route registered with the sink, the settings with every node,
	 * the device that joins on its link without security. */
	return link_hpc(CHILD) &&
	       onrp_net_reaches(onrp_node_net(&stack.node[GW].dev), onrp_node_ft(&stack.node[GW].dev),
				STACK_ID(CHILD)) &&
	       onrp_node_config_data_get(&stack.node[CHILD].dev, ONRP_CVG_EP_CFG, item, sizeof(item),
					 &seq) > 0 &&
	       onrp_mac_link_pledge(onrp_node_ft(&stack.node[GW].dev), STACK_ID(PLEDGE));
}

static bool window_told(void)
{
	return onrp_node_pt(&stack.node[NODE].dev)->pt->win.on;
}

static bool pulling(void)
{
	return stack.node[NODE].dev.ota.pull.got >= 2000U;
}

/* The update file as the cloud makes it (TS 103 874-4 4.2): the OTA file
 * header, the image file's header in clear, then the image's octets. */
static void update_begin(void)
{
	struct onrp_ota_file_hdr h = {.vendor_type = ONRP_OTA_VENDOR_UUID};
	const struct onrp_ota_clear_hdr c = {.format = ONRP_OTA_CLEAR_FORMAT, .hw_model = MODEL,
					     .minor = 2, .build = 7, .image_len = IMAGE_LEN};
	struct onrp_ota_ctl ctl = {.process_id = 7, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	uint8_t *file = stack.node[GW].mem;
	uint32_t at = ONRP_OTA_FILE_HDR_UUID, x = 12345;

	at += (uint32_t)onrp_ota_clear_hdr_encode(&c, &file[at], STACK_STORE_CAP - at);
	for (uint32_t i = 0; i < IMAGE_LEN; i++) {
		x = x * 1664525U + 1013904223U;
		file[at++] = (uint8_t)(x >> 24);
	}
	h.length = at - ONRP_OTA_FILE_HDR_UUID;
	h.image = onrp_ota_crc16(0, &file[ONRP_OTA_FILE_HDR_UUID], h.length);
	memcpy(h.vendor, vendor, sizeof(h.vendor));
	(void)onrp_ota_file_hdr_encode(&h, file, STACK_STORE_CAP);
	ctl.image_id = h.image;
	ctl.image_len = h.length;
	FUZZ_CHECK(onrp_node_update_hold(&stack.node[GW].dev, at) == 0, "the gateway's file");
	FUZZ_CHECK(onrp_sink_update_control(&stack.node[GW].dev, &ctl) == 0, "the update's control");
}

static void keep(enum stack_state s)
{
	memcpy(&kept[s], &stack, sizeof(stack));
	for (int i = ROUTER; i <= CHILD; i++) {
		linked[s] |= link_hpc(i) ? (uint8_t)(1U << i) : 0U;
	}
	if (getenv("FUZZ_STACK_SHOW") != NULL) {
		fprintf(stderr, "state %d kept at %llu ms, %u frames received so far\n", (int)s,
			(unsigned long long)(onrp_sim_now(&stack.w) / STACK_MS(1)),
			(unsigned int)stack.n_heard);
	}
}

void stack_restore(enum stack_state s)
{
	memcpy(&stack, &kept[s], sizeof(stack));
}

uint8_t stack_linked(enum stack_state s)
{
	return linked[s];
}

void stack_build(void)
{
	struct onrp_mac_cfg shared;
	struct onrp_sim_cfg wc;

	onrp_sim_cfg_defaults(&wc);
	wc.seed = 7;
	onrp_sim_init(&stack.w, &wc);
	stack.frame_id = STACK_FRAME_ID;
	stack_seal_watch();
	add(GW, 0, 0, 0, CELL_GW, false);
	add(ROUTER, 20, 0, CELL_GW, CELL_R, true);
	add(NODE, 0, 20, CELL_GW, CELL_NODE, true); /* may route: it listens all the time */
	add(CHILD, 45, 0, CELL_R, 0, false);
	add(PLEDGE, 0, -20, CELL_GW, 0, false);

	FUZZ_CHECK(onrp_node_start(&stack.node[GW].dev) == 0, "gateway start");
	/* The router's cell is set by hand, as the simulator's tests do: its
	 * FT first, then its PT asks the gateway with it. */
	FUZZ_CHECK(onrp_mac_start(onrp_node_ft(&stack.node[ROUTER].dev)) == 0, "router's cell");
	FUZZ_CHECK(onrp_node_start(&stack.node[ROUTER].dev) == 0, "router start");
	FUZZ_CHECK(onrp_node_start(&stack.node[NODE].dev) == 0, "node start");
	onrp_sim_run_for(&stack.w, STACK_MS(20));
	keep(STACK_NO_LINK);

	until(asked, 60000, "the node's Association Request");
	keep(STACK_LINKING);

	until(both_linked, 60000, "node and router linked");
	FUZZ_CHECK(onrp_node_start(&stack.node[CHILD].dev) == 0, "child start");
	onrp_sim_run_for(&stack.w, STACK_MS(50));
	keep(STACK_LINKED);

	/* The network's settings to every node (CDD), joining open, a device
	 * that joins: it gets a link without security. */
	shared = stack.node[GW].cfg;
	shared.version = 2;
	shared.mesh.move_after_s = 700;
	FUZZ_CHECK(onrp_sink_settings_share(&stack.node[GW].dev, &shared) >= 0, "settings shared");
	FUZZ_CHECK(onrp_sink_join_open(&stack.node[GW].dev, 3600) == 0, "joining open");
	FUZZ_CHECK(onrp_node_start_pledge(&stack.node[PLEDGE].dev, NULL) == 0, "pledge start");
	until(child_known, 120000, "the child linked and known to the sink");
	keep(STACK_CHILD);

	/* The gateway's broadcast window: every child told, a message in it. */
	FUZZ_CHECK(onrp_node_win_open(&stack.node[GW].dev, NULL, 0) == 0, "the window");
	until(window_told, 60000, "the node told the gateway's window");
	(void)onrp_node_win_send(&stack.node[GW].dev, ONRP_NODE_ENDPOINT_APP, "all", 3);
	keep(STACK_WINDOW);

	stack_restore(STACK_CHILD);
	update_begin();
	until(pulling, 120000, "the node fetching the update file");
	keep(STACK_UPDATE);
}
