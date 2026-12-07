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
#include <onrp/node.h>

/* The endpoints the node serves (TS 103 636-5 6.2.4.2). */
extern const struct onrp_node_ep node_data_eps[];
extern const uint8_t node_data_n_eps;

/* The node's data hook (its thread): a message for one of them. */
void node_data_on_msg(const struct onrp_node_msg *msg);

/* A payload to the backend on endpoint `ep`, in CVG segments if longer
 * than one uplink: our handle (>= 1), or -EAGAIN not running / not
 * associated, -EMSGSIZE longer than node_data_max(), -ENOBUFS too many
 * waiting, or another negative errno. qos: ONRP_NODE_QOS_1 (the
 * application endpoint only) is repeated until the gateway's radio
 * confirmed it, and waits for a link instead of -EAGAIN (rule Q1). */
int node_data_send(uint16_t ep, enum onrp_node_qos qos, const uint8_t *data, size_t len);
/* The largest application payload (the reassembly limit, 256 octets). */
size_t node_data_max(void);

/* The DLC / CVG counters. */
void node_data_stats(struct onrp_net_stats *out);

/* `mac report [n]`: an onrp.mesh.Envelope with an OnrpStatusReport
 * (uptime, RSSI of the FT, depth 1) on the application endpoint; pad_to
 * not 0: padded to that many octets with a field every reader skips — a
 * long message that the host and the backend still take (bench, plan
 * 4.8). The handle or a negative errno (-EINVAL: pad_to too short or
 * past the largest message); *len: the encoded Envelope. node_report.c. */
int node_report_send(size_t pad_to, size_t *len);

#endif /* NODE_DATA_H_ */
