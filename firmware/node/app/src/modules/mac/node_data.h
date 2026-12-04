// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_data — application data of the PT through DLC + CVG (4.3a,
 * <onrp/net.h>, doc/stack/dlc.org): payloads up to the backend on an
 * endpoint (the application one numbered, duplicates removed; longer
 * than one uplink in CVG segments), what comes down logged (text if
 * printable, else hex). Serves the application, CoJP and CoJP
 * management endpoints; CoJP itself comes with 4.3b (logged until then).
 * Shell: node_data_shell.c; `mac report`: node_report.c.
 */

#ifndef NODE_DATA_H_
#define NODE_DATA_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>

/* Set up the service for our Long RD ID (from node_mac_init()). */
void node_data_init(uint32_t long_id);

/* A MAC indication (node_mac.c, the MAC lock held): data in, segments
 * out, and the payload limits once associated. */
void node_data_on_ind(struct onrp_mac *mac, const struct onrp_mac_ind *ind);

/* A payload to the backend on endpoint `ep`, in CVG segments if longer
 * than one uplink: our handle (>= 1), or -EAGAIN not running / not
 * associated, -EMSGSIZE longer than node_data_max(), -ENOBUFS too many
 * waiting, or another negative errno. */
int node_data_send(uint16_t ep, const uint8_t *data, size_t len);
/* The largest application payload (the reassembly limit, 256 octets). */
size_t node_data_max(void);

/* The DLC / CVG counters. */
void node_data_stats(struct onrp_net_stats *out);

/* `mac report`: an onrp.mesh.Envelope with an OnrpStatusReport (uptime,
 * RSSI of the FT, depth 1) on the application endpoint. The handle or a
 * negative errno; *len: the encoded Envelope. node_report.c. */
int node_report_send(size_t *len);

#endif /* NODE_DATA_H_ */
