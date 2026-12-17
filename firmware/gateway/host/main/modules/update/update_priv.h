// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_priv.h
 * @brief  Between the update module's files (update.h); not an API.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "update_file.h"

/* The OTA Control Element without extensions (TS 103 874-4 Annex A, 10
 * octets, big endian): process ID, image ID, length, action, the delay's
 * octet (0: not used), extensions (none). */
#define UPDATE_ELEM_LEN 10u

/* ---- update_store.c ---------------------------------------------------- */
int  update_store_init(void);
/* A slot for a file of @p total octets: one that is free, else one that
 * does not hold @p keep (the file the control element names); <0: none,
 * or too large for a slot. */
int  update_store_begin(size_t total, int keep);
int  update_store_write(int slot, size_t off, const uint8_t *d, size_t n);
/* Read back whole: its header, length and image ID; 0 marks it complete. */
int  update_store_finish(int slot, size_t total, update_hdr_t *h);
/* @p n octets of the complete file @p image_id from @p off: octets read,
 * -ENOENT (no such file), -ERANGE (beyond its end). */
int  update_store_read(uint16_t image_id, uint32_t off, uint8_t *buf, size_t n);

/* ---- update_ctl.c ------------------------------------------------------- */
typedef struct {
	bool    set;                   /* false: no update control */
	uint8_t seq;                   /* CDD Application Sequence Number (-5 C.3.2) */
	uint8_t elem[UPDATE_ELEM_LEN];
} update_ctl_t;

void update_ctl_init(void);
void update_ctl_get(update_ctl_t *out);
/* The image ID the control element names, -1: none. */
int  update_ctl_image(void);

/* ---- update_link.c ------------------------------------------------------ */
void update_link_init(void);
/* The control element to the radio (`U` 0x03), now. */
void update_link_send_control(void);

/* ---- update_rx.c -------------------------------------------------------- */
void update_rx_init(void);
