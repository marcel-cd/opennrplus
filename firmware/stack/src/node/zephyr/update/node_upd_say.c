// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's word on the update to the backend (TS 103 874-4 5.4: "an
 * indication to backend" on a vendor endpoint,
 * doc/stack/update.org "The node's report"): 8 octets on
 * ONRP_CVG_EP_UPDATE_REPORT, QoS 0 —
 *
 *   0 version (1)  1 process  2-3 image (big endian)  4 state  5 percent
 *   6 flags  7 reason
 *
 * state 1 receiving, 2 waiting for its turn (it asked its parent), 3 has
 * the file, 4 installing, 5 failed, 6 not in it (another model's or
 * product's file, or the version it runs, and no children to pass it on
 * to); flags bit 0 the file is this device's (else a router keeps it for
 * its children), bit 1 the file's header is read and bit 0 says whose the
 * file is — before the header bit 0 is 0 as well, and the backend tells
 * "not its file" from "not known yet" by bit 1: a router of another
 * product on the same hardware model holds no update up (rule O1); reason
 * (failed) 1 no update key, 2 the file does not open with its key (or is
 * damaged), 3 the image is not the one named, 4 no room, 5 flash, 6 the
 * new image did not start (the boot loader refused its signature, or went
 * back to the old one). At every
 * change, every 10 % while it receives, and every minute while the
 * network's control names the update it reported on: a lost report is
 * made up without QoS 1 (the backend waits for "has the file" of every
 * node before it lets the operator install, rule O1). Once the control
 * says "take it into use", a report that no longer moves (has the file,
 * installing, failed, not in it) goes SAY_SETTLED more times, then no
 * more: a done update stays in effect for nodes that join later, and
 * every node would else report every minute for as long (impl.). A
 * report the send buffers do not take
 * (-ENOBUFS: a router that receives the file and passes traffic on) is
 * tried again after a second, not at the minute's (impl.).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>
#include <onrp/ota.h>

#include "node_upd_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define SAY_LEN   8U
#define SAY_EVERY K_SECONDS(60)
#define SAY_AGAIN K_SECONDS(1) /* a buffer frees within a few frames */
#define SAY_SETTLED 3U       /* minutes a report that no longer moves is repeated */

#define F_MINE  0x01U /* flags bit 0: the file is this device's */
#define F_KNOWN 0x02U /* flags bit 1: the file's header is read, bit 0 holds */

enum { RECEIVING = 1, WAITING, HAS_FILE, INSTALLING, FAILED, NOT_IN };
enum { R_NONE, R_NO_KEY, R_WRONG_KEY, R_BAD_IMAGE, R_NO_ROOM, R_FLASH, R_NOT_STARTED };

static uint8_t last[SAY_LEN];
static bool have;
static bool refused; /* the last report was not sent (logged once) */
static uint8_t repeats; /* the last report's repeats at the minute */

static void tick(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(tick_work, tick);

/* The report now; false: not taken for want of a buffer (again soon). */
static bool send_last(void)
{
	int r;

	if (!have) {
		return true;
	}
	r = onrp_node_send(node_upd_node(), ONRP_NODE_BACKEND, ONRP_CVG_EP_UPDATE_REPORT,
			   ONRP_NODE_QOS_0, last, sizeof(last));
	if (r >= 0) {
		refused = false;
		return true;
	}
	if (!refused) {
		LOG_WRN("update: report (state %u, %u %%) not sent (%d)", last[4], last[5], r);
	}
	refused = true;
	return r != -ENOBUFS;
}

static void put(uint8_t process, uint16_t image, uint8_t state, uint8_t pct, uint8_t flags,
		uint8_t reason)
{
	last[0] = 1U;
	last[1] = process;
	sys_put_be16(image, &last[2]);
	last[4] = state;
	last[5] = pct > 100U ? 100U : pct;
	last[6] = flags;
	last[7] = reason;
	have = true;
	repeats = 0U;
	if (!send_last()) {
		(void)k_work_reschedule_for_queue(node_upd_wq(), &tick_work, SAY_AGAIN);
	}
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
	case -ECANCELED:
		return R_NOT_STARTED;
	default:
		return R_FLASH;
	}
}

void node_upd_say(const struct onrp_ota_evt *e)
{
	struct onrp_ota_status st;
	/* The event is handled after the core moved on: what the core knows
	 * now of the same file counts too (the header read after STARTED). */
	uint8_t f = (e->for_this_device ? F_MINE : 0U) | (e->header_read ? F_KNOWN : 0U);

	if (onrp_node_update_status(node_upd_node(), &st) == 0) {
		f |= (st.for_this_device ? F_MINE : 0U) | (st.header_read ? F_KNOWN : 0U);
	}
	switch (e->type) {
	case ONRP_OTA_EVT_ASKED:
		put(e->process_id, e->image_id, WAITING, 0U, f, R_NONE);
		break;
	case ONRP_OTA_EVT_SKIPPED:
		/* Its header said so (ota_pull_head()). */
		put(e->process_id, e->image_id, NOT_IN, 0U, F_KNOWN, R_NONE);
		break;
	case ONRP_OTA_EVT_STARTED:
		/* A resumed transfer goes on from what it has. */
		put(e->process_id, e->image_id, RECEIVING, e->percent, f, R_NONE);
		break;
	case ONRP_OTA_EVT_PROGRESS:
		put(e->process_id, e->image_id, RECEIVING, e->percent, f, R_NONE);
		break;
	case ONRP_OTA_EVT_COMPLETE:
		/* Checked: its header was read, whose it is is the event's. */
		put(e->process_id, e->image_id, HAS_FILE, 100U,
		    F_KNOWN | (e->for_this_device ? F_MINE : 0U), R_NONE);
		break;
	case ONRP_OTA_EVT_TAKE:
		put(e->process_id, e->image_id, INSTALLING, 100U, F_KNOWN | F_MINE, R_NONE);
		break;
	case ONRP_OTA_EVT_FAILED:
		if (e->why == ONRP_OTA_WHY_HIGH_LOAD) {
			put(e->process_id, e->image_id, WAITING, 0U, f, R_NONE);
		} else {
			put(e->process_id, e->image_id, FAILED, 0U, f,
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
	bool sent = true;

	if (have && onrp_node_update_status(node_upd_node(), &st) == 0 && st.has_control &&
	    st.control.action != 0U && last[1] == st.control.process_id &&
	    sys_get_be16(&last[2]) == st.control.image_id) {
		bool fetching = last[4] == RECEIVING || last[4] == WAITING;

		/* Only a transfer moves on: "not in it", failed, installing stay
		 * (the process still retrieves for the network, not for it). */
		if (fetching && st.complete) {
			last[4] = HAS_FILE;
			repeats = 0U; /* a change: repeated anew */
		} else if (fetching && st.state == ONRP_OTA_RETRIEVE && st.total != 0U) {
			bool turn = st.offset == 0U && (st.waiting != 0U || st.started);

			last[4] = turn ? WAITING : RECEIVING;
			last[5] = (uint8_t)((uint64_t)st.offset * 100U / st.total);
		}
		/* What the core learnt of the file since: its header (a bit
		 * once set stays; the core reads the header again while it
		 * checks the file). */
		last[6] |= (st.for_this_device ? F_MINE : 0U) | (st.header_read ? F_KNOWN : 0U);
		bool settled = last[4] != RECEIVING && last[4] != WAITING &&
			       st.control.action == ONRP_OTA_ACTION_USE;

		if (!settled || repeats < SAY_SETTLED) {
			sent = send_last();
			repeats += sent && repeats < UINT8_MAX ? 1U : 0U;
		}
	}
	(void)k_work_reschedule_for_queue(node_upd_wq(), d, sent ? SAY_EVERY : SAY_AGAIN);
}

void node_upd_say_init(void)
{
	(void)k_work_reschedule_for_queue(node_upd_wq(), &tick_work, SAY_EVERY);
}
