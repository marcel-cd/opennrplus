// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The modem's event handler (interrupt context: the modem library's
 * IPC IRQ) and the backend's event thread. The handler only copies:
 * control results go to nrf91_ctrl.c, capability answers to
 * nrf91_caps.c, received packets and RSSI to nrf91_rx.c, operation
 * events into evt_q, which the thread hands to the instance's callback.
 *
 * Every operation ends in one OP_DONE (the port's contract, <onrp/phy/
 * port.h>): the MAC waits for it before it plans the next. While the
 * thread is held up (plan 7.1c, the bench: a flash erase in it) evt_q
 * fills; a received packet that does not fit is dropped (as a packet lost
 * on air), an OP_DONE goes aside into `late` and follows once the queue
 * ran empty — a dropped one stalled a router's link for good.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

/* The queue carries each event up to its payload; a received packet's
 * payload waits in one of POOL buffers (impl.: the update's TBs made
 * ONRP_PHY_RX_MAX_LEN 700 octets, plan 7.1c — not in every queue entry).
 * None free: the packet is lost (delivered empty, truncated). */
#define HEAD MAX(offsetof(struct onrp_phy_evt, rx) + offsetof(struct onrp_phy_rx_info, data), \
		 offsetof(struct onrp_phy_evt, rssi) + sizeof(struct onrp_phy_rssi_info))
#define POOL 3U

struct qitem {
	uint8_t head[HEAD];
	int8_t slot; /* its payload in pool[slot], -1 none */
};

K_MSGQ_DEFINE(evt_q, sizeof(struct qitem), CONFIG_ONRP_PHY_NRF91_EVT_QUEUE_LEN, 8);

struct onrp_phy_evt nrf91_isr_evt;

static atomic_t dropped;
static uint8_t pool[POOL][ONRP_PHY_RX_MAX_LEN];
static atomic_t pool_used; /* bit i: pool[i] holds a payload */

static int pool_take(void)
{
	for (unsigned int i = 0; i < POOL; i++) {
		if (!atomic_test_and_set_bit(&pool_used, i)) {
			return (int)i;
		}
	}
	return -1;
}

static bool queue(const struct onrp_phy_evt *e)
{
	struct qitem q = {.slot = -1};
	bool rx = e->type == ONRP_PHY_EVT_RX && e->rx.len != 0U;

	memcpy(q.head, e, HEAD);
	if (rx) {
		q.slot = (int8_t)pool_take();
		if (q.slot < 0) {
			/* No room for its payload: lost (empty, truncated). */
			const uint16_t len = 0;
			const bool truncated = true;

			memcpy(&q.head[offsetof(struct onrp_phy_evt, rx) +
				       offsetof(struct onrp_phy_rx_info, len)],
			       &len, sizeof(len));
			memcpy(&q.head[offsetof(struct onrp_phy_evt, rx) +
				       offsetof(struct onrp_phy_rx_info, truncated)],
			       &truncated, sizeof(truncated));
		} else {
			memcpy(pool[q.slot], e->rx.data, e->rx.len);
		}
	}
	if (k_msgq_put(&evt_q, &q, K_NO_WAIT) == 0) {
		return true;
	}
	if (q.slot >= 0) {
		atomic_clear_bit(&pool_used, q.slot);
	}
	return false;
}

/* The thread: the next queued event, its payload back in place. */
static void unqueue(const struct qitem *q, struct onrp_phy_evt *e)
{
	memcpy(e, q->head, HEAD);
	if (q->slot >= 0) {
		memcpy(e->rx.data, pool[q->slot], MIN(e->rx.len, sizeof(e->rx.data)));
		atomic_clear_bit(&pool_used, q->slot);
	}
}

/* OP_DONEs that did not fit evt_q: written by the handler (one producer,
 * the IRQ), read by the thread. */
#define LATE_MAX 16U
static struct {
	uint32_t handle;
	uint64_t time;
	uint8_t result;
} late[LATE_MAX];
static atomic_t late_in, late_out;

void nrf91_evt_put(const struct onrp_phy_evt *e)
{
	if (queue(e)) {
		return;
	}
	atomic_val_t in = atomic_get(&late_in);

	if (e->type == ONRP_PHY_EVT_OP_DONE && in - atomic_get(&late_out) < (atomic_val_t)LATE_MAX) {
		late[in % LATE_MAX].handle = e->handle;
		late[in % LATE_MAX].time = e->time;
		late[in % LATE_MAX].result = e->result;
		atomic_set(&late_in, in + 1);
		return;
	}
	atomic_inc(&dropped);
}

/* The thread: an OP_DONE set aside, into e. */
static bool late_take(struct onrp_phy_evt *e)
{
	atomic_val_t out = atomic_get(&late_out);

	if (out == atomic_get(&late_in)) {
		return false;
	}
	memset(e, 0, offsetof(struct onrp_phy_evt, rx));
	e->type = ONRP_PHY_EVT_OP_DONE;
	e->handle = late[out % LATE_MAX].handle;
	e->time = late[out % LATE_MAX].time;
	e->result = late[out % LATE_MAX].result;
	atomic_set(&late_out, out + 1);
	return true;
}

/* An OP_DONE for a HARQ response that never reached the modem, so the
 * MAC sees exactly one OP_DONE per response its hook returned. */
void nrf91_evt_harq_not_sent(uint32_t handle, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;

	memset(e, 0, offsetof(struct onrp_phy_evt, rx));
	e->type = ONRP_PHY_EVT_OP_DONE;
	e->handle = handle;
	e->time = time;
	e->result = ONRP_PHY_ERR_NOT_SENT;
	nrf91_evt_put(e);
}

static void op_complete(const struct nrf_modem_dect_phy_op_complete_event *c, uint64_t time)
{
	struct onrp_phy_evt *e = &nrf91_isr_evt;

	if (c->handle == NRF91_HANDLE_RADIO_CONFIG) {
		return;
	}
	memset(e, 0, offsetof(struct onrp_phy_evt, rx));
	e->type = ONRP_PHY_EVT_OP_DONE;
	e->handle = c->handle;
	e->time = time;
	e->result = nrf91_result(c->err);
	e->op.temp_c = c->temp;
	e->op.voltage_mv = c->voltage;
	nrf91_evt_put(e);
}

void nrf91_evt_handler(const struct nrf_modem_dect_phy_event *evt)
{
	switch (evt->id) {
	case NRF_MODEM_DECT_PHY_EVT_INIT:
		nrf91_ctrl_done(evt->id, evt->init.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_DEINIT:
		nrf91_ctrl_done(evt->id, evt->deinit.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_CONFIGURE:
		nrf91_ctrl_done(evt->id, evt->configure.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_ACTIVATE:
		nrf91_ctrl_done(evt->id, evt->activate.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_DEACTIVATE:
		nrf91_ctrl_done(evt->id, evt->deactivate.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_RADIO_CONFIG:
		nrf91_ctrl_done(evt->id, evt->radio_config.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_TIME:
		nrf91_ctrl_done(evt->id, evt->time_get.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_LATENCY:
		if (evt->latency_get.err == 0 && evt->latency_get.latency_info != NULL) {
			nrf91_latency_copy(evt->latency_get.latency_info);
		}
		nrf91_ctrl_done(evt->id, evt->latency_get.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_CAPABILITY:
		if (evt->capability_get.err == 0 && evt->capability_get.capability != NULL) {
			nrf91_caps_copy(evt->capability_get.capability);
		}
		nrf91_ctrl_done(evt->id, evt->capability_get.err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_BANDS:
		if (evt->band_get.err == 0) {
			nrf91_bands_copy(&evt->band_get);
		}
		nrf91_ctrl_done(evt->id, evt->band_get.err, evt->time);
		break;

	case NRF_MODEM_DECT_PHY_EVT_COMPLETED:
		op_complete(&evt->op_complete, evt->time);
		break;

	case NRF_MODEM_DECT_PHY_EVT_PCC:
		nrf91_rx_pcc(&evt->pcc, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_PCC_ERROR:
		nrf91_rx_pcc_err(&evt->pcc_crc_err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_PDC:
		nrf91_rx_pdc(&evt->pdc, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_PDC_ERROR:
		nrf91_rx_pdc_err(&evt->pdc_crc_err, evt->time);
		break;
	case NRF_MODEM_DECT_PHY_EVT_RSSI:
		nrf91_rx_rssi(&evt->rssi, evt->time);
		break;

	default:
		/* CANCELED (the operation still reports COMPLETED), link
		 * config, STF / CW test: not used. */
		break;
	}
}

/* ---- Event thread --------------------------------------------------------- */

static struct k_thread evt_thread;
K_THREAD_STACK_DEFINE(evt_stack, CONFIG_ONRP_PHY_NRF91_THREAD_STACK_SIZE);

static void evt_thread_fn(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	static struct onrp_phy_evt e;
	static struct qitem q;

	for (;;) {
		k_msgq_get(&evt_q, &q, K_FOREVER);
		unqueue(&q, &e);
		onrp_phy_deliver(&nrf91_inst, &e);
		/* The queue ran empty: what went aside while it was full. */
		while (k_msgq_num_used_get(&evt_q) == 0U && late_take(&e)) {
			onrp_phy_deliver(&nrf91_inst, &e);
		}
	}
}

void nrf91_evt_thread_start(void)
{
	k_thread_create(&evt_thread, evt_stack, K_THREAD_STACK_SIZEOF(evt_stack), evt_thread_fn,
			NULL, NULL, NULL, CONFIG_ONRP_PHY_NRF91_THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&evt_thread, "onrp_phy");
}

/* ---- Operation ------------------------------------------------------------- */

uint32_t nrf91_op_dropped_events(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return (uint32_t)atomic_get(&dropped);
}
