// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's word on the update to the backend (TS 103 874-4 5.4: "an
 * indication to backend" on a vendor endpoint; plan 7.1c,
 * doc/stack/update.org "The node's report"): 8 octets on
 * ONRP_CVG_EP_UPDATE_REPORT, QoS 0 —
 *
 *   0 version (1)  1 process  2-3 image (big endian)  4 state  5 percent
 *   6 flags (bit 0: the file is this device's)  7 reason
 *
 * state 1 receiving, 2 waiting for its turn (it asked its parent), 3 has
 * the file, 4 installing, 5 failed, 6 not in it (another model's file and
 * no children to pass it on to); reason (failed) 1 no update key, 2 the
 * file does not open with its key (or is damaged), 3 the image is not the
 * one named, 4 no room, 5 flash. At every change, every 10 % while it
 * receives, and every minute while the network's control names the
 * update it reported on: a lost report is made up without QoS 1 (the
 * backend waits for "has the file" of every node before it lets the
 * operator install, rule O1).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>
#include <onrp/ota.h>

#include "node_upd_priv.h"

#define SAY_LEN   8U
#define SAY_EVERY K_SECONDS(60)

enum { RECEIVING = 1, WAITING, HAS_FILE, INSTALLING, FAILED, NOT_IN };
enum { R_NONE, R_NO_KEY, R_WRONG_KEY, R_BAD_IMAGE, R_NO_ROOM, R_FLASH };

static uint8_t last[SAY_LEN];
static bool have;

static void send_last(void)
{
	if (have) {
		(void)onrp_node_send(node_upd_node(), ONRP_NODE_BACKEND, ONRP_CVG_EP_UPDATE_REPORT,
				     ONRP_NODE_QOS_0, last, sizeof(last));
	}
}

static void put(uint8_t process, uint16_t image, uint8_t state, uint8_t pct, bool mine,
		uint8_t reason)
{
	last[0] = 1U;
	last[1] = process;
	sys_put_be16(image, &last[2]);
	last[4] = state;
	last[5] = pct > 100U ? 100U : pct;
	last[6] = mine ? 1U : 0U;
	last[7] = reason;
	have = true;
	send_last();
}

/* Why taking the file into use failed (node_upd_take.c's error). */
static uint8_t take_reason(void)
{
	uint8_t p;
	uint16_t i;

	switch (node_upd_take_last(&p, &i)) {
	case -ENOENT:
		return R_NO_KEY;
	case -EACCES:
		return R_WRONG_KEY;
	case -EBADMSG:
	case -EILSEQ:
	case -ENOTSUP:
	case -ENODEV:
		return R_BAD_IMAGE;
	case -EFBIG:
		return R_NO_ROOM;
	default:
		return R_FLASH;
	}
}

void node_upd_say(const struct onrp_ota_evt *e)
{
	struct onrp_ota_status st;
	bool mine = e->mine;

	if (onrp_node_update_status(node_upd_node(), &st) == 0) {
		mine = mine || st.mine;
	}
	switch (e->type) {
	case ONRP_OTA_EVT_ASKED:
		put(e->process, e->image, WAITING, 0U, mine, R_NONE);
		break;
	case ONRP_OTA_EVT_SKIPPED:
		put(e->process, e->image, NOT_IN, 0U, false, R_NONE);
		break;
	case ONRP_OTA_EVT_STARTED:
		put(e->process, e->image, RECEIVING, 0U, mine, R_NONE);
		break;
	case ONRP_OTA_EVT_PROGRESS:
		put(e->process, e->image, RECEIVING, e->percent, mine, R_NONE);
		break;
	case ONRP_OTA_EVT_COMPLETE:
		put(e->process, e->image, HAS_FILE, 100U, e->mine, R_NONE);
		break;
	case ONRP_OTA_EVT_TAKE:
		put(e->process, e->image, INSTALLING, 100U, true, R_NONE);
		break;
	case ONRP_OTA_EVT_FAILED:
		if (e->why == ONRP_OTA_WHY_HIGH_LOAD) {
			put(e->process, e->image, WAITING, 0U, mine, R_NONE);
		} else {
			put(e->process, e->image, FAILED, 0U, mine,
			    e->why == ONRP_OTA_WHY_TAKE ? take_reason()
			    : e->why == ONRP_OTA_WHY_STORE ? R_NO_ROOM
							   : R_BAD_IMAGE);
		}
		break;
	default:
		break;
	}
}

/* Every minute while the update it reported on runs: its place now (a
 * report of an update before is not sent again). */
static void tick(struct k_work *w)
{
	struct onrp_ota_status st;
	struct k_work_delayable *d = k_work_delayable_from_work(w);

	if (have && onrp_node_update_status(node_upd_node(), &st) == 0 && st.has_ctl &&
	    st.ctl.action != 0U && last[1] == st.ctl.process &&
	    sys_get_be16(&last[2]) == st.ctl.image) {
		bool fetching = last[4] == RECEIVING || last[4] == WAITING;

		/* Only a transfer moves on: "not in it", failed, installing stay
		 * (the process still retrieves for the network, not for it). */
		if (fetching && st.complete) {
			last[4] = HAS_FILE;
		} else if (fetching && st.state == ONRP_OTA_RETRIEVE && st.total != 0U) {
			bool turn = st.offset == 0U && (st.waiting != 0U || st.started);

			last[4] = turn ? WAITING : RECEIVING;
			last[5] = (uint8_t)((uint64_t)st.offset * 100U / st.total);
		}
		last[6] = st.mine ? 1U : last[6];
		send_last();
	}
	(void)k_work_reschedule_for_queue(node_upd_wq(), d, SAY_EVERY);
}

static K_WORK_DELAYABLE_DEFINE(tick_work, tick);

void node_upd_say_init(void)
{
	(void)k_work_reschedule_for_queue(node_upd_wq(), &tick_work, SAY_EVERY);
}
