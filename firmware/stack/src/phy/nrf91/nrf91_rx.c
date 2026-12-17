// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Received packets and RSSI measurements, in the modem ISR. A received
 * packet arrives as two modem events — PCC (physical header) then PDC
 * (payload), linked by transaction id — and leaves here as one
 * ONRP_PHY_EVT_RX (or RX_ERR). A valid PCC first goes to the HARQ fast
 * path (nrf91_harq.c).
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

/* Physical headers waiting for their payload, matched by transaction id. */
struct pcc_hdr {
	uint64_t stf_time;
	struct onrp_phy_plcf plcf;
	uint16_t transaction_id;
	bool used;
};

#define PCC_SLOTS 4
static struct pcc_hdr pcc_slots[PCC_SLOTS];
static uint8_t pcc_next;

static void pcc_store(const struct nrf_modem_dect_phy_pcc_event *p, const struct onrp_phy_plcf *h)
{
	struct pcc_hdr *s = &pcc_slots[pcc_next];

	pcc_next = (pcc_next + 1) % PCC_SLOTS;

	s->used = true;
	s->stf_time = p->stf_start_time;
	s->transaction_id = p->transaction_id;
	s->plcf = *h;
}

static struct pcc_hdr *pcc_take(uint16_t transaction_id)
{
	for (int i = 0; i < PCC_SLOTS; i++) {
		if (pcc_slots[i].used && pcc_slots[i].transaction_id == transaction_id) {
			pcc_slots[i].used = false;
			return &pcc_slots[i];
		}
	}
	return NULL;
}

static void rx_info_from_pcc(struct onrp_phy_rx_info *rx, const struct pcc_hdr *h)
{
	rx->stf_time = h->stf_time;
	rx->plcf = h->plcf;
}

void nrf91_rx_pcc(const struct nrf_modem_dect_phy_pcc_event *p, uint64_t time)
{
	struct onrp_phy_plcf h;

	if (p->header_status != NRF_MODEM_DECT_PHY_HDR_STATUS_VALID ||
	    onrp_phy_plcf_unpack(p->phy_type == 0 ? ONRP_PHY_PLCF_TYPE_1 : ONRP_PHY_PLCF_TYPE_2,
				  p->hdr.type_2, &h) != 0) {
		return;
	}
	/* The time-critical part first. */
	nrf91_harq_respond(p, &h, time);
	pcc_store(p, &h);
}

void nrf91_rx_pcc_err(const struct nrf_modem_dect_phy_pcc_crc_failure_event *p, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;

	/* 5.5.2 step 1: an undecodable header gets no feedback. */
	memset(e, 0, offsetof(struct onrp_phy_evt, rx) +
			     offsetof(struct onrp_phy_rx_info, data));
	e->type = ONRP_PHY_EVT_RX_ERR;
	e->handle = p->handle;
	e->time = time;
	e->rx_err = ONRP_PHY_RX_ERR_HEADER;
	e->rx.stf_time = p->stf_start_time;
	e->rx.rssi_2 = p->rssi_2;
	e->rx.snr = p->snr;
	nrf91_evt_put(e);
}

void nrf91_rx_pdc(const struct nrf_modem_dect_phy_pdc_event *p, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;
	struct pcc_hdr *h = pcc_take(p->transaction_id);
	size_t n = MIN(p->len, sizeof(e->rx.data));

	memset(e, 0, offsetof(struct onrp_phy_evt, rx) +
			     offsetof(struct onrp_phy_rx_info, data));
	e->type = ONRP_PHY_EVT_RX;
	e->handle = p->handle;
	e->time = time;
	if (h != NULL) {
		rx_info_from_pcc(&e->rx, h);
	}
	e->rx.rssi_2 = p->rssi_2;
	e->rx.snr = p->snr;
	e->rx.len = n;
	e->rx.truncated = p->len > n;
	memcpy(e->rx.data, p->data, n);
	nrf91_evt_put(e);
}

void nrf91_rx_pdc_err(const struct nrf_modem_dect_phy_pdc_crc_failure_event *p, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;
	struct pcc_hdr *h = pcc_take(p->transaction_id);

	memset(e, 0, offsetof(struct onrp_phy_evt, rx) +
			     offsetof(struct onrp_phy_rx_info, data));
	e->type = ONRP_PHY_EVT_RX_ERR;
	e->handle = p->handle;
	e->time = time;
	e->rx_err = ONRP_PHY_RX_ERR_PAYLOAD;
	if (h != NULL) {
		rx_info_from_pcc(&e->rx, h);
	}
	e->rx.rssi_2 = p->rssi_2;
	e->rx.snr = p->snr;
	nrf91_evt_put(e);
}

/* RSSI-1 per symbol -> per subslot: the highest value of the
 * subslot's symbols, as the scan classifies (TS 103 636-4 5.1.2 step
 * 3). A saturated symbol (> 0) beats any measured one. */
void nrf91_rx_rssi(const struct nrf_modem_dect_phy_rssi_event *r, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;
	struct onrp_phy_rssi_info *ri = &e->rssi;
	uint16_t len = r->meas != NULL ? r->meas_len : 0;
	uint16_t i = 0;

	memset(e, 0, offsetof(struct onrp_phy_evt, rssi) +
			     offsetof(struct onrp_phy_rssi_info, subslot));
	e->type = ONRP_PHY_EVT_RSSI;
	e->handle = r->handle;
	e->time = time;
	ri->start_time = r->meas_start_time;
	ri->carrier = r->carrier;

	while (i < len && ri->n < ONRP_PHY_RSSI_MAX_SUBSLOTS) {
		int8_t best = ONRP_PHY_RSSI_NOT_MEASURED;
		bool any = false;

		for (uint8_t j = 0; j < ONRP_PHY_SYMBOLS_PER_SUBSLOT && i < len; j++, i++) {
			int8_t v = r->meas[i];

			if (v == NRF_MODEM_DECT_PHY_RSSI_NOT_MEASURED) {
				continue;
			}
			if (!any || v > best) {
				best = v;
				any = true;
			}
		}
		ri->subslot[ri->n++] = best;
	}
	ri->truncated = i < len;
	nrf91_evt_put(e);
}
