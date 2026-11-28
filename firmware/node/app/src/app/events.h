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
 * Published by app.c after onrp_phy_init() and by the `radio on`
 * command; consumed by pingpong.c. No payload. */
TB_EVENT_GLOBAL(APP, PHY_UP);

/* The DECT PHY is going down on request (`radio off` / `radio
 * shutdown`). Published by the radio command before it powers down;
 * consumed by pingpong.c. No payload. */
TB_EVENT_GLOBAL(APP, PHY_DOWN);

/* The DECT PHY failed to come up (wrong modem firmware, …). Published
 * by app.c; no subscriber yet. No payload. */
TB_EVENT_GLOBAL(APP, PHY_FAILED);

#endif /* APP_EVENTS_H_ */
