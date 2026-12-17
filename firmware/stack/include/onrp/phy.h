// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port — the bottom of the stack, in the standard's terms
 * only (TS 103 636-3 / -4). The hardware behind it is a backend:
 * nrf91 (<onrp/phy/nrf91.h>, Nordic's DECT NR+ PHY modem firmware) or
 * the simulator's sim backend (firmware/stack/sim/).
 *
 *  - Instances: every call takes a struct onrp_phy * (operations table
 *    + backend state + event callback), so many radios can live in one
 *    process (simulator).
 *  - Time: stack ticks (1 / 69.12 MHz, <onrp/phy/types.h>). Operations
 *    (RX, TX, RSSI) are scheduled at absolute times; the radio executes
 *    them then and powers down in between on its own.
 *  - Events (RX, RX error, OP_DONE, RSSI) go to the callback given to
 *    onrp_phy_init(); results are OpenNR+ codes (<onrp/phy/result.h>).
 *  - The HARQ fast path: a received type 2 header with format 000
 *    addressed to us goes to the MAC's responder as soon as it is
 *    decoded, so the response can be scheduled before the packet has
 *    even ended (<onrp/phy/harq.h>).
 *  - TX uses the type 2 physical header, format 001 (no HARQ fields,
 *    TS 103 636-4 6.2.1) unless the caller asks for type 1 (beacons) or
 *    format 000 (HARQ).
 *
 * Nothing here is MAC: no beacons, no addressing beyond the physical
 * header's short IDs, no retransmission decisions.
 *
 * The API is split by topic; this header includes all of it:
 *   phy/types.h   stack time, frame geometry, identity constants
 *   phy/plcf.h    physical header (PLCF): fields, feedback, codec
 *   phy/power.h   power profiles, power states
 *   phy/caps.h    capabilities and scheduling limits
 *   phy/result.h  operation results
 *   phy/config.h  what init needs
 *   phy/ops.h     TX / RX / RSSI requests
 *   phy/events.h  events and the event callback
 *   phy/harq.h    HARQ responder contract, response timing
 *   phy/port.h    the backend contract (operations table, instance)
 *   phy/api.h     the calls (wrappers over the operations table)
 *   phy/util.h    TBS, TX power codes
 */

#ifndef ONRP_PHY_H_
#define ONRP_PHY_H_

#include <onrp/phy/types.h>
#include <onrp/phy/plcf.h>
#include <onrp/phy/power.h>
#include <onrp/phy/caps.h>
#include <onrp/phy/result.h>
#include <onrp/phy/config.h>
#include <onrp/phy/ops.h>
#include <onrp/phy/events.h>
#include <onrp/phy/harq.h>
#include <onrp/phy/port.h>
#include <onrp/phy/api.h>
#include <onrp/phy/util.h>

#endif /* ONRP_PHY_H_ */
