// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join internals shared by its files (not an API). */

#ifndef JOIN_PRIV_H_
#define JOIN_PRIV_H_

#include <stdbool.h>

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

/* join_button.c: the button starts a join (Local, J2). */
int join_button_init(void);

#endif /* JOIN_PRIV_H_ */
