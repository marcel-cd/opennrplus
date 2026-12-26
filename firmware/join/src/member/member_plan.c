// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a member gets next (member.h; doc/architecture.org K2,
 * C1). The key change in three phases, as the network's two indexes show
 * it: while the next pair is handed out (newest != seal) a member gets it
 * to hold only — its router may not hold it yet, so it keeps sealing with
 * the old one; once the gateways seal with it (newest == seal) every
 * member is switched, with the pair itself if it still lacks it. The
 * configuration goes along whenever the member runs another version.
 */

#include <string.h>

#include <onrp/join/member.h>

bool onrp_member_plan(const struct onrp_member_net *net, const struct onrp_member_state *st,
		      struct onrp_member_plan *out)
{
	bool switched = net->newest == net->seal;

	memset(out, 0, sizeof(*out));
	out->keys = st->hold != net->newest;
	out->seal = switched && st->seal != net->seal;
	out->cfg = net->cfg_version != 0U && st->cfg_version != net->cfg_version;
	out->key_index = net->newest;
	return out->keys || out->seal || out->cfg;
}

void onrp_member_planned(const struct onrp_member_net *net, const struct onrp_member_plan *p,
			 struct onrp_member_state *st)
{
	if (p->keys) {
		st->hold = p->key_index;
	}
	if (p->seal) {
		st->seal = p->key_index;
	}
	if (p->cfg) {
		st->cfg_version = net->cfg_version;
	}
}

bool onrp_member_forget(struct onrp_member_state *st, uint8_t key_index)
{
	bool named = st->hold == key_index || st->seal == key_index;

	if (st->hold == key_index) {
		st->hold = ONRP_MEMBER_NONE;
	}
	if (st->seal == key_index) {
		st->seal = ONRP_MEMBER_NONE;
	}
	return named;
}
