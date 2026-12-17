// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * radio_gap — bench experiment for the frame map's guard (radio_gap.c,
 * doc/stack/mac.org, the bench test of the frame-map guard): a TX of 2 subslots, then an RX
 * `gap` ticks after its end; the OP_DONE results of both.
 */

#ifndef RADIO_GAP_H_
#define RADIO_GAP_H_

#include <stdint.h>

struct onrp_phy_evt;

/* Every PHY event (the backend's event thread); takes only its own. */
void radio_gap_on_phy_evt(const struct onrp_phy_evt *evt);

/* One measurement (blocking, up to 0.5 s); results are enum
 * onrp_phy_result. 0, or an errno of the requests. Nothing else may use
 * the radio meanwhile. */
int radio_gap_measure(uint32_t gap, uint8_t *tx_result, uint8_t *rx_result);

#endif /* RADIO_GAP_H_ */
