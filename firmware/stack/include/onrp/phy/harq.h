// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: HARQ — the responder contract (fast path) and the
 * response timing (TS 103 636-4 5.5). Part of <onrp/phy.h>; include that.
 *
 * TS 103 636-4 5.5: a receiver of a type 2 format 000 packet sends its
 * feedback (and usually its own data) at subslot n + D + 1, n being the
 * subslot in which the reception ended. The response has to be handed
 * to the radio while the payload is still being decoded; the radio then
 * turns the feedback's NACK into ACK if the payload CRC passes.
 *
 * So for every valid physical header with type 2, format 000, our Short
 * Network ID and our Short RD ID as receiver, the backend calls the
 * responder the MAC registered (onrp_phy_harq_responder_set()) as soon
 * as the header is decoded:
 *
 *   - `req` describes the received header; `req->resp_time` is when the
 *     response will go on air (start of subslot n + D + 1 in the grid
 *     set by onrp_phy_harq_timing_set()).
 *   - `resp` comes zeroed except: receiver_id = the sender, fb = format
 *     1 for the sender's process with NACK. The responder fills in
 *     handle, data/len (the PDU prepared in advance — the T2 time
 *     correction can be written into it from req->stf_time), mcs,
 *     tx_power, optionally hdr = ONRP_PHY_HDR_T2_HARQ + harq (DL data
 *     that wants feedback itself), carrier (0 = configured), the Buffer
 *     Status / CQI bits of fb.info, and start_time (0 = req->resp_time;
 *     later values are allowed, 5.5.1 "or in the next packet").
 *   - Return true to send it, false for no response.
 *
 * The backend then forces receiver_id, the feedback format (1), the
 * process number and the NACK bit (the radio sets ACK), no LBT, and
 * schedules it. The outcome arrives as OP_DONE with resp->handle — also
 * when it never reached the radio (ONRP_PHY_ERR_NOT_SENT), so every
 * response the responder returns ends in one OP_DONE. The packet itself
 * still arrives as ONRP_PHY_EVT_RX / RX_ERR.
 *
 * Constraints on the responder:
 *   - It runs where the backend decodes headers (nrf91: the modem
 *     library's IPC interrupt, on the ISR stack, preempting every
 *     thread; sim: the event loop). Treat it as interrupt context.
 *   - Must not block: no mutex, no semaphore / queue wait, no sleep, no
 *     blocking crypto driver; no onrp_phy_* calls except the plain
 *     getters (short_id, network_id, carrier, caps, harq_delay, the
 *     helpers without radio access).
 *   - Must return within caps->harq_budget ticks: build and secure the
 *     PDU beforehand, the responder only patches it.
 *   - Data shared with threads needs a spinlock or a lock-free handover
 *     (e.g. double buffer + atomic index).
 *   - resp->data must stay unchanged until the responder returns; the
 *     backend copies it before that.
 *   - The RX operation must be single-shot or semi-continuous:
 *     continuous RX does not receive format 000 (<onrp/phy/ops.h>).
 */

#ifndef ONRP_PHY_HARQ_H_
#define ONRP_PHY_HARQ_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy/ops.h>
#include <onrp/phy/plcf.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_phy;

struct onrp_phy_harq_req {
	/* Handle of the RX operation that received the header. */
	uint32_t handle;
	/* Stack time of the received packet's STF. */
	uint64_t stf_time;
	struct onrp_phy_plcf plcf;
	/* From the header: RSSI-2 (Q14.1), SNR (Q13.2). */
	int16_t rssi_2;
	int16_t snr;
	/* Response start (5.5.1): subslot n + D + 1. */
	uint64_t resp_time;
};

/* The fast-path responder (see above); user = the pointer given to
 * onrp_phy_harq_responder_set(). */
typedef bool (*onrp_phy_harq_responder_t)(struct onrp_phy *phy,
					   const struct onrp_phy_harq_req *req,
					   struct onrp_phy_tx *resp, void *user);

/* Start of the HARQ feedback for a packet with STF at `stf_time` and
 * `subslots` length: start of subslot n + delay + 1, where n is the
 * subslot of the grid through `grid` in which the reception ended
 * (TS 103 636-4 5.5.1; the RA response window starts there too, 5.3.4).
 * Pass grid = stf_time to treat the sender as aligned. No radio access. */
uint64_t onrp_phy_harq_resp_time(uint64_t stf_time, uint8_t subslots, uint64_t grid,
				  uint8_t delay);

/* The HARQ processing time D the RD Capability IE allows (6.4.3.5), and
 * the one used without a signalled HARQ feedback delay (5.5.1: n + 3). */
#define ONRP_PHY_HARQ_DELAY_MAX     6U
#define ONRP_PHY_HARQ_DELAY_DEFAULT 2U

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_HARQ_H_ */
