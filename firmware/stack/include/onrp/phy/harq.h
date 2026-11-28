// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY: HARQ — the fast-path hook contract and the response timing
 * (TS 103 636-4 5.5). Part of <onrp/phy.h>; include that.
 *
 * TS 103 636-4 5.5: a receiver of a type 2 format 000 packet sends its
 * feedback (and usually its own data) at subslot n + D + 1, n being the
 * subslot in which the reception ended. The modem wants that response
 * scheduled (nrf_modem_dect_phy_tx_harq) straight from its PCC event,
 * while the payload is still being decoded; the modem then turns the
 * feedback's NACK into ACK if the payload CRC passes.
 *
 * So for every valid PCC with type 2, format 000, our Short Network ID
 * and our Short RD ID as receiver, the PHY layer calls the hook the MAC
 * registered, in the modem's interrupt:
 *
 *   - `req` describes the received header; `req->resp_time` is when the
 *     response will go on air (start of subslot n + D + 1 in the grid
 *     set by onrp_phy_harq_timing_set()).
 *   - `resp` comes zeroed except: receiver_id = the sender, fb = format
 *     1 for the sender's process with NACK. The hook fills in handle,
 *     data/len (the PDU prepared in advance — the T2 time correction
 *     can be written into it from req->stf_time), mcs, tx_power,
 *     optionally hdr = ONRP_PHY_HDR_T2_HARQ + harq (DL data that wants
 *     feedback itself), carrier (0 = configured), the Buffer Status /
 *     CQI bits of fb.info, and start_time (0 = req->resp_time; later
 *     values are allowed, 5.5.1 "or in the next packet").
 *   - Return true to send it, false for no response.
 *
 * The PHY layer then forces receiver_id, the feedback format (1), the
 * process number and the NACK bit (the modem sets ACK), no LBT, and
 * calls nrf_modem_dect_phy_tx_harq(). The outcome arrives as OP_DONE
 * with resp->handle — also when the request never reached the modem
 * (err < 0), so every response the hook returns ends in one OP_DONE.
 * The packet itself still arrives as ONRP_PHY_EVT_RX / RX_ERR.
 *
 * Execution context and constraints of the hook:
 *   - Interrupt context: the modem library's IPC interrupt handler
 *     (CONFIG_NRF_MODEM_LIB_IPC_IRQ_PRIO), on the ISR stack. It
 *     preempts every thread, including the PHY event thread.
 *   - Must not block: no k_mutex, no k_sem_take / k_msgq_* with a
 *     timeout, no k_sleep, no blocking crypto driver (check that a
 *     PSA call is ISR-safe before using it), no onrp_phy_* calls
 *     except the plain getters (short_id, network_id, carrier, caps,
 *     latency, harq_delay, the helpers without modem access).
 *   - Must be quick: the modem needs the request before resp_time
 *     minus its TX start-up latency (onrp_phy_latency()). Budget a few
 *     tens of µs; build and secure the PDU in the thread beforehand,
 *     the hook only patches it.
 *   - Data shared with threads needs k_spinlock or a lock-free handover
 *     (e.g. double buffer + atomic index).
 *   - resp->data must stay unchanged until the hook returns; the modem
 *     library copies it before nrf_modem_dect_phy_tx_harq() returns.
 *   - The RX operation must be single-shot or semi-continuous:
 *     continuous RX does not receive format 000 at all.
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

struct onrp_phy_harq_req {
	/* Handle of the RX operation that received the header. */
	uint32_t handle;
	/* Modem time of the received packet's STF. */
	uint64_t stf_time;
	struct onrp_phy_plcf plcf;
	/* From the PCC: RSSI-2 (Q14.1), SNR (Q13.2). */
	int16_t rssi_2;
	int16_t snr;
	/* Response start (5.5.1): subslot n + D + 1. */
	uint64_t resp_time;
};

typedef bool (*onrp_phy_harq_hook_t)(const struct onrp_phy_harq_req *req,
				      struct onrp_phy_tx *resp);

/* Register the HARQ fast-path hook (see above); NULL = no responses. */
int onrp_phy_harq_hook_set(onrp_phy_harq_hook_t hook);

/* HARQ response timing (TS 103 636-4 5.5.1).
 * grid: any modem time on a subslot boundary of this device's subslot
 *   grid (an FT: its frame start; a PT: its FT's frame start), so n is
 *   counted in the receiver's grid as 5.5.1 requires.
 * delay: D in subslots, 0..6 (RD Capability IE, 6.4.3.5) — the value
 *   this RD signals as its HARQ feedback delay.
 * Until called: no grid (the received STF counts as a subslot
 * boundary, i.e. the response starts at STF + (length + D) subslots)
 * and D = the modem's harq_feedback_delay (2 if it didn't report one). */
int onrp_phy_harq_timing_set(uint64_t grid, uint8_t delay);
/* D in use. */
uint8_t onrp_phy_harq_delay(void);

/* Start of the HARQ feedback for a packet with STF at `stf_time` and
 * `subslots` length: start of subslot n + delay + 1, where n is the
 * subslot of the grid through `grid` in which the reception ended
 * (TS 103 636-4 5.5.1; the RA response window starts there too, 5.3.4).
 * Pass grid = stf_time to treat the sender as aligned. No modem access. */
uint64_t onrp_phy_harq_resp_time(uint64_t stf_time, uint8_t subslots, uint64_t grid,
				  uint8_t delay);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_HARQ_H_ */
