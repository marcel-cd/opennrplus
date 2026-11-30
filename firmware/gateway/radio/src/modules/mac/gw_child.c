// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_child — see gw_child.h.
 */

#include <zephyr/kernel.h>

#include <tybus/tybus.h>

#include "gw_child.h"
#include "gw_mac.h"
#include "link.h"

struct child_evt {
	uint8_t ev;           /* enum link_child_event */
	uint32_t long_id;
};

K_MSGQ_DEFINE(child_q, sizeof(struct child_evt), 8, 4);
TB_EVENT_NAME(GWMAC, CHILD);

void gw_child_on_assoc(const struct onrp_mac_assoc_ind *a)
{
	struct child_evt e = {.long_id = a->peer_long_id};

	if (a->event == ONRP_MAC_ASSOC_ACCEPTED) {
		e.ev = LINK_CHILD_JOINED;
	} else if (a->event == ONRP_MAC_ASSOC_RELEASED || a->event == ONRP_MAC_ASSOC_LOST) {
		e.ev = LINK_CHILD_LOST;
	} else {
		return;
	}
	if (k_msgq_put(&child_q, &e, K_NO_WAIT) == 0) {
		(void)tyBusPublish(GWMAC_EVENT_CHILD, NULL, 0);
	}
}

/* tybus thread: `E` frames, the fleet table's EUI-64 or the pseudo one. */
static void on_child(const TyBusEvent *ev)
{
	struct child_evt e;
	struct onrp_mac_status st;

	ARG_UNUSED(ev);
	while (k_msgq_get(&child_q, &e, K_NO_WAIT) == 0) {
		uint8_t eui[LINK_EUI64_LEN];

		link_eui_of(e.long_id, eui);
		(void)link_child_event((enum link_child_event)e.ev, eui, e.long_id);
	}
	if (gw_mac_status(&st) == 0) {
		link_children_set(st.children);
	}
}

static const TyBusStateTableRow table[] = {
	{NULL, GWMAC_EVENT_CHILD, NULL, on_child, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_child", table, TB_ROW_COUNT(table), NULL);

void gw_child_init(void)
{
	tyBusSubscribe(&sub);
}
