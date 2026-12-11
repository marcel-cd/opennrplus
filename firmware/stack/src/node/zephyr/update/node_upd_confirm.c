// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * After the swap (doc/node/update.org, "The whole way" 6): the new image
 * runs on test — MCUboot would take the old one back at the next start
 * (swap type REVERT). It confirms itself once the node is a member with
 * its link up (boot_write_img_confirmed()), then erases MCUboot's second
 * slot: the old image lies there unencrypted (on the Thingy:91 X in the
 * external flash). Not confirmed within CONFIG_ONRP_NODE_UPDATE_CONFIRM_S:
 * a restart, and MCUboot goes back.
 *
 * An image that is not on test (a factory image, one confirmed) does
 * nothing, but a second slot that still holds an image — one MCUboot took
 * back, an erase a restart cut short — is erased (impl.).
 *
 * The link is looked at every CHECK_S on the update's work queue (impl.:
 * only while on test, at most CONFIRM_S).
 */

#include <errno.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/reboot.h>

#include "node_upd_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define CHECK_S 2

static void check(struct k_work *w);
static void clean_left(struct k_work *w);

static K_WORK_DELAYABLE_DEFINE(work, check);
static K_WORK_DEFINE(left, clean_left);
static bool testing;
static int64_t deadline_ms;

int node_upd_running(uint8_t *major, uint8_t *minor, uint16_t *revision, uint32_t *build)
{
	struct mcuboot_img_header h;
	int err = boot_read_bank_header(FIXED_PARTITION_ID(slot0_partition), &h, sizeof(h));

	if (err == 0) {
		*major = h.h.v1.sem_ver.major;
		*minor = h.h.v1.sem_ver.minor;
		*revision = h.h.v1.sem_ver.revision;
		*build = h.h.v1.sem_ver.build_num;
	}
	return err;
}

static void clean(const char *what)
{
	int err = node_upd_slot_clean();

	if (err != 0) {
		LOG_ERR("update: erasing the second slot failed (%d)", err);
	} else {
		LOG_INF("update: the second slot erased (%s)", what);
	}
}

static void clean_left(struct k_work *w)
{
	struct mcuboot_img_header h;

	ARG_UNUSED(w);
	if (boot_read_bank_header(FIXED_PARTITION_ID(slot1_partition), &h, sizeof(h)) == 0) {
		clean("an image left from before");
	}
}

static void check(struct k_work *w)
{
	struct onrp_node_status st;
	int err;

	ARG_UNUSED(w);
	if (onrp_node_status(node_upd_node(), &st) == 0 && st.role == ONRP_NODE_ROLE_NODE &&
	    st.linked && !st.pledge) {
		err = boot_write_img_confirmed();
		if (err == 0) {
			testing = false;
			LOG_INF("update: the new image confirmed itself (its link is up)");
			clean("the old image");
			return;
		}
		LOG_ERR("update: confirming the image failed (%d): again", err);
	}
	if (k_uptime_get() >= deadline_ms) {
		LOG_WRN("update: not confirmed in %d s: restart, MCUboot takes the old image back",
			CONFIG_ONRP_NODE_UPDATE_CONFIRM_S);
		sys_reboot(SYS_REBOOT_WARM);
	}
	(void)k_work_schedule_for_queue(node_upd_wq(), &work, K_SECONDS(CHECK_S));
}

void node_upd_confirm_init(void)
{
	uint8_t major, minor;
	uint16_t rev;
	uint32_t build;

	if (mcuboot_swap_type() != BOOT_SWAP_TYPE_REVERT) {
		(void)k_work_submit_to_queue(node_upd_wq(), &left);
		return;
	}
	testing = true;
	deadline_ms = k_uptime_get() + (int64_t)CONFIG_ONRP_NODE_UPDATE_CONFIRM_S * 1000;
	if (node_upd_running(&major, &minor, &rev, &build) == 0) {
		LOG_INF("update: %u.%u.%u+%u runs on test: it confirms itself once its link is up, "
			"else MCUboot goes back in %d s", major, minor, rev, build,
			CONFIG_ONRP_NODE_UPDATE_CONFIRM_S);
	}
	(void)k_work_schedule_for_queue(node_upd_wq(), &work, K_SECONDS(CHECK_S));
}

bool node_upd_testing(uint32_t *left_s)
{
	int64_t left = deadline_ms - k_uptime_get();

	*left_s = testing && left > 0 ? (uint32_t)(left / 1000) : 0U;
	return testing;
}
