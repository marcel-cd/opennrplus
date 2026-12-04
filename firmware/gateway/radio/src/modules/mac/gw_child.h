// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_child — children joining and leaving, to the host as `E` frames
 * (doc/gateway/host-link.org): named by the fleet table's EUI-64, else by
 * the pseudo EUI-64 of their Long RD ID (onrp/id.h); their number into
 * the heartbeat. Queued from the MAC side, sent from the tybus thread
 * (link_send() blocks, the radio thread must not).
 */

#ifndef GW_CHILD_H_
#define GW_CHILD_H_

#include <onrp/mac/core.h>

void gw_child_init(void);

/* An ONRP_MAC_IND_ASSOC (PHY event thread, MAC lock held); also a child
 * forgotten after keepalive.forget_after UL periods (4.2f). */
void gw_child_on_assoc(const struct onrp_mac_assoc_ind *a);

#endif /* GW_CHILD_H_ */
