// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update file's store of a simulated device (<onrp/ota.h> struct
 * onrp_ota_store; doc/stack/update.org): RAM that behaves as NOR flash —
 * an erase sets the octets to 0xFF, a write onto octets not erased is
 * counted (each octet is written once after an erase). Reads finish at
 * once, or — async, as a gateway's radio fetching from its host — with
 * -EINPROGRESS and later, when the test calls onrp_sim_store_finish().
 */

#ifndef ONRP_SIM_STORE_H_
#define ONRP_SIM_STORE_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/ota.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_sim_store {
	uint8_t *mem;
	uint32_t cap;
	bool async;
	/* async: the read that waits, and who hears it finished */
	bool pending;
	int result;
	void (*done)(void *user, int result);
	void *user;
	uint32_t reads, writes, erases;
	uint32_t overwrites;     /* writes onto octets not erased: should stay 0 */
	struct onrp_ota_store ops;
};

/* cap octets at mem, erased. */
void onrp_sim_store_init(struct onrp_sim_store *s, uint8_t *mem, uint32_t cap);
/* The store as the update entity takes it (onrp_node_update_store()). */
const struct onrp_ota_store *onrp_sim_store_ops(struct onrp_sim_store *s);
/* async: the read that waits finishes (done() is called); false: none. */
bool onrp_sim_store_finish(struct onrp_sim_store *s);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_SIM_STORE_H_ */
