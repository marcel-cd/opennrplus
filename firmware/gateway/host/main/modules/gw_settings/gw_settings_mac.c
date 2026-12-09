// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file gw_settings_mac.c
 * @brief The starting values of the MAC settings in the gateway's
 *        settings report (Settings.mac_initial, plan 4.10b): the host's
 *        — it holds them and puts the cloud's changes on top
 *        (net_config_cfg.c, rule C2); its radio has none and reports
 *        none. Every field of the host's starting configuration, and
 *        each tunable field of the radio's airtime profiles as its
 *        firmware has it (`!A`): the profiles are the radio's code.
 */

#include "gw_settings_priv.h"

#include <stdlib.h>

#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

/* A profile's tunable bit in `!A` and that field's number in the
 * configuration (onrp.cfg.AirtimeField, doc/gateway/host-link.org); the
 * length (bit 1) is never tunable. */
#define BIT_REPETITION    (1u << 0)
#define BIT_LISTEN_EVERY  (1u << 2)
#define BIT_ALWAYS_LISTEN (1u << 3)

/* What a report is put together in: on the heap, not on slip_rx's stack. */
struct work {
	onrp_cfg_MacConfig m; /* first: the caller frees it */
	struct onrp_mac_cfg c;
	slip_airtime_profile_t pol[SLIP_AIRTIME_MAX];
};

static void entry(onrp_cfg_MacConfig *m, const slip_airtime_profile_t *p, uint8_t bit,
		  onrp_cfg_AirtimeField field, int32_t value)
{
	if ((p->tunable & bit) == 0 ||
	    m->airtime_count >= sizeof(m->airtime) / sizeof(m->airtime[0])) {
		return;
	}
	m->airtime[m->airtime_count++] =
		(onrp_cfg_Airtime){.profile = p->id, .field = field, .value = value};
}

onrp_cfg_MacConfig *gw_settings_mac_initial(void)
{
	struct work *w = malloc(sizeof(*w));
	unsigned n;

	if (w == NULL) {
		return NULL;
	}
	net_config_cfg_initial(&w->c);
	onrp_mac_cfg_to_pb(&w->c, &w->m);
	w->m.airtime_count = 0; /* the host's own registry: not the radio's profiles */
	n = slip_bridge_airtime(w->pol, NULL);
	for (unsigned i = 0; i < n; i++) {
		const slip_airtime_profile_t *p = &w->pol[i];

		entry(&w->m, p, BIT_REPETITION, onrp_cfg_AirtimeField_AIRTIME_REPETITION,
		      p->repetition);
		entry(&w->m, p, BIT_LISTEN_EVERY, onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY,
		      p->listen_every);
		entry(&w->m, p, BIT_ALWAYS_LISTEN, onrp_cfg_AirtimeField_AIRTIME_ALWAYS_LISTEN,
		      p->always_listen ? 1 : 0);
	}
	return &w->m;
}
