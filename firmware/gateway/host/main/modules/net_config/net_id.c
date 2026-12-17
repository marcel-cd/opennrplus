// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The Network ID rule — see net_id.h. */

#include "net_id.h"

#define DRAWS 16

bool net_id_ok(uint32_t id)
{
	return (id & 0xFFu) != 0u && (id >> 8) != 0u;
}

uint32_t net_id_draw(uint32_t (*rnd)(void))
{
	uint32_t id = 0;

	for (int i = 0; i < DRAWS; i++) {
		id = rnd();
		if (net_id_ok(id)) {
			return id;
		}
	}
	return id | 0x00000101u; /* bit 0: the 8 LSB, bit 8: the 24 MSB */
}
