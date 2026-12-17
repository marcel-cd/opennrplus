// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   slip_fleet_wire.h
 * @brief  Wire codec for the 'F' SLIP tag — fleet table between the
 *         gateway host and the radio (doc/gateway/host-link.org).
 *
 * The radio's counterpart is in firmware/gateway/radio
 * (src/modules/link/fleet.c, FLEET_*); keep both in step with the spec.
 */
#ifndef MODULES_SLIP_FLEET_SLIP_FLEET_WIRE_H
#define MODULES_SLIP_FLEET_SLIP_FLEET_WIRE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SLIP_FLEET_TAG    'F'
#define SLIP_FLEET_EUI64_LEN 8

enum slip_fleet_msg_type {
	/* host → radio: bind an eui64 to its hw-type code and Long RD ID.
	 * Sent for every roster entry that is new or changed on a roster
	 * push, and for every entry when the radio (re)starts:
	 * SYNC_REQUEST, `?F`, the first answer after host boot. */
	SLIP_FLEET_MSG_HW_MODEL     = 0x01,
	/* radio → host: please dump everything you know about every node.
	 * Sent once at radio boot so its volatile fleet table catches up
	 * without waiting for the next roster refresh. */
	SLIP_FLEET_MSG_SYNC_REQUEST = 0x02,
	/* host → radio: this eui64 left the roster — drop it from the
	 * fleet table. */
	SLIP_FLEET_MSG_REMOVE       = 0x03,
};

/* ---- HW_MODEL (eui64 + hw_model + Long RD ID) -------------------- */

#define SLIP_FLEET_HW_MODEL_LEN (1 + SLIP_FLEET_EUI64_LEN + 1 + 4)

typedef struct {
	uint8_t  eui64[SLIP_FLEET_EUI64_LEN];
	uint8_t  hw_model;    /* 1..255 hw-type code, 0 = unknown */
	uint32_t long_rd_id;  /* TS 103 636-4 4.2.3.2, 0 = none (LE on wire) */
} slip_fleet_hw_model_t;

static inline int slip_fleet_encode_hw_model(uint8_t *out, size_t out_cap,
                                             const slip_fleet_hw_model_t *m)
{
	if (out_cap < SLIP_FLEET_HW_MODEL_LEN) return -1;
	uint8_t *p = out;
	*p++ = SLIP_FLEET_MSG_HW_MODEL;
	memcpy(p, m->eui64, SLIP_FLEET_EUI64_LEN); p += SLIP_FLEET_EUI64_LEN;
	*p++ = m->hw_model;
	for (int i = 0; i < 4; i++) {
		*p++ = (uint8_t)(m->long_rd_id >> (8 * i));
	}
	return (int)(p - out);
}

static inline int slip_fleet_decode_hw_model(const uint8_t *in, size_t len,
                                             slip_fleet_hw_model_t *out)
{
	if (len < SLIP_FLEET_HW_MODEL_LEN) return -1;
	memcpy(out->eui64, in + 1, SLIP_FLEET_EUI64_LEN);
	out->hw_model   = in[1 + SLIP_FLEET_EUI64_LEN];
	const uint8_t *a = &in[2 + SLIP_FLEET_EUI64_LEN];
	out->long_rd_id = a[0] | a[1] << 8 | a[2] << 16 | (uint32_t)a[3] << 24;
	return 0;
}

/* ---- REMOVE (eui64) --------------------------------------------- */

#define SLIP_FLEET_REMOVE_LEN (1 + SLIP_FLEET_EUI64_LEN)

static inline int slip_fleet_encode_remove(uint8_t *out, size_t out_cap,
                                           const uint8_t eui64[SLIP_FLEET_EUI64_LEN])
{
	if (out_cap < SLIP_FLEET_REMOVE_LEN) return -1;
	out[0] = SLIP_FLEET_MSG_REMOVE;
	memcpy(out + 1, eui64, SLIP_FLEET_EUI64_LEN);
	return SLIP_FLEET_REMOVE_LEN;
}

static inline int slip_fleet_decode_remove(const uint8_t *in, size_t len,
                                           uint8_t eui64[SLIP_FLEET_EUI64_LEN])
{
	if (len < SLIP_FLEET_REMOVE_LEN) return -1;
	memcpy(eui64, in + 1, SLIP_FLEET_EUI64_LEN);
	return 0;
}

/* ---- SYNC_REQUEST (no payload) ---------------------------------- */

static inline int slip_fleet_encode_sync_request(uint8_t *out, size_t out_cap)
{
	if (out_cap < 1) return -1;
	out[0] = SLIP_FLEET_MSG_SYNC_REQUEST;
	return 1;
}

/* ---- Dispatch helper -------------------------------------------- */

/* Returns the sub-type byte from a SLIP 'F' frame; the caller has
 * already stripped the SLIP tag. -1 on too-short input. */
static inline int slip_fleet_peek_type(const uint8_t *in, size_t len)
{
	if (!in || len < 1) return -1;
	return in[0];
}

#endif /* MODULES_SLIP_FLEET_SLIP_FLEET_WIRE_H */
