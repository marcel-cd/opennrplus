// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The node's join, its files among themselves: not an API. */

#ifndef ONRP_NODE_JOIN_PRIV_H_
#define ONRP_NODE_JOIN_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/settings/settings.h>

#include <onrp/join/cojp.h>
#include <onrp/join/oscore.h>
#include <onrp/join/pledge.h>
#include <onrp/node_join.h>

/* The network this node joined. */
struct join_membership {
	uint32_t network_id;
	uint32_t long_rd_id;
	uint8_t x[32], y[32];       /* the network's join key, pinned */
	uint32_t report_interval_s; /* the Join Response's (C1); 0: none given */
};

/* node_join_store.c: "join/net", "join/osc" (the OSCORE context of the
 * join, saved after every message that changed it: a context that went
 * back would take a replayed update, RFC 8613 B.1). */
int join_store_init(void);
bool join_store_get(struct join_membership *out);
int join_store_save(const struct join_membership *m);
int join_store_clear(void);
bool join_osc_get(struct onrp_oscore *out);
int join_osc_save(const struct onrp_oscore *o);
int join_osc_clear(void);
/* "join/old": the pair to drop after a switch (K2); JOIN_NO_INDEX none. */
#define JOIN_NO_INDEX 0xFFU
uint8_t join_old_get(void);
int join_old_save(uint8_t index);

/* node_join_member.c: the membership — taken from a joined pledge, the
 * node as it was after one that did not join, forgotten on leaving;
 * the pinned key's fingerprint; one pair of keys alone. */
void join_member_take(struct onrp_node *n, const struct onrp_pledge *p);
void join_member_resume(struct onrp_node *n);
void join_member_fp(const struct join_membership *m, char out[33]);
int join_keys_alone(struct onrp_node *n, uint8_t index, const uint8_t c[16], const uint8_t i[16]);

/* node_join_update.c: a member's message from the join server (the
 * Parameter Update). */
void join_member_on_cojp(struct onrp_node *n, const uint8_t *data, size_t len);
/* node_join_keys.c, on the join thread: a pair to hold, the switch to
 * one (the other dropped after rekey.grace_s); at init a pair left from a
 * switch before a reset is dropped at once. */
int join_keys_take(struct onrp_node *n, const struct onrp_cojp_update *u);
void join_keys_init(struct onrp_node *n);
int32_t join_keys_wait_ms(void); /* -1: nothing due */
void join_keys_timer(struct onrp_node *n);

/* node_join_run.c: one join, on the join thread only. */
bool join_run_running(void);
void join_run_start(struct onrp_node *n);
void join_run_stop(void);
void join_run_on_assoc_up(void);
void join_run_on_cojp(const uint8_t *data, size_t len);
/* ms until join_run_timer() is due; -1: nothing runs. */
int32_t join_run_wait_ms(void);
void join_run_timer(void);
/* After each message or timer: a joined, refused or failed pledge. */
void join_run_check(void);
void join_run_info(struct onrp_node_join_info *info);
/* The last join ended with the join server's own refusal: sealed, no other
 * sender can make one (an -EACCES may also be another network's key). */
bool join_run_refused(void);
/* How it ended, to the node's joined hook. */
void join_ended(struct onrp_node *n, int result);

/* node_join.c: a join asked of the join thread (the before_join hook
 * first; onrp_node_join()'s result), a running one ended. */
int node_join_begin(struct onrp_node *n);
void node_join_end(void);

/* node_join_auto.c: a started device without a network joins by itself.
 * The node's start (0: as it is, 1: its join, -EALREADY) and stop (true:
 * something ended); the app's own join (the pauses anew); the tries off;
 * a join's end; the node stays stopped after a join's end (the app
 * stopped it); s until the next try, 0 none planned. */
void node_join_auto_init(struct onrp_node *n);
int node_join_auto_start(void *ctx);
bool node_join_auto_stop(void *ctx);
void node_join_auto_asked(void);
void node_join_auto_off(void);
void node_join_auto_ended(int result);
bool node_join_auto_halted(void);
uint32_t node_join_auto_next_s(void);

/* node_join_back.c: a member whose keys missed a key change joins again
 * (K2). The node's unanswered hook; associated again (the waits
 * anew); a join's end (true: it was one back). */
void node_join_back_init(struct onrp_node *n);
void node_join_back_unanswered(void *ctx, unsigned int times);
void node_join_back_linked(void);
bool node_join_back_ended(int result);

#endif /* ONRP_NODE_JOIN_PRIV_H_ */
