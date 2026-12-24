// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger's FT: our Network ID, route cost 0, beacons, a door and
 * answers as any FT — but not our keys, so nothing it seals opens here
 * and no request of ours opens there. It invents Long RD IDs as it likes.
 */

#ifndef ONRP_TEST_SIM_FAKE_FT_H_
#define ONRP_TEST_SIM_FAKE_FT_H_

#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/sim.h>

#include "mesh_net.h"

#define FAKE_ID 0x00000900U /* the first ID it invents, then upwards */
#define FAKES   3

/* Fake n (0 .. FAKES - 1) at (x, y) metres on `channel`, not started;
 * only node `near` of the mesh hears it (-1: all do). */
struct onrp_mac *fake_ft(struct mesh *m, int n, int32_t x, int32_t y, uint16_t channel, int near);
/* From its next beacon on: an ID never seen before. */
void fake_ft_new_id(struct onrp_mac *fake);
/* The requests it got (sealed with keys it does not hold). */
uint32_t fake_ft_asked(const struct onrp_mac *fake);

#endif /* ONRP_TEST_SIM_FAKE_FT_H_ */
