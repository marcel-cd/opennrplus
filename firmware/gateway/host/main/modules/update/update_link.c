// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_link.c
 * @brief  The host link's `U` frames (doc/gateway/host-link.org, 7.1c).
 *
 *   radio → host  U 0x01  image_id(2) offset(4) len(2): read a block
 *   host → radio  U 0x02  image_id(2) offset(4) status(1) data[]: the
 *                 block; status 0 ok, 1 no such file, 2 beyond its end
 *   host → radio  U 0x03  seq(1) n(1) element[n]: the OTA Control Element
 *                 for the radio's CDD with its number; n 0: none
 *
 * Little endian, as every frame of the link. A read is answered at once
 * from flash on the slip_rx task (a block is at most a frame).
 */
#include "update_priv.h"

#include <errno.h>
#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "esp_log.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "update";

#define TAG_U        'U'
#define SUB_READ     0x01u
#define SUB_BLOCK    0x02u
#define SUB_CONTROL  0x03u
#define BLOCK_HDR    9u /* tag, sub-type, image_id, offset, status */

static uint8_t s_tx[SLIP_FRAME_MAX];

static void on_frame(const uint8_t *p, size_t len, void *user)
{
	(void)user;
	if (len < 9u || p[0] != SUB_READ) {
		ESP_LOGW(TAG, "U frame: sub-type 0x%02x, %u octets — ignored", len ? p[0] : 0u,
		         (unsigned)len);
		return;
	}
	uint16_t id = (uint16_t)(p[1] | p[2] << 8);
	uint32_t off = (uint32_t)p[3] | (uint32_t)p[4] << 8 | (uint32_t)p[5] << 16 |
		       (uint32_t)p[6] << 24;
	size_t want = (size_t)(p[7] | p[8] << 8);
	size_t room = sizeof(s_tx) - BLOCK_HDR;
	int n = update_store_read(id, off, &s_tx[BLOCK_HDR], want < room ? want : room);

	s_tx[0] = TAG_U;
	s_tx[1] = SUB_BLOCK;
	memcpy(&s_tx[2], &p[1], 6); /* image_id, offset as asked */
	s_tx[8] = n >= 0 ? 0u : n == -ERANGE ? 2u : 1u;
	(void)slip_bridge_send(s_tx, BLOCK_HDR + (n > 0 ? (size_t)n : 0u));
}

void update_link_send_control(void)
{
	update_ctl_t c;
	uint8_t f[4 + UPDATE_ELEM_LEN];

	update_ctl_get(&c);
	f[0] = TAG_U;
	f[1] = SUB_CONTROL;
	f[2] = c.seq;
	f[3] = c.set ? UPDATE_ELEM_LEN : 0u;
	memcpy(&f[4], c.elem, UPDATE_ELEM_LEN);
	(void)slip_bridge_send(f, 4u + f[3]);
}

/* The radio came up or restarted: it keeps no CDD of its own. */
static void on_radio(const TyBusEvent *e)
{
	(void)e;
	update_link_send_control();
}

static const TyBusStateTableRow table[] = {
	{ NULL, SLIP_EVENT_LINK_ALIVE,      NULL, on_radio, NULL, NULL, false },
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_radio, NULL, NULL, false },
};

static TyBusSubscriber sub = TB_SUBSCRIBER("update", table, TB_TABLE_ROW_COUNT(table), NULL);

void update_link_init(void)
{
	(void)slip_bridge_register_app_handler(TAG_U, on_frame, NULL);
	tyBusSubscribe(&sub);
}
