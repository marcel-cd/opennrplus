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

/* The join: started, the node joined, or it ended
 * without (refused, failed, stopped). Published by the join client;
 * consumed by the LED. No payload. */
TB_EVENT_GLOBAL(APP, JOIN_STARTED);
TB_EVENT_GLOBAL(APP, JOINED);
TB_EVENT_GLOBAL(APP, JOIN_ENDED);

/* The member's link, from the MAC's PT (not a pledge's): it
 * searches its network (started, or the association lost, released or
 * rejected), it is associated, or the MAC stopped. Published by node_mac;
 * consumed by the LED and the sensor app. No payload. */
TB_EVENT_GLOBAL(APP, LINK_SEARCH);
TB_EVENT_GLOBAL(APP, LINK_UP);
TB_EVENT_GLOBAL(APP, LINK_OFF);

/* A short press of the button while the node is a member.
 * Published by the join button; consumed by the sensor app and the LED.
 * No payload. */
TB_EVENT_GLOBAL(APP, BUTTON);

#endif /* APP_EVENTS_H_ */
