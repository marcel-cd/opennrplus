// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the broadcast window's status and payload limit (plan 7.1b;
 * <onrp/mac/win.h>) — an FT's window, a PT's listening in its parent's.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

void mac_ft_win_count(const struct onrp_mac *mac, uint8_t *told, uint8_t *total)
{
	*told = *total = 0;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		*told += c->used && c->win == ONRP_MAC_WIN_TOLD;
		*total += c->used && (c->win == ONRP_MAC_WIN_TOLD || c->win == ONRP_MAC_WIN_ADD);
	}
}

size_t onrp_mac_win_max(const struct onrp_mac *mac)
{
	const struct onrp_mac_ft_win *w;
	bool sec;
	int n;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT || !mac->ft.win.open) {
		return 0;
	}
	w = &mac->ft.win;
	sec = mac_sec_on(mac);
	/* RD Broadcasting header (6.3.3.4), Security Info IE (6.4.3.1) and
	 * the MIC (5.9.1.2), the SDU's mux header (MAC_Ext 01 + length). */
	n = onrp_phy_tbs_bytes(w->mcs, w->part) - (int)ONRP_MAC_HDR_LEN_RD_BROADCAST -
	    (sec ? 7 + (int)ONRP_SEC_MIC_LEN : 0) - 2;
	return (size_t)ONRP_CLAMP(n, 0, (int)ONRP_MAC_SDU_MAX);
}

bool onrp_mac_win_is_open(const struct onrp_mac *mac)
{
	return mac != NULL && mac->env != NULL && mac->role == ONRP_MAC_ROLE_FT && mac->ft.win.open;
}

int onrp_mac_win_status(const struct onrp_mac *mac, struct onrp_mac_win_status *st)
{
	if (mac == NULL || mac->env == NULL || st == NULL) {
		return -EINVAL;
	}
	memset(st, 0, sizeof(*st));
	if (mac->role == ONRP_MAC_ROLE_PT) {
		const struct onrp_mac_pt_win *p = &mac->pt.win;

		st->listening = p->on;
		st->parent = p->on ? mac->pt.ft.long_id : 0U;
		st->start = p->start;
		st->len = p->len;
		st->rx = p->rx_n;
		st->got = p->got;
		return 0;
	}

	const struct onrp_mac_ft_win *w = &mac->ft.win;
	uint8_t told, total;

	mac_ft_win_count(mac, &told, &total);
	st->open = w->open;
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		st->closing |= mac->ft.child[i].used && mac->ft.child[i].win == ONRP_MAC_WIN_END;
	}
	st->block = w->block;
	st->start = w->open ? mac_ft_win_dl(mac) : 0U;
	st->len = w->open ? w->part : 0U;
	st->mcs = w->mcs;
	st->told = told;
	st->total = total;
	for (unsigned int i = 0; i < ONRP_MAC_WIN_QUEUE; i++) {
		st->queued += w->q[i].used;
	}
	st->sent = w->sent;
	st->skipped = w->skipped;
	st->max = onrp_mac_win_max(mac);
	return 0;
}
