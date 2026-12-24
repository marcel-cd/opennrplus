// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: its slot from a Resource Allocation IE (TS 103 636-4
 * 6.4.3.3) — in the Association Response (pt_resp.c), or later in a DL
 * from its FT (5.4.2: "send selected resources in Resource allocation
 * IE"), which moves it: its slot met a router's new one (rule
 * T3) or did not reach its quality (5.4.3: "if new resources for scheduled
 * access data transfer are received from the RD in FT mode: start using
 * the new resources"). Taken from the frame its SFN value names, after
 * the one it came in; link, HARQ and queue go on. The FT repeats the IE
 * until it hears the PT in the new slot: the same slot again changes
 * nothing.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

bool mac_pt_alloc_usable(const struct onrp_mac_res_alloc *r)
{
	return r->alloc_type == ONRP_MAC_ALLOC_DL_UL && r->repeat == ONRP_MAC_REPEAT_FRAMES &&
	       r->repetition != 0 && r->sfn;
}

uint8_t mac_pt_alloc_len(const struct onrp_mac_res_alloc *r)
{
	return (uint8_t)(r->res[1].len_slots ? 2U * r->res[1].length : r->res[1].length);
}

uint32_t mac_pt_alloc_first(const struct onrp_mac_res_alloc *r, uint32_t f, uint8_t sfn)
{
	uint8_t d = (uint8_t)(r->sfn_value - sfn);

	return f + (d != 0 ? d : 256U);
}

bool mac_pt_alloc_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;

	if (!mac_pt_alloc_usable(r)) {
		return false;
	}
	as->len = mac_pt_alloc_len(r);
	as->alloc = (struct onrp_mac_alloc){
		.valid = true,
		.part = as->len,
		.repeat = r->repetition,
		/* The FT's: it counts the same. */
		.listen_every = mac->pt->lk.listen_every,
		.first = mac_pt_alloc_first(r, f, mac_pt_frame_sfn(mac, f)),
	};
	as->dl_start = r->res[0].start_subslot;
	as->ul_start = r->res[1].start_subslot;
	as->first_sfn = r->sfn_value;
	return true;
}

void mac_pt_alloc_moved(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
			uint64_t now)
{
	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	const struct onrp_mac_pt_assoc was = *as;

	if (as->state != ONRP_MAC_ASSOC_DONE || !was.alloc.valid) {
		return;
	}
	if (!mac_pt_alloc_take(mac, r, f)) {
		*as = was; /* not one it can use: the old one goes on */
		return;
	}
	if (as->alloc.repeat == was.alloc.repeat && as->ul_start == was.ul_start &&
	    as->dl_start == was.dl_start && as->len == was.len &&
	    as->alloc.first % as->alloc.repeat == was.alloc.first % was.alloc.repeat) {
		return; /* the slot it uses */
	}
	mac->stats.moved++;
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x moves it to a new slot (subslot %u, every %u frames)",
		(unsigned int)mac->pt->ft.long_id, as->ul_start, as->alloc.repeat);
	/* Heard there at once (a keep-alive, 5.8.7): its FT serves the old
	 * slot until then, and keeps others off it (impl.: not a keep-alive
	 * period later). */
	mac->pt->d.hello = true;
	mac->pt->d.moved_frame = f;
	mac_pt_data_realloc(mac, now);
}
