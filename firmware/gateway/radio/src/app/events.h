// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * events.h — cross-module tybus events (publisher and subscriber in
 * different .c files). Module-private events stay in their .c via
 * TB_EVENT_NAME. Storage is in events.c.
 */

#ifndef APP_EVENTS_H_
#define APP_EVENTS_H_

#include <tybus/tybus.h>

/* The DECT PHY is up (modem initialised, configured, activated).
 * Published by app.c; consumed by link/ctrl.c (heartbeat state). */
TB_EVENT_GLOBAL(APP, PHY_UP);

/* The DECT PHY failed to come up (wrong modem firmware, …). Published
 * by app.c; consumed by link/ctrl.c. */
TB_EVENT_GLOBAL(APP, PHY_FAILED);

/* The host pushed a new network configuration (`!F`). Published by
 * link/ctrl.c; the MAC will consume it (plan task 4.2). Read the values with
 * link_net_cfg_get(). No payload. */
TB_EVENT_GLOBAL(LINK, NET_CFG);

#endif /* APP_EVENTS_H_ */
