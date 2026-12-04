// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Diagnostics on command (plan 01 6.2, doc/stack/diagnostics.org): the
 * operator's DiagCommand (the sensor app passes it on) turns them on for
 * a time; until then a round every interval — one onrp.diag.Report per
 * section (mac, mac_stats, data, net, system) to the backend, as the
 * sensor reports. Its own thread; only with CONFIG_ONRP_NODE_DIAG, a stub
 * otherwise.
 */

#ifndef NODE_DIAG_H_
#define NODE_DIAG_H_

#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_DIAG)

/* seconds 0: off. The interval is clamped to 10 s .. 1 h, the time to a day. */
void node_diag_command(uint32_t seconds, uint32_t interval_s);

#else

static inline void node_diag_command(uint32_t seconds, uint32_t interval_s)
{
	(void)seconds;
	(void)interval_s;
}

#endif

#endif /* NODE_DIAG_H_ */
