// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update tests (7.1c): an update file as the cloud makes it (TS 103
 * 874-4 4.2, doc/node/update.org "The update file") — the OTA file header
 * with a vendor UUID, the header in clear with a hardware model, then
 * random octets for the encrypted image — and the stores of the nodes.
 */

#ifndef ONRP_TEST_SIM_UPD_FILE_H_
#define ONRP_TEST_SIM_UPD_FILE_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/sim/store.h>

#include "mesh_net.h"

#define UPD_STORE_CAP (256U * 1024U)

extern const uint8_t upd_vendor_a[16];
extern const uint8_t upd_vendor_b[16];

/* The file into buf: its length; *image its OTA Software Image ID. */
uint32_t upd_file_make(uint8_t *buf, uint32_t cap, const uint8_t vendor[16], uint8_t model,
		       uint32_t payload, uint32_t seed, uint16_t *image);

/* Every node of m a store (node i: upd_store(i)); async: the gateway's
 * reads end after the host link's latency (1.5 ms and 10 µs an octet);
 * a member's writes through three blocks' buffer at 200 KB/s. */
void upd_stores(struct mesh *m, bool gw_async);
struct onrp_sim_store *upd_store(int i);
/* The gateway's waiting read finishes (its radio got the block from the host). */
void upd_finish(void);
/* Run in steps of 10 ms for ms, the gateway's reads finished each step. */
void upd_run(struct onrp_sim *w, uint32_t ms);
/* One line: node i's transfer — octets, time, rate, its transfer slot. */
void upd_print(const struct mesh *m, int i, const char *name);

#endif /* ONRP_TEST_SIM_UPD_FILE_H_ */
