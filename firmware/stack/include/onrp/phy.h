// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY layer — the bottom of the stack.
 *
 * A thin layer over Nordic's DECT NR+ PHY API (nrf_modem_dect_phy):
 *
 *  - Operations (RX, TX, RSSI) are scheduled in **modem time** (69.12 MHz
 *    ticks). The modem executes them at that time and powers the radio
 *    down in between on its own; the caller only plans.
 *  - Modem callbacks arrive in interrupt context. The PHY layer copies
 *    each one into a `struct onrp_phy_evt` and calls the registered
 *    callback from its own thread (CONFIG_ONRP_PHY_THREAD_PRIORITY), so
 *    the callback may log, lock and schedule the next operation.
 *  - The one exception is the HARQ fast path: a received type 2 header
 *    with format 000 addressed to us is handed to the MAC's hook in the
 *    modem's interrupt, so the response can be scheduled before the
 *    packet has even ended (contract in <onrp/phy/harq.h>).
 *  - TX uses the type 2 physical header, format 001 (no HARQ fields,
 *    TS 103 636-4 6.2.1) unless the caller asks for type 1 (beacons) or
 *    format 000 (HARQ). Format 001 can be received in continuous RX
 *    mode, format 000 cannot (modem limitation).
 *
 * Nothing here is MAC: no beacons, no addressing beyond the physical
 * header's short IDs, no retransmission decisions. The MAC builds on
 * this.
 *
 * The API is split by topic; this header includes all of it:
 *   phy/types.h   modem time, frame geometry, identity constants
 *   phy/plcf.h    physical header (PLCF): fields, feedback, codec
 *   phy/power.h   radio modes, power states
 *   phy/config.h  init, identities, carrier
 *   phy/ops.h     TX / RX / RSSI operations, cancel, modem time
 *   phy/events.h  events and the event callback
 *   phy/harq.h    HARQ fast-path hook contract, response timing
 *   phy/caps.h    modem capabilities and latency info
 *   phy/util.h    TBS, TX power codes, result names
 */

#ifndef ONRP_PHY_H_
#define ONRP_PHY_H_

#include <onrp/phy/types.h>
#include <onrp/phy/plcf.h>
#include <onrp/phy/power.h>
#include <onrp/phy/events.h>
#include <onrp/phy/config.h>
#include <onrp/phy/ops.h>
#include <onrp/phy/harq.h>
#include <onrp/phy/caps.h>
#include <onrp/phy/util.h>

#endif /* ONRP_PHY_H_ */
