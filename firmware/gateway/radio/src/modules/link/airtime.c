// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * airtime.c — `!A` the radio's airtime profiles to the host (plan 4.7,
 * doc/gateway/host-link.org): the stack's default and the network app's
 * (mac/gw_airtime.c), for the cloud's UI. Sent after every `!V`; the
 * profiles are code, so they change only with the firmware; a length
 * left to the network is reported as the network's (plan 4.10). The
 * configuration sets a profile's fields by its id (onrp.cfg.Airtime, plan
 * 4.5d-3a); name and label are for people.
 *
 *   '!' 'A' count(1) { id(1) name_len(1) name label_len(1) label
 *                      tunable(1) repetition(1) length(1)
 *                      listen_every(1) always_listen(1) } × count
 */

#include <string.h>

#include <onrp/mac/airtime.h>

#include "link_priv.h"

#define ONE_MAX (3U + ONRP_AIRTIME_NAME_MAX + ONRP_AIRTIME_LABEL_MAX + 5U)
BUILD_ASSERT(3U + ONRP_AIRTIME_PROFILES_MAX * ONE_MAX <= FRAME_MAX, "`!A` fits a link frame");

static K_MUTEX_DEFINE(lock);

void link_airtime_announce(void)
{
	static uint8_t out[3U + ONRP_AIRTIME_PROFILES_MAX * ONE_MAX];
	const struct onrp_airtime_profile *p;
	size_t pos = 3;
	unsigned int n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	out[0] = TAG_CTRL_REPLY;
	out[1] = 'A';
	for (unsigned int i = 0; (p = onrp_airtime_profile_at(i)) != NULL; i++) {
		size_t nl = strlen(p->name), ll = strlen(p->label);

		out[pos++] = p->id;
		out[pos++] = (uint8_t)nl;
		memcpy(&out[pos], p->name, nl);
		pos += nl;
		out[pos++] = (uint8_t)ll;
		memcpy(&out[pos], p->label, ll);
		pos += ll;
		out[pos++] = p->tunable;
		out[pos++] = p->link.repetition;
		/* Length 0: the network's, the settings file's (plan 4.10). */
		out[pos++] = p->link.length != ONRP_AIRTIME_LENGTH_NETWORK ? p->link.length
									    : CONFIG_ONRP_NET_PART_LEN;
		out[pos++] = p->link.listen_every;
		out[pos++] = p->link.always_listen ? 1U : 0U;
		n++;
	}
	out[2] = (uint8_t)n;
	(void)link_send(out, pos);
	k_mutex_unlock(&lock);
}
