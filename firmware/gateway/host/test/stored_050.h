// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What firmware 0.5.0 has in the partition "nvs", for t_store.c: the
 * join server's nodes, its log, its key and count of changes in the same
 * namespace, and the gateway's settings, with and without a cloud. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* As many nodes as 0.5.0 can hold next to a few settings; stored_050()
 * then fills what is left, entry by entry. */
#define STORED_050_FULL 56U

/* Node i (Long RD ID i + 1): its key and record, 80 and 90 octets;
 * another gen, another content. */
size_t stored_registry(unsigned int i, uint32_t gen, char key[8], uint8_t *out);
size_t stored_record(unsigned int i, uint32_t gen, char key[8], uint8_t *out);

/* One start of 0.5.0 that stores all that; 0: done (else the test's
 * return value). Its nodes left in "nvs", 999 for a half one. */
int stored_050(unsigned int nodes, uint32_t gen);
unsigned int stored_left(void);
/* The nodes in "nvs" have this content. */
bool stored_nodes_are(unsigned int nodes, uint32_t gen);
/* The rest is as it was. */
bool stored_settings_there(void);
/* A cloud's certificates, the settings as large as they get, a roster of
 * n joined nodes, and what Wi-Fi and the radio's calibration store, each
 * written a second time. false: no room. */
bool stored_cloud(unsigned int n);
