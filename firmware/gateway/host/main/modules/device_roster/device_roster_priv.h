// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* device_roster internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_roster.h"

#define ROSTER_MAGIC 0x52535452u /* "RSTR" (LE) */
/* Bump on every change of the joined part's layout; a blob of another
 * version is dropped and the next push fills it again. v6: the 32-bit
 * Long RD ID. */
#define ROSTER_VERSION 6u

/* A joined node, packed: the NVS blob is this array. */
struct __attribute__((packed)) roster_entry {
	uint8_t eui64[8];
	uint8_t hw_model;    /* 1..255, 0 = unknown */
	uint32_t long_rd_id; /* 0x00000001..0xFFFFFFFD, 0 = none */
};
_Static_assert(sizeof(struct roster_entry) == 13, "8 + 1 + 4");

struct __attribute__((packed)) roster_blob_hdr {
	uint32_t magic;
	uint8_t version;
	uint8_t _rsv0[3];
	/* the push's generated_at, unix seconds: an older retained replay
	 * (a broker swap) is ignored */
	uint64_t generated_at_unix_s;
	uint16_t count;
	uint16_t _rsv1;
};
_Static_assert(sizeof(struct roster_blob_hdr) == 20, "packed header");

struct roster_blob {
	struct roster_blob_hdr hdr;
	struct roster_entry entries[DEVICE_ROSTER_MAX_ENTRIES];
};

/* A node the cloud decided on, packed: the NVS blob is this array. */
struct __attribute__((packed)) roster_decided {
	uint8_t eui64[8];
	uint8_t state; /* device_roster_state_t */
	uint8_t has_fp;
	uint8_t fp[DEVICE_ROSTER_FP_LEN];
};
_Static_assert(sizeof(struct roster_decided) == 26, "8 + 1 + 1 + 16");

struct __attribute__((packed)) roster_decided_list {
	uint16_t count;
	struct roster_decided e[DEVICE_ROSTER_DECIDED_MAX];
};

/* A push decoded (device_roster_decode.c): the joined part into next
 * (magic, version, count, generated_at set), the decided-on part into
 * dec. false: not a DevicesRoster, logged. */
bool roster_decode(const uint8_t *body, size_t len, struct roster_blob *next,
		   struct roster_decided_list *dec);

/* The decided-on part (device_roster_decided.c). */
void roster_decided_init(void);
/* Replace it, in RAM and NVS; true if it changed. MQTT task. */
bool roster_decided_set(const struct roster_decided_list *dec);
/* None any more, in RAM and NVS (the cloud is forgotten). */
void roster_decided_clear(void);
