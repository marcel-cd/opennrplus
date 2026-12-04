// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * diag.c — diagnostics on the host link (plan 6.2,
 * doc/gateway/host-link.org): the host's `?D` asks for a round, the radio
 * answers one `!D` per section — the onrp.diag.Report as the MAC module
 * encoded it (mac/gw_diag.c), which the host forwards unread.
 *
 *   ?D  seq(4)
 *   !D  seq(4) report[]
 */

#include <errno.h>
#include <string.h>

#include <zephyr/sys/byteorder.h>

#include "link_priv.h"

static link_diag_cb_t diag_cb;

void link_diag_set(link_diag_cb_t cb)
{
	diag_cb = cb;
}

void link_diag_on_query(const uint8_t *f, size_t len)
{
	if (len != 6U) {
		link_counters.unknown++;
		return;
	}
	if (diag_cb != NULL) {
		diag_cb(sys_get_le32(&f[2]));
	}
}

int link_diag_send(uint32_t seq, const uint8_t *report, size_t len)
{
	static uint8_t out[FRAME_MAX]; /* the link work queue only */

	if (len > sizeof(out) - 6U) {
		return -EMSGSIZE;
	}
	out[0] = TAG_CTRL_REPLY;
	out[1] = 'D';
	sys_put_le32(seq, &out[2]);
	memcpy(&out[6], report, len);
	return link_send(out, len + 6U);
}
