// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the backend sends a node (an onrp.mesh.Envelope on the application
 * endpoint), on every member: the DiagCommand (plan 01 6.2) for each node;
 * the operator's OnrpLedSet and the OnrpEventAck of the events' outbox
 * (plan 01 4.5f) to the sensor app where there is one.
 */

#ifndef DOWNLINK_H_
#define DOWNLINK_H_

#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_JOIN)

/* From node_data (the MAC's context): queued, decoded on the system work
 * queue. */
void downlink_on_data(const uint8_t *data, size_t len);

#else

static inline void downlink_on_data(const uint8_t *data, size_t len)
{
	(void)data;
	(void)len;
}

#endif

#endif /* DOWNLINK_H_ */
