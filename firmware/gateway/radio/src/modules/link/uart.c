// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * uart.c — the host link's UART (async API, DMA).
 *
 * RX: the UART callback copies each DMA chunk into rx_ring and kicks
 * rx_work on the link work queue, which runs the SLIP decoder (slip.c).
 * TX: link_send() appends the CRC, SLIP-encodes into tx_enc and starts
 * one DMA transfer; the caller waits for TX_DONE. One mutex keeps frames
 * whole on the wire.
 */

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/ring_buffer.h>

#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define HOST_UART DEVICE_DT_GET(DT_CHOSEN(onrp_host_link))

#define RX_DMA_LEN        256U
/* ~10 byte times at 1 Mbaud: a short frame is handed over promptly. */
#define RX_TIMEOUT_US     100
#define TX_TIMEOUT_MS     200

static const struct device *const uart = HOST_UART;

static struct k_work rx_work;
static struct k_work rx_restart_work;

static uint8_t rx_dma[2][RX_DMA_LEN];
static uint8_t rx_dma_next;
/* What the host sends while the work queue is busy: a frame of FRAME_MAX
 * with every octet escaped. */
RING_BUF_DECLARE(rx_ring, 2U * (FRAME_MAX + CRC_LEN) + 2U);
static struct k_spinlock rx_lock;

static K_MUTEX_DEFINE(tx_mutex);
static K_SEM_DEFINE(tx_done, 0, 1);
static uint8_t tx_enc[TX_ENC_MAX];

/* ---- UART (ISR side) ---------------------------------------------------------- */

static void uart_cb(const struct device *dev, struct uart_event *evt, void *user)
{
	ARG_UNUSED(user);

	switch (evt->type) {
	case UART_TX_DONE:
	case UART_TX_ABORTED:
		k_sem_give(&tx_done);
		break;
	case UART_RX_RDY: {
		k_spinlock_key_t key = k_spin_lock(&rx_lock);
		uint32_t n = ring_buf_put(&rx_ring,
					  evt->data.rx.buf + evt->data.rx.offset,
					  evt->data.rx.len);
		k_spin_unlock(&rx_lock, key);

		link_counters.rx_bytes += evt->data.rx.len;
		if (n < evt->data.rx.len) {
			link_counters.rx_overflows++;
		}
		k_work_submit_to_queue(&link_wq, &rx_work);
		break;
	}
	case UART_RX_BUF_REQUEST:
		(void)uart_rx_buf_rsp(dev, rx_dma[rx_dma_next], RX_DMA_LEN);
		rx_dma_next ^= 1U;
		break;
	case UART_RX_STOPPED:
		link_counters.uart_errors++;
		break;
	case UART_RX_DISABLED:
		/* After an error or when we ran out of buffers: restart from
		 * thread context. */
		k_work_submit_to_queue(&link_wq, &rx_restart_work);
		break;
	default:
		break;
	}
}

static int rx_start(void)
{
	rx_dma_next = 1U;
	return uart_rx_enable(uart, rx_dma[0], RX_DMA_LEN, RX_TIMEOUT_US);
}

static void rx_restart_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	int err = rx_start();

	if (err && err != -EBUSY) {
		LOG_ERR("RX restart failed (%d)", err);
	}
}

/* ---- RX work: drain the ring into the SLIP decoder ------------------------------ */

static void rx_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	uint8_t chunk[64];
	uint32_t n;

	do {
		k_spinlock_key_t key = k_spin_lock(&rx_lock);

		n = ring_buf_get(&rx_ring, chunk, sizeof(chunk));
		k_spin_unlock(&rx_lock, key);

		for (uint32_t i = 0; i < n; i++) {
			link_slip_decode_byte(chunk[i]);
		}
	} while (n > 0);
}

/* ---- TX --------------------------------------------------------------------- */

int link_send(const uint8_t *frame, size_t len)
{
	return link_send2(frame, len, NULL, 0);
}

int link_send2(const uint8_t *frame, size_t len, const uint8_t *more, size_t more_len)
{
	if (frame == NULL || len == 0 || len + more_len > FRAME_MAX ||
	    (more == NULL && more_len != 0)) {
		link_counters.tx_errors++;
		return -EINVAL;
	}
	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	k_mutex_lock(&tx_mutex, K_FOREVER);

	size_t pos = link_slip_encode(tx_enc, frame, len, more, more_len);

	k_sem_reset(&tx_done);
	int err = uart_tx(uart, tx_enc, pos, SYS_FOREVER_US);

	if (err == 0 && k_sem_take(&tx_done, K_MSEC(TX_TIMEOUT_MS)) != 0) {
		/* The host held CTS too long (or isn't there). */
		(void)uart_tx_abort(uart);
		(void)k_sem_take(&tx_done, K_MSEC(TX_TIMEOUT_MS));
		err = -ETIMEDOUT;
	}
	if (err == 0) {
		link_counters.tx_frames++;
		link_counters.tx_bytes += pos;
	} else {
		link_counters.tx_errors++;
	}

	k_mutex_unlock(&tx_mutex);
	return err;
}

/* ---- Setup ------------------------------------------------------------------ */

bool link_uart_ready(void)
{
	return device_is_ready(uart);
}

const char *link_uart_name(void)
{
	return uart->name;
}

void link_uart_work_init(void)
{
	k_work_init(&rx_work, rx_handler);
	k_work_init(&rx_restart_work, rx_restart_handler);
}

int link_uart_start(void)
{
	int err = uart_callback_set(uart, uart_cb, NULL);

	if (err == 0) {
		err = rx_start();
	}
	return err;
}
