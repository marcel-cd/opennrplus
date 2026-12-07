// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The engine's state, shared by its files (not an interface). */

#ifndef ENG_PRIV_H_
#define ENG_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/node.h>
#include <onrp/sim.h>
#include <onrp/sim/node_env.h>

#define ENG_NODES  ONRP_SIM_MAX_NODES
#define ENG_NAME   12
#define ENG_GW_ID  0x00000001U /* the sink, as a gateway's radio has it */
#define ENG_NET_ID 0x00DECE01U
#define ENG_CELL   1657U       /* the sink's channel */

struct eng_node {
	bool used, on, sink, sleepy, linked, routing;
	char name[ENG_NAME];
	int ix; /* the simulator's node */
	int32_t x_mm, y_mm;
	uint32_t long_id;
	uint32_t parent; /* its Long RD ID, 0: none */
	int16_t rssi_dbm;
	uint16_t channel;
	struct onrp_node dev;
	/* Its reports: handed over, arrived at the sink, given up; what it
	 * passed on for others. */
	uint32_t seq, got, lost, fwd;
	uint64_t next_report; /* world ticks */
	uint64_t since;       /* switched on, or the link lost */
	int msg_handle;       /* a message of `send` on its way, 0: none */
};

struct eng {
	struct onrp_sim w;
	struct eng_node node[ENG_NODES];
	int n;
	bool started, radio, log;
	uint32_t pace_ms;
	uint32_t delivered, lost;
};

extern struct eng eng;

/* World time in ms and in µs. */
uint32_t eng_ms(void);
uint64_t eng_us(uint64_t ticks);

/* eng_out.c: an event line; `out_q()` a string, quoted and escaped. */
void out_reset(void);
void out(const char *fmt, ...);
const char *out_q(const char *s);
uint32_t out_dropped(void);

/* eng_net.c */
void net_reset(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10);
struct eng_node *net_find(const char *name);
struct eng_node *net_by_id(uint32_t long_id);
const char *net_name(uint32_t long_id);
int net_add(const char *name, int32_t x_mm, int32_t y_mm, bool sink, bool sleepy);
int net_start(void);
int net_power(struct eng_node *nd, bool on);
int net_sleepy(struct eng_node *nd, bool on);
int net_move(struct eng_node *nd, int32_t x_mm, int32_t y_mm);
int net_send(struct eng_node *from, struct eng_node *to, size_t len, bool q1);
void net_run(uint32_t ms);
void net_state(void);

/* eng_hooks.c: the built-in apps (a node that reports, the sink). */
extern const struct onrp_node_hooks eng_hooks;
void eng_report(struct eng_node *nd);
/* A message's octets: what it is, its number, when it was sent; at least 12. */
size_t eng_payload(uint8_t *p, size_t len, bool report, uint32_t seq);
void eng_watch(void);

#endif /* ENG_PRIV_H_ */
