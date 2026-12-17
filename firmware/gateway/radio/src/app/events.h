// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 * link/ctrl.c; consumed by mac/gw_mac.c. Read the values with
 * link_net_cfg_get(). No payload. */
TB_EVENT_GLOBAL(LINK, NET_CFG);

/* The host pushed the MAC configuration (`!C`, rule C2), or an empty one
 * (it has none). Published by link/mac_cfg.c; consumed by
 * mac/gw_mac_cfg.c. Read it with link_mac_cfg_get(). No payload. */
TB_EVENT_GLOBAL(LINK, MAC_CFG);

/* The MAC FT started (beacons) / stopped. Published by mac/gw_mac.c;
 * consumed by link/ctrl.c (heartbeat state "MAC running"). No payload. */
TB_EVENT_GLOBAL(APP, MAC_UP);
TB_EVENT_GLOBAL(APP, MAC_DOWN);

#endif /* APP_EVENTS_H_ */
