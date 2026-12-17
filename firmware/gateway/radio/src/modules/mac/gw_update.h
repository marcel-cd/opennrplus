// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_update — the gateway radio as the node update's first parent
 * (TS 103 874-4, doc/node/update.org). Its update store is the
 * host's (`U` frames, doc/gateway/host-link.org): a read asks the host
 * and is done when the block comes. The host's OTA Control Element goes
 * into the CDD under the host's number (the host is its master, C2); the
 * file it names is held — checked by reading it back — and offered to
 * the children.
 */

#ifndef GW_UPDATE_H_
#define GW_UPDATE_H_

#include <onrp/ota.h>

/* The store for the node's configuration; registers the link handlers. */
const struct onrp_ota_store *gw_update_init(void);

/* The FT started (anew): the host's control element and number go into
 * its CDD again — a new sink identity starts an empty one — and the file
 * it names is held again. */
void gw_update_started(void);
/* The host's number of the update's control, 0 none yet. */
uint8_t gw_update_host_seq(void);

/* The reads of the host's file over the link: how many, octets, their
 * time there and back (µs: all, the longest), the ones the host did not
 * answer; the control element and its CDD number as the host gave them. */
struct gw_update_stats {
	uint32_t reads, octets, timeouts;
	uint64_t us;
	uint32_t us_max;
	bool have_ctl;
	struct onrp_ota_ctl ctl;
	uint8_t seq;
};
void gw_update_stats(struct gw_update_stats *st);

#endif /* GW_UPDATE_H_ */
