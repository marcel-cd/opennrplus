// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A stranger's FT beside a mesh (fake_ft.h). */

#include <zephyr/ztest.h>

#include "fake_ft.h"
#include "scenario.h"

static struct onrp_mac fake[FAKES];
static struct ind_log fake_log[FAKES];
static uint32_t next_id;

struct onrp_mac *fake_ft(struct mesh *m, int n, int32_t x, int32_t y, uint16_t channel, int near)
{
	/* Keys of its own. */
	static const uint8_t cipher[16] = {0xBA, 0xD0, 0x01}, integrity[16] = {0xBA, 0xD0, 0x02};
	static struct onrp_mac_cfg cfg[FAKES];
	int ix = node_at(m->w, x, y);

	cfg[n] = cfg_firmware();
	cfg[n].radio.channel = channel;
	next_id = FAKE_ID + FAKES;
	mac_attach(m->w, ix, &fake[n], ONRP_MAC_ROLE_FT, FAKE_ID + (uint32_t)n, &cfg[n],
		   &fake_log[n]);
	zassert_ok(onrp_mac_keys_set(&fake[n], cipher, integrity));
	for (int i = 0; near >= 0 && i < m->n; i++) {
		if (i != near) {
			onrp_sim_link_loss_set(m->w, m->node[i].ix, ix, ONRP_SIM_LOSS_BLOCKED);
		}
	}
	return &fake[n];
}

void fake_ft_new_id(struct onrp_mac *f)
{
	f->long_id = next_id++;
	f->ft->route_sink = f->long_id;
}

uint32_t fake_ft_asked(const struct onrp_mac *f)
{
	return f->stats.sec_err;
}
