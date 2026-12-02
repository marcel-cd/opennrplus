// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join internals shared by its files (not an API). */

#ifndef JOIN_PRIV_H_
#define JOIN_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/join/pledge.h>

#include "join_store.h"

/* join_member.c: the network this node belongs to. */
bool join_member_get(struct join_membership *out);
/* A joined pledge: keys, IDs and the network's key stored, the PT
 * started again, secured, with its Long RD ID. */
void join_member_take(const struct onrp_pledge *p);
/* After a join that did not end so: the MAC as it was — a member's PT
 * with its Long RD ID, or with bench keys, or off. */
void join_member_resume(void);
/* The pinned key's fingerprint, 32 hex digits. */
void join_member_fp(const struct join_membership *m, char out[33]);
/* join_update.c: a member's message from the join server (the Parameter
 * Update, plan 5.5), on the join thread. */
void join_member_on_cojp(const uint8_t *data, size_t len);

/* join_run.c: one join, on the join thread only. */
struct join_client_info;
bool join_run_running(void);
void join_run_start(void);
void join_run_stop(void);
void join_run_on_assoc_up(void);
void join_run_on_cojp(const uint8_t *data, size_t len);
/* ms until join_run_timer() is due; -1: nothing runs. */
int32_t join_run_wait_ms(void);
void join_run_timer(void);
/* After each message or timer: a joined, refused or failed pledge. */
void join_run_check(void);
void join_run_info(struct join_client_info *info);

/* join_button.c: the button starts a join (Local, J2). */
int join_button_init(void);

#endif /* JOIN_PRIV_H_ */
