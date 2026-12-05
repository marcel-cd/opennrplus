// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_button — the user's join intent (rule J2, Local): sw0 held 3 s
 * starts a join (onrp_node_join()); a member's short press is the sensor
 * app's (APP_EVENT_BUTTON). The join itself is the stack's
 * (<onrp/node_join.h>, plan 4.5n).
 */

#ifndef JOIN_BUTTON_H_
#define JOIN_BUTTON_H_

#if defined(CONFIG_ONRP_NODE_JOIN)
int join_button_init(void);
#else
static inline int join_button_init(void)
{
	return 0;
}
#endif

#endif /* JOIN_BUTTON_H_ */
