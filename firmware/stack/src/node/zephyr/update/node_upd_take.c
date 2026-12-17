// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Taking the update file into use (TS 103 874-4 5.4; rule O1;
 * doc/node/update.org, "The whole way" 5): the entity said TAKE — the
 * file in the store is complete, checked, this device's vendor and model,
 * and the control element allows it. On the update's own thread, never
 * the node's: it takes seconds.
 *
 *  1. The headers (upd_head_read()): format 1, this node's model, an
 *     image that fits MCUboot's second slot.
 *  2. Nothing to do when the image is the one running. When this process
 *     took this file into use before (impl.: after the restart, or after
 *     MCUboot went back, the network still says "take it"), not again:
 *     it says FAILED — why it failed then, or that the new image did not
 *     start (MCUboot refused its signature or went back to the old one).
 *     A file that failed for a missing or wrong key is tried again.
 *  3. The update key from the settings; none: refused.
 *  4. Decrypted, unpacked and written into the second slot, checked
 *     (upd_unpack()); then boot_request_upgrade(BOOT_UPGRADE_TEST) and a
 *     restart a moment later: MCUboot checks the signature and swaps.
 *
 * Any failure: what was written to the slot is erased, the app's update
 * hook hears FAILED (ONRP_OTA_WHY_TAKE), the node runs on with its image.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "node_upd_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define RESTART_S 3 /* the log has time to go out (impl.) */

static void do_restart(struct k_work *w);

static K_WORK_DELAYABLE_DEFINE(restart, do_restart);
static bool took_here; /* this run put a file into the second slot */
static int last;
static uint8_t last_process;
static uint16_t last_image;

static const char *why(int err)
{
	switch (err) {
	case -ENOENT:
		return "no update key ('update key <32 hex digits>')";
	case -ENOTSUP:
		return "a file format this node does not know";
	case -ENODEV:
		return "another hardware model";
	case -EFBIG:
		return "the image does not fit MCUboot's second slot";
	case -EBADMSG:
		return "the image is not the one its header names";
	case -EACCES:
		return "its tag does not verify: another update key, or a damaged file";
	case -EILSEQ:
		return "it does not unpack";
	case -ECANCELED:
		return "the new image did not start: the boot loader refused it (its "
		       "signature) or went back to the one before";
	default:
		return "a flash error";
	}
}

static void do_restart(struct k_work *w)
{
	ARG_UNUSED(w);
	sys_reboot(SYS_REBOOT_WARM);
}

static void failed(const struct onrp_ota_evt *e, int err)
{
	last = err;
	LOG_ERR("update: file 0x%04x not taken into use: %s (%d)", e->image_id, why(err), err);
	node_upd_report(e);
}

/* The running image is the file's: nothing to take. */
static bool running(const struct onrp_ota_clear_hdr *c)
{
	uint8_t major, minor;
	uint16_t rev;
	uint32_t build;

	return node_upd_running(&major, &minor, &rev, &build) == 0 && major == c->major &&
	       minor == c->minor && rev == c->revision && build == c->build;
}

static int unpack(const struct onrp_ota_evt *e, const struct upd_head *h)
{
	uint8_t key[UPD_KEY_LEN];
	struct upd_slot slot;
	int err = node_upd_key_get(key);

	if (err != 0) {
		return err;
	}
	err = node_upd_slot_open(&slot);
	if (err == 0) {
		err = upd_unpack(&node_upd_src, e->total, h, key, &slot);
		err = err != 0 ? err : node_upd_slot_finish();
		err = err != 0 ? err : boot_request_upgrade(BOOT_UPGRADE_TEST);
		if (err != -EACCES) {
			/* Once (impl.); not when the key was wrong: with the right
			 * one (`update key`) the next start takes it. */
			node_upd_took_set(e->process_id, e->image_id, err);
		}
		node_upd_slot_close(err != 0);
	}
	memset(key, 0, sizeof(key));
	return err;
}

void node_upd_take(const struct onrp_ota_evt *e)
{
	static struct upd_head h;
	uint32_t max = 0;
	int64_t t0 = k_uptime_get();
	int err = node_upd_slot_max(&max);

	last_process = e->process_id;
	last_image = e->image_id;
	err = err != 0 ? err : upd_head_read(&node_upd_src, e->total, node_upd_node()->cfg.hw_model,
					     max, &h);
	if (err != 0) {
		failed(e, err);
		return;
	}
	if (running(&h.clear)) {
		LOG_INF("update: this node runs %u.%u.%u+%u already: nothing to take into use",
			h.clear.major, h.clear.minor, h.clear.revision, h.clear.build);
		last = 0;
		return;
	}
	if (node_upd_took(e->process_id, e->image_id, &err)) {
		/* Not again. It went into the second slot, the node restarted
		 * since and does not run it: the boot loader refused it or went
		 * back. Before, the node then said "installing" until the update
		 * was stopped (the bench, 2026-12-14: an image with a damaged
		 * signature). In the run that took it the restart is still to
		 * come: nothing to say. */
		LOG_INF("update: file 0x%04x of process %u was taken into use before: not again",
			e->image_id, e->process_id);
		if (err == 0 && took_here) {
			last = 0;
			return;
		}
		failed(e, err != 0 ? err : -ECANCELED);
		return;
	}
	LOG_INF("update: taking %u.%u.%u+%u into use: decrypt, unpack into the second slot",
		h.clear.major, h.clear.minor, h.clear.revision, h.clear.build);
	err = unpack(e, &h);
	if (err != 0) {
		failed(e, err);
		return;
	}
	last = 0;
	took_here = true;
	LOG_INF("update: %u.%u.%u+%u in the second slot (%u octets, %lld ms): restart in %d s, "
		"MCUboot swaps", h.clear.major, h.clear.minor, h.clear.revision, h.clear.build,
		h.clear.image_len, k_uptime_get() - t0, RESTART_S);
	(void)k_work_schedule_for_queue(node_upd_wq(), &restart, K_SECONDS(RESTART_S));
}

int node_upd_take_last(uint8_t *process, uint16_t *image)
{
	*process = last_process;
	*image = last_image;
	return last;
}
