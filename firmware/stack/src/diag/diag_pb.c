// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The stack's state as onrp.diag messages (<onrp/diag_pb.h>, plan 01
 * 6.2): field by field, names as in the C structs.
 */

#include <string.h>

#include <onrp/diag_pb.h>

bool onrp_diag_sec_encode(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	const struct onrp_diag_sec *sec = *arg;

	return pb_encode_tag_for_field(s, f) && pb_encode_submessage(s, sec->fields, sec->msg);
}

static void link_of(onrp_diag_Link *o, const struct onrp_airtime_link *l)
{
	o->repetition = l->repetition;
	o->length = l->length;
	o->listen_every = l->listen_every;
	o->always_listen = l->always_listen;
}

static void alloc_of(onrp_diag_Alloc *o, const struct onrp_mac_alloc_info *a)
{
	o->valid = a->valid;
	o->block = a->block;
	o->ul_start = a->ul_start;
	o->dl_start = a->dl_start;
	o->len = a->len;
	o->repeat = a->repeat;
	o->listen_every = a->listen_every;
	o->first_sfn = a->first_sfn;
	o->next_sfn = a->next_sfn;
}

void onrp_diag_mac_state(onrp_diag_MacState *o, const struct onrp_mac_status *st)
{
	const struct onrp_mac_data_status *d = &st->data;

	o->role = st->role;
	o->state = st->state;
	o->long_id = st->long_id;
	o->short_id = st->short_id;
	o->carrier = st->carrier;
	o->mcs = st->mcs;
	o->frame = st->frame;
	o->scan_valid = st->scan_valid;
	o->children = st->children;
	o->children_max = st->children_max;
	o->join_left_s = st->join_left_s;
	o->ft_long_id = st->ft_long_id;
	o->ft_short_id = st->ft_short_id;
	o->drift_ppb = st->drift_ppb;
	o->drift_valid = st->drift_valid;
	o->rssi_2 = st->rssi_2;
	o->route_cost = st->route_cost;
	o->candidates = st->candidates;
	o->assoc = st->assoc;
	o->cw = st->cw;
	o->hold_ms = st->hold_ms;
	o->has_alloc = true;
	alloc_of(&o->alloc, &st->alloc);
	o->has_link = true;
	link_of(&o->link, &st->link);
	o->link_hpc = d->link;
	o->t2_only = d->t2_only;
	o->t2_valid = d->t2_valid;
	o->t2_corr = d->t2_corr;
	o->t2_max = d->t2_max;
	o->t2_age_ms = d->t2_age_ms;
	o->queued = d->queued;
	o->data_missed = d->missed;
}

void onrp_diag_mac_stats(onrp_diag_MacStats *o, const struct onrp_mac_stats *s)
{
	o->tx = s->tx;
	o->tx_err = s->tx_err;
	o->rx = s->rx;
	o->rx_err = s->rx_err;
	o->rx_bad = s->rx_bad;
	o->late = s->late;
	o->scans = s->scans;
	o->beacons = s->beacons;
	o->missed = s->missed;
	o->syncs = s->syncs;
	o->lost = s->lost;
	o->ra_tx = s->ra_tx;
	o->ra_busy = s->ra_busy;
	o->ra_noresp = s->ra_noresp;
	o->resp_late = s->resp_late;
	o->resp_state = s->resp_state;
	o->resp_sender = s->resp_sender;
	o->assoc_req = s->assoc_req;
	o->assoc_ok = s->assoc_ok;
	o->assoc_rej = s->assoc_rej;
	o->releases = s->releases;
	o->sec_err = s->sec_err;
	o->replay = s->replay;
}

void onrp_diag_data_stats(onrp_diag_DataStats *o, const struct onrp_mac_data_stats *s)
{
	o->tbs = s->tbs;
	o->acked = s->acked;
	o->nacked = s->nacked;
	o->retx = s->retx;
	o->failed = s->failed;
	o->rx = s->rx;
	o->dup = s->dup;
	o->resp = s->resp;
	o->miss = s->miss;
	o->keepalive = s->keepalive;
	o->forgotten = s->forgotten;
	o->t2 = s->t2;
	o->late = s->late;
	o->win_err = s->win_err;
	o->ra_tx = s->ra_tx;
	o->ra_rx = s->ra_rx;
}

void onrp_diag_net_stats(onrp_diag_NetStats *o, const struct onrp_net_stats *s)
{
	o->in = s->in;
	o->out = s->out;
	o->pdu_out = s->pdu_out;
	o->retx = s->retx;
	o->seg_in = s->seg_in;
	o->unknown_ep = s->unknown_ep;
	o->too_long = s->too_long;
	o->bad_hdr = s->bad_hdr;
	o->not_ours = s->not_ours;
	o->dup = s->dup;
	o->discarded = s->discarded;
	o->join_only = s->join_only;
	o->expired = s->expired;
	o->lost = s->lost;
}

void onrp_diag_fmap(onrp_diag_FrameMap *o, const struct onrp_mac_fmap_info *f)
{
	o->beacon_len = f->beacon_len;
	o->pitch = f->pitch;
	o->blocks = f->blocks;
	o->ul_len = f->ul_len;
	o->gap = f->gap;
	o->dl_len = f->dl_len;
	o->guard = f->guard;
	o->door_start = f->door_start;
	o->door_len = f->door_len;
	o->door_ann_start = f->door_ann_start;
	o->door_ann_len = f->door_ann_len;
	o->resp_block = f->resp_block;
	o->busy = f->busy;
	o->busy_valid = f->busy_valid;
}

void onrp_diag_child(onrp_diag_Child *o, const struct onrp_mac_child_info *c)
{
	o->long_id = c->long_id;
	o->short_id = c->short_id;
	o->power_const = c->power_const;
	o->ft_mode = c->ft_mode;
	if (c->profile != NULL) {
		strncpy(o->profile, c->profile, sizeof(o->profile) - 1);
	}
	o->has_link = true;
	link_of(&o->link, &c->link);
	o->sec = c->sec;
	o->pledge = c->pledge;
	o->release_pending = c->release_pending;
	o->has_alloc = true;
	alloc_of(&o->alloc, &c->alloc);
	o->last_seen_ms = c->last_seen_ms;
	o->rssi_2 = c->rssi_2;
	o->snr = c->snr;
	o->t2_valid = c->t2_valid;
	o->t2_corr = c->t2_corr;
	o->queued = c->queued;
}
