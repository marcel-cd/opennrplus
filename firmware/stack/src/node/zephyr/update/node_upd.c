// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update on a Zephyr member (CONFIG_ONRP_NODE_UPDATE; rule O1;
 * doc/stack/update.org, "On a Zephyr node"): every app that enables it
 * gets the update without code of its own.
 *
 *  - Before the node is set up: the product's vendor ID (a UUID,
 *    CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID), the store in the external flash and
 *    the version it runs go into its configuration, where the app gave
 *    none.
 *  - After: its own work queue; the new image's confirmation; a file the
 *    store holds from before is held again (onrp_node_update_hold()), so
 *    a router serves its children without fetching it anew.
 *  - Every update event the node posts reaches this file too, at once in
 *    the poster's context (node_zephyr.c), then on the work queue: the
 *    progress in the log, the file's record, TAKE taken into use
 *    (node_upd_take.c). The app's update hook hears them as before.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "../node_zephyr_priv.h"
#include "node_upd_priv.h"
#include <onrp/node_adv.h>

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

K_THREAD_STACK_DEFINE(upd_stack, CONFIG_ONRP_NODE_UPDATE_STACK_SIZE);
static struct k_work_q wq;
static struct onrp_node *node;
static uint8_t vendor[16];
static atomic_t drops;

static void run(struct k_work *w);

K_MSGQ_DEFINE(upd_q, sizeof(struct onrp_ota_evt), 8, 4);
static K_WORK_DEFINE(evt_work, run);

/* "efbe5900-1fad-42d7-977e-27208fb22df7": 32 hex digits, dashes skipped;
 * the octets in the order written (RFC 4122, as onrp_ota.py packs it). */
static bool uuid_parse(const char *s, uint8_t out[16])
{
	unsigned int n = 0;

	for (; *s != '\0'; s++) {
		char c = *s;
		int v = c >= '0' && c <= '9' ? c - '0'
			: c >= 'a' && c <= 'f' ? c - 'a' + 10
			: c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;

		if (c == '-') {
			continue;
		}
		if (v < 0 || n >= 32U) {
			return false;
		}
		out[n / 2U] = (uint8_t)((n % 2U) != 0U ? (out[n / 2U] | v) : (v << 4));
		n++;
	}
	return n == 32U;
}

void node_upd_cfg(struct onrp_node_cfg *c)
{
	if (c->role != ONRP_NODE_ROLE_NODE) {
		return;
	}
	if (c->product_uuid == NULL) {
		if (uuid_parse(CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID, vendor)) {
			c->product_uuid = vendor; /* TS 103 874-4 4.2, 5.4 */
		} else {
			LOG_ERR("update: CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID is no UUID: no file is "
				"this device's");
		}
	}
	if (c->update_store == NULL) {
		c->update_store = node_upd_store();
	}
	if (c->running_version == NULL) {
		static struct onrp_ota_version runs;

		/* The image it runs: a file of that version is not its own to
		 * take again (a node offered what it has). */
		if (node_upd_running(&runs.major, &runs.minor, &runs.revision, &runs.build) == 0) {
			c->running_version = &runs;
		}
	}
}

int node_upd_init(struct onrp_node *n)
{
	uint32_t total;
	uint16_t image;
	int err;

	if (n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return 0;
	}
	k_work_queue_init(&wq);
	k_work_queue_start(&wq, upd_stack, K_THREAD_STACK_SIZEOF(upd_stack),
			   CONFIG_ONRP_NODE_UPDATE_PRIORITY,
			   &(struct k_work_queue_config){.name = "onrp_upd"});
	err = node_upd_rec_load();
	if (err != 0) {
		LOG_ERR("update: its settings failed (%d)", err);
	}
	node = n;
	node_upd_confirm_init();
	node_upd_say_init();
	if (node_upd_file_get(&total, &image)) {
		LOG_INF("update: the store holds file 0x%04x (%u octets): checked, then passed on",
			image, total);
		err = onrp_node_update_hold(n, total);
		if (err != 0) {
			LOG_WRN("update: the stored file not taken (%d)", err);
			node_upd_file_set(0, 0);
		}
	}
	return 0;
}

struct onrp_node *node_upd_node(void)
{
	return node;
}

struct k_work_q *node_upd_wq(void)
{
	return &wq;
}

void node_upd_evt(const struct onrp_ota_evt *e)
{
	if (node == NULL) {
		return;
	}
	if (k_msgq_put(&upd_q, e, K_NO_WAIT) != 0) {
		(void)atomic_inc(&drops);
		return;
	}
	(void)k_work_submit_to_queue(&wq, &evt_work);
}

void node_upd_report(const struct onrp_ota_evt *take)
{
	struct onrp_node_evt e = {.type = ONRP_NODE_EVT_UPDATE, .update = *take};

	e.update.type = ONRP_OTA_EVT_FAILED;
	e.update.why = ONRP_OTA_WHY_TAKE;
	onrp_node_post(node, &e);
}

static const char *why_str(uint8_t why)
{
	static const char *const s[] = {"", "aborted by the parent", "another length",
					"its image ID does not check", "the store",
					"the parent is busy, later", "taking it into use"};

	return why < ARRAY_SIZE(s) ? s[why] : "?";
}

static void log_evt(const struct onrp_ota_evt *e)
{
	switch (e->type) {
	case ONRP_OTA_EVT_STARTED:
		LOG_INF("update: file 0x%04x (process %u) from the parent, %u octets", e->image_id,
			e->process_id, e->total);
		break;
	case ONRP_OTA_EVT_PROGRESS:
		LOG_INF("update: %u %% (%u of %u octets)", e->percent, e->offset, e->total);
		break;
	case ONRP_OTA_EVT_COMPLETE:
		LOG_INF("update: file 0x%04x complete and checked (%s)", e->image_id,
			e->for_this_device ? "this device's" : "another device's, kept to pass on");
		break;
	case ONRP_OTA_EVT_FAILED:
		LOG_WRN("update: file 0x%04x failed: %s", e->image_id, why_str(e->why));
		break;
	case ONRP_OTA_EVT_SKIPPED:
		LOG_INF("update: process %u is not for this device", e->process_id);
		break;
	case ONRP_OTA_EVT_TAKE:
		LOG_INF("update: take file 0x%04x into use (process %u)", e->image_id, e->process_id);
		break;
	case ONRP_OTA_EVT_ASKED:
		LOG_INF("update: file 0x%04x (process %u) asked for, its turn comes", e->image_id,
			e->process_id);
		break;
	default:
		break;
	}
}

static void run(struct k_work *w)
{
	struct onrp_ota_evt e;

	ARG_UNUSED(w);
	if (atomic_get(&drops) != 0) {
		LOG_WRN("update: %u events not logged (queue full)", (unsigned int)atomic_set(&drops, 0));
	}
	while (k_msgq_get(&upd_q, &e, K_NO_WAIT) == 0) {
		node_upd_say(&e); /* to the backend */
		if (e.type == ONRP_OTA_EVT_FAILED && e.why == ONRP_OTA_WHY_TAKE) {
			continue; /* this file's own report, logged where it failed */
		}
		log_evt(&e);
		if (e.type == ONRP_OTA_EVT_STARTED ||
		    (e.type == ONRP_OTA_EVT_FAILED && e.why == ONRP_OTA_WHY_CHECK)) {
			node_upd_file_set(0, 0); /* the store's file goes */
		} else if (e.type == ONRP_OTA_EVT_COMPLETE) {
			node_upd_file_set(e.total, e.image_id);
		} else if (e.type == ONRP_OTA_EVT_TAKE) {
			node_upd_take(&e);
		}
	}
}
