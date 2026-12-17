// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data_ref — what became of a message to a node that the host sent
 * with a reference (`Q`, link version 14; doc/gateway/host-link.org).
 * The node's handle for each such message is kept until the node's word
 * on it comes (its thread); that word is queued and goes to the host as
 * `R` from the tybus thread, as the uplinks do (the link's send blocks).
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "gw_data.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_data, CONFIG_APP_LOG_LEVEL);

/* As many as the data service takes at a time, and two more that it
 * refused meanwhile. */
struct pending {
	int handle; /* 0: free */
	uint16_t ref;
};
struct result {
	uint16_t ref;
	bool delivered;
};
static struct pending pend[CONFIG_ONRP_NET_TX_BUFS + 2];
static K_MUTEX_DEFINE(pend_lock);
K_MSGQ_DEFINE(results, sizeof(struct result), ARRAY_SIZE(pend), 2);

void gw_ref_result(uint16_t ref, bool delivered)
{
	const struct result r = {.ref = ref, .delivered = delivered};

	if (k_msgq_put(&results, &r, K_NO_WAIT) != 0) {
		LOG_WRN("message %u: its result not told to the host (queue full)", ref);
		return;
	}
	gw_data_kick();
}

void gw_ref_sent(int handle, bool delivered)
{
	uint16_t ref = 0;

	k_mutex_lock(&pend_lock, K_FOREVER);
	for (size_t i = 0; i < ARRAY_SIZE(pend); i++) {
		if (pend[i].handle == handle) {
			ref = pend[i].ref;
			pend[i].handle = 0;
		}
	}
	k_mutex_unlock(&pend_lock);
	if (ref != 0U) {
		gw_ref_result(ref, delivered);
	}
}

void gw_ref_pending(int handle, uint16_t ref)
{
	bool kept = false;

	k_mutex_lock(&pend_lock, K_FOREVER);
	for (size_t i = 0; !kept && i < ARRAY_SIZE(pend); i++) {
		if (pend[i].handle == 0) {
			pend[i] = (struct pending){.handle = handle, .ref = ref};
			kept = true;
		}
	}
	k_mutex_unlock(&pend_lock);
	if (!kept) {
		gw_ref_result(ref, false); /* no place to wait for its word */
	}
}

void gw_ref_flush(void)
{
	struct result r;

	while (k_msgq_get(&results, &r, K_NO_WAIT) == 0) {
		int err = link_down_result(r.ref, r.delivered);

		LOG_INF("R to the host: message %u %s%s", r.ref,
			r.delivered ? "delivered" : "not delivered", err ? " — link send failed" : "");
	}
}
