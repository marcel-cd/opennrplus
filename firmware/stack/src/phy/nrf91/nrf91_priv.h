// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the nrf91 PHY backend on Nordic's DECT NR+ PHY firmware
 * (nrf_modem_dect_phy), shared by the nrf91_*.c files. Not an API; no
 * Nordic header or type leaves this folder.
 *
 * Two kinds of modem calls:
 *  - control (init, configure, activate, deactivate, deinit, radio
 *    config, time, capability, bands, latency): one at a time, the
 *    caller blocks until the modem's event arrives (nrf91_ctrl.c);
 *  - operations (RX, TX, RSSI): scheduled in modem time (= stack time,
 *    69.12 MHz) (nrf91_ops.c), the result arrives as an event that the
 *    backend's thread hands to the instance's callback (nrf91_evt.c).
 *
 * The modem's event handler runs in interrupt context (the modem
 * library's IPC IRQ). It only copies: control results go to a
 * semaphore, operation events into the event queue. A received packet
 * arrives as two modem events — PCC (physical header) then PDC
 * (payload), linked by transaction id — and leaves as one
 * ONRP_PHY_EVT_RX (nrf91_rx.c).
 *
 * The exception is the HARQ fast path: a PCC that asks us for HARQ
 * feedback goes to the MAC's responder right there in the interrupt,
 * and the response is scheduled with nrf_modem_dect_phy_tx_harq()
 * before the handler returns (TS 103 636-4 5.5; nrf91_harq.c, contract
 * in onrp/phy/harq.h).
 *
 * Files:
 *   nrf91_instance.c  the instance and its operations table
 *   nrf91_core.c      state, init, identities, carrier
 *   nrf91_ctrl.c      control-call serialisation
 *   nrf91_power.c     modem up/down, activate/deactivate, power
 *                     states, power profile (= modem radio mode)
 *   nrf91_caps.c      capabilities, bands, latency -> onrp_phy_caps
 *   nrf91_ops.c       TX / RX / RSSI / cancel / time
 *   nrf91_result.c    modem result codes -> enum onrp_phy_result
 *   nrf91_evt.c       modem event handler, event queue and thread
 *   nrf91_rx.c        PCC + PDC -> RX / RX_ERR, RSSI per subslot
 *   nrf91_harq.c      HARQ fast path and response timing
 */

#ifndef ONRP_PHY_NRF91_PRIV_H_
#define ONRP_PHY_NRF91_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

/* Handle for radio-config requests; never used for RX/TX. */
#define NRF91_HANDLE_RADIO_CONFIG (UINT32_MAX - 1)

/* ---- Shared state (nrf91_core.c, nrf91_instance.c) ------------------------- */

struct nrf91_phy {
	bool inited;         /* onrp_phy_init() ran */
	uint32_t network_id;
	uint16_t carrier;
	uint8_t band_group;
	uint16_t short_id;   /* read in the modem ISR */
	enum onrp_phy_profile profile;
	enum onrp_phy_power power;
	bool ready;          /* power == ON: operations accepted */
};

extern struct nrf91_phy nrf91_phy;
/* The one instance (nrf91_instance.c). */
extern struct onrp_phy nrf91_inst;

/* The modem's radio mode for a power profile. */
enum nrf_modem_dect_phy_radio_mode nrf91_radio_mode(enum onrp_phy_profile p);

/* ---- Operations of the instance (one per file area) -------------------------- */

int nrf91_op_init(struct onrp_phy *phy, const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb,
		  void *user);
int nrf91_op_power_set(struct onrp_phy *phy, enum onrp_phy_power p);
enum onrp_phy_power nrf91_op_power(const struct onrp_phy *phy);
int nrf91_op_profile_set(struct onrp_phy *phy, enum onrp_phy_profile p);
enum onrp_phy_profile nrf91_op_profile(const struct onrp_phy *phy);
int nrf91_op_time_get(struct onrp_phy *phy, uint64_t *now);
int nrf91_op_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx);
int nrf91_op_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx);
int nrf91_op_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi);
int nrf91_op_cancel(struct onrp_phy *phy, uint32_t handle);
uint16_t nrf91_op_short_id(const struct onrp_phy *phy);
int nrf91_op_short_id_set(struct onrp_phy *phy, uint16_t id);
uint32_t nrf91_op_network_id(const struct onrp_phy *phy);
int nrf91_op_network_id_set(struct onrp_phy *phy, uint32_t id);
uint16_t nrf91_op_carrier(const struct onrp_phy *phy);
int nrf91_op_carrier_set(struct onrp_phy *phy, uint16_t carrier);
const struct onrp_phy_caps *nrf91_op_caps(const struct onrp_phy *phy);
int nrf91_op_harq_responder_set(struct onrp_phy *phy, onrp_phy_harq_responder_t fn, void *user);
int nrf91_op_harq_timing_set(struct onrp_phy *phy, uint64_t grid, uint8_t delay);
uint8_t nrf91_op_harq_delay(const struct onrp_phy *phy);
uint32_t nrf91_op_dropped_events(const struct onrp_phy *phy);

/* ---- Control calls (nrf91_ctrl.c) ------------------------------------------ */

/* Takes the control lock and arms the wait for event `id`. */
void nrf91_ctrl_begin(enum nrf_modem_dect_phy_event_id id);
/* call_ret: return value of the nrf_modem_dect_phy_* call. Waits for the
 * event, releases the lock; 0, -ETIMEDOUT, -EIO or call_ret. */
int nrf91_ctrl_end(int call_ret, const char *what);
/* ISR context: the modem's answer to a control call. */
void nrf91_ctrl_done(enum nrf_modem_dect_phy_event_id id, int err, uint64_t time);
/* Modem time of the last control answer (time_get). */
uint64_t nrf91_ctrl_time(void);

/* ---- Power (nrf91_power.c) ------------------------------------------------- */

/* Step to `target` under the power lock (init). */
int nrf91_power_to(enum onrp_phy_power target);

/* ---- Capabilities (nrf91_caps.c) ------------------------------------------- */

/* While deactivated: ask for capabilities and bands, log them. */
void nrf91_caps_read(void);
/* While deactivated: ask for the latency info, then fill in the port's
 * capabilities from all three answers. */
void nrf91_latency_read(void);
/* ISR context: store the modem's answers. */
void nrf91_caps_copy(const struct nrf_modem_dect_phy_capability *c);
void nrf91_bands_copy(const struct nrf_modem_dect_phy_band_get_event *b);
void nrf91_latency_copy(const struct nrf_modem_dect_phy_latency_info *li);

/* ---- Results (nrf91_result.c) ---------------------------------------------- */

/* The modem's result code as an OpenNR+ result. */
uint8_t nrf91_result(int modem_err);
/* Name of a modem result code, for the backend's own logs. */
const char *nrf91_err_str(int modem_err);

/* ---- Operations (nrf91_ops.c) ---------------------------------------------- */

/* Build the modem's TX parameters and physical header for `tx`.
 * ISR-safe: no logging, no locks. hdr must outlive the modem call. */
int nrf91_tx_prepare(const struct onrp_phy_tx *tx, union nrf_modem_dect_phy_hdr *hdr,
		     struct nrf_modem_dect_phy_tx_params *params);

/* ---- Events (nrf91_evt.c) -------------------------------------------------- */

/* One scratch event for the ISR: the modem's IPC interrupt doesn't nest. */
extern struct onrp_phy_evt nrf91_isr_evt;

void nrf91_evt_handler(const struct nrf_modem_dect_phy_event *evt);
void nrf91_evt_thread_start(void);
/* Queue an event for the backend's thread (ISR-safe; counts drops). */
void nrf91_evt_put(const struct onrp_phy_evt *e);
/* An OP_DONE for a HARQ response that never reached the modem. */
void nrf91_evt_harq_not_sent(uint32_t handle, uint64_t time);

/* ---- Received packets, RSSI (nrf91_rx.c, ISR context) ---------------------- */

void nrf91_rx_pcc(const struct nrf_modem_dect_phy_pcc_event *p, uint64_t time);
void nrf91_rx_pcc_err(const struct nrf_modem_dect_phy_pcc_crc_failure_event *p, uint64_t time);
void nrf91_rx_pdc(const struct nrf_modem_dect_phy_pdc_event *p, uint64_t time);
void nrf91_rx_pdc_err(const struct nrf_modem_dect_phy_pdc_crc_failure_event *p, uint64_t time);
void nrf91_rx_rssi(const struct nrf_modem_dect_phy_rssi_event *r, uint64_t time);

/* ---- HARQ (nrf91_harq.c) ---------------------------------------------------- */

/* ISR context: the fast path for a valid PCC (TS 103 636-4 5.5). */
void nrf91_harq_respond(const struct nrf_modem_dect_phy_pcc_event *p,
			const struct onrp_phy_plcf *h, uint64_t time);
/* D = the modem's HARQ feedback delay unless the MAC set its own. */
void nrf91_harq_delay_from_caps(void);

#endif /* ONRP_PHY_NRF91_PRIV_H_ */
