// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The update on a Zephyr member (CONFIG_ONRP_NODE_UPDATE), its files
 * among themselves: not an API. doc/stack/update.org, "On a Zephyr node". */

#ifndef NODE_UPD_PRIV_H_
#define NODE_UPD_PRIV_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>

#include <onrp/node.h>

#include "upd_unpack.h"

/* node_upd.c: the node, the update's own work queue. */
struct onrp_node *node_upd_node(void);
struct k_work_q *node_upd_wq(void);
/* A failure of taking it into use to the app's update hook (FAILED,
 * ONRP_OTA_WHY_TAKE). */
void node_upd_report(const struct onrp_ota_evt *take);
/* node_upd_say.c: the node's report to the backend. */
void node_upd_say(const struct onrp_ota_evt *e);
void node_upd_say_init(void);

/* node_upd_store.c: the file's store in the external flash. */
const struct onrp_ota_store *node_upd_store(void);
extern const struct upd_src node_upd_src; /* the same store for the unpacker */

/* node_upd_rec.c: what the update keeps in the settings, tree "upd".
 * The key is read when needed and never kept in RAM. */
int node_upd_rec_load(void);
int node_upd_key_get(uint8_t key[UPD_KEY_LEN]);      /* -ENOENT none */
int node_upd_key_set(const uint8_t key[UPD_KEY_LEN]);
int node_upd_key_clear(void);
int node_upd_key_kcv(uint8_t kcv[UPD_KCV_LEN]);      /* -ENOENT none */
bool node_upd_file_get(uint32_t *total, uint16_t *image);
void node_upd_file_set(uint32_t total, uint16_t image); /* total 0: none */
/* That file of that process was taken into use before; *how: 0 it went into
 * the second slot and the node restarted for it, else the error then. */
bool node_upd_took(uint8_t process, uint16_t image, int *how);
void node_upd_took_set(uint8_t process, uint16_t image, int how);

/* node_upd_slot.c: MCUboot's second slot as the unpacker's slot. */
int node_upd_slot_max(uint32_t *max);                 /* the longest image */
int node_upd_slot_open(struct upd_slot *s);
int node_upd_slot_finish(void);                       /* the last octets out */
void node_upd_slot_close(bool erase);                 /* erase: what it wrote goes */
int node_upd_slot_clean(void);                        /* erase it all */

/* node_upd_take.c: taking a file into use (on the work queue). */
void node_upd_take(const struct onrp_ota_evt *e);
int node_upd_take_last(uint8_t *process, uint16_t *image); /* 0 ok/none, < 0 */

/* node_upd_confirm.c: a new image confirms itself (on the work queue). */
void node_upd_confirm_init(void);
bool node_upd_testing(uint32_t *left_s);
/* The running image's version (MCUboot's header of the first slot). */
int node_upd_running(uint8_t *major, uint8_t *minor, uint16_t *revision, uint32_t *build);

#endif /* NODE_UPD_PRIV_H_ */
