// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * update.c — the host link's `U` frames (plan 7.1c, doc/gateway/host-link.org):
 *
 *   radio → host  U 0x01  image_id(2) offset(4) len(2): read a block of the
 *                 update file the host keeps
 *   host → radio  U 0x02  image_id(2) offset(4) status(1) data[]: the
 *                 block; status 0 ok, 1 no such file, 2 beyond its end
 *   host → radio  U 0x03  seq(1) n(1) element[n]: the OTA Control Element
 *                 for the CDD with its number; n 0: none
 *
 * Little endian. Parsed here on the link work queue and handed to the MAC
 * side's handler (gw_update.c).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define SUB_READ    0x01U
#define SUB_BLOCK   0x02U
#define SUB_CONTROL 0x03U
#define BLOCK_HDR   8U /* sub-type, image_id, offset, status */

static link_update_block_cb_t block_cb;
static link_update_control_cb_t control_cb;

void link_update_handlers_set(link_update_block_cb_t block, link_update_control_cb_t control)
{
	block_cb = block;
	control_cb = control;
}

int link_update_read(uint16_t image_id, uint32_t off, uint16_t len)
{
	uint8_t f[10] = {TAG_UPDATE, SUB_READ};

	sys_put_le16(image_id, &f[2]);
	sys_put_le32(off, &f[4]);
	sys_put_le16(len, &f[8]);
	return link_send(f, sizeof(f));
}

void link_update_on_frame(const uint8_t *p, size_t len)
{
	if (len >= BLOCK_HDR && p[0] == SUB_BLOCK && block_cb != NULL) {
		block_cb(sys_get_le16(&p[1]), sys_get_le32(&p[3]), p[7], &p[BLOCK_HDR],
			 len - BLOCK_HDR);
		return;
	}
	if (len >= 3U && p[0] == SUB_CONTROL && len >= 3U + p[2] && control_cb != NULL) {
		control_cb(p[1], &p[3], p[2]);
		return;
	}
	link_counters.unknown++;
}
