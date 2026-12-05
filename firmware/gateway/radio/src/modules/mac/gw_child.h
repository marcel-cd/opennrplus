// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_child — children joining and leaving, to the host as `E` frames
 * (doc/gateway/host-link.org): named by the fleet table's EUI-64, else by
 * the pseudo EUI-64 of their Long RD ID (onrp/id.h); their number into
 * the heartbeat. Queued from the node's child hook, sent from the tybus
 * thread (link_send() is the tybus thread's).
 */

#ifndef GW_CHILD_H_
#define GW_CHILD_H_

#include <onrp/node.h>

void gw_child_init(void);

/* The node's child hook (its thread): one came or went — also one
 * forgotten after keepalive.forget_after UL periods (4.2f). */
void gw_child_on_child(const struct onrp_node_child *c);

#endif /* GW_CHILD_H_ */
