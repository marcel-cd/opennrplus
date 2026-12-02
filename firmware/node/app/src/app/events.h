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

/* The join (plan 01 5.2 / 5.3): started, the node joined, or it ended
 * without (refused, failed, stopped). Published by the join client;
 * consumed by the LED. No payload. */
TB_EVENT_GLOBAL(APP, JOIN_STARTED);
TB_EVENT_GLOBAL(APP, JOINED);
TB_EVENT_GLOBAL(APP, JOIN_ENDED);

/* The member's link (5.3), from the MAC's PT (not a pledge's): it
 * searches its network (started, or the association lost, released or
 * rejected), it is associated, or the MAC stopped. Published by node_mac;
 * consumed by the LED and the sensor app. No payload. */
TB_EVENT_GLOBAL(APP, LINK_SEARCH);
TB_EVENT_GLOBAL(APP, LINK_UP);
TB_EVENT_GLOBAL(APP, LINK_OFF);

/* A short press of the button while the node is a member (5.3).
 * Published by the join button; consumed by the sensor app and the LED.
 * No payload. */
TB_EVENT_GLOBAL(APP, BUTTON);

#endif /* APP_EVENTS_H_ */
