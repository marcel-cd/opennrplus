// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The world around a gateway's key changes and its removed nodes, for
 * t_keys.c and t_kept_out.c: the flash, a few nodes, the cloud. The
 * firmware's files run as they are: net_config's key changes, the join
 * server's records, updates, registry, admission and removals.
 *
 * Each start of the gateway is a process of its own (w_run()), so its RAM
 * is as empty as after a reset; the world is memory all of them share.
 * The power may go before any write to the flash (W->cut). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W_NODES 4  /* as many as w_new() makes; the most: */
#define W_MOST  32
#define W_LATE  8
#define W_FLASH 96

typedef struct {
	uint8_t eui64[8], pub[64];
	uint32_t id; /* its Long RD ID, 0: never joined */
	bool deaf;   /* off, or out of reach: hears nothing */
	bool mute;   /* what it answers stays in the air (w_late()) */
	/* What it holds, as a node does (firmware/stack, onrp_node_keys_set()):
	 * a pair per Key Index, a new one over the one before. */
	bool has[4];
	uint8_t pair[4][32];
	uint8_t seals;
	uint64_t ssn; /* the highest number it took: none below any more */
	uint64_t answer[W_LATE];
	int answers;
	int updates; /* taken */
} w_node_t;

typedef struct {
	uint8_t eui64[8];
	uint32_t id;
	uint8_t state; /* device_roster_state_t */
	uint8_t fp[16];
} w_listed_t;

typedef struct {
	/* The flash. */
	struct {
		bool used;
		char key[24]; /* "<namespace>/<key>" */
		uint8_t blob[900];
		size_t len;
	} flash[W_FLASH];
	int writes;          /* made so far */
	int cut;             /* the power goes before this one; 0: never */
	int fail;            /* this one fails; 0: none */
	/* The gateway's surroundings. */
	bool enrolled;       /* it has a cloud */
	bool session;        /* and a connection to it */
	bool follower;       /* it runs another gateway's network */
	bool window;         /* a person opened joining at the gateway */
	/* The radio: the pairs of the last `!K`. */
	uint8_t radio_seal, radio_other;
	uint8_t radio_pair[2][32];
	w_node_t node[W_MOST];
	int nodes; /* there are this many */
	/* The cloud: what its roster lists; whether it takes reports; those
	 * on their way to it. */
	w_listed_t listed[8];
	int n_listed;
	bool cloud_slow;     /* it takes no report for now */
	int told_removed;    /* removals reported, all told */
	int asked;           /* questions for a join record */
	int refused;         /* joins refused; the last one's reason: */
	int why;
	/* Checked all the time: a record that names a pair its node does not
	 * have; a node in reach that has no pair the radio opens. */
	int lies, lost;
	uint32_t random;
	int failed; /* the failed cases of the process that ended */
} world_t;

extern world_t *W;

/* A new world: a gateway with its network, W_NODES nodes that have not
 * joined, no cloud. */
void w_new(void);
/* One start of the gateway, then scene(). true: the power went. *failed:
 * check.h's count of failed cases, carried on. */
bool w_run(void (*scene)(void), int *failed);

/* Inside a scene. Time goes on by s seconds, in ticks of 5. */
void w_secs(int s);
/* The connection to the cloud comes or goes. */
void w_session(bool up);
/* The gateway lets go of its cloud. */
void w_disconnect(void);
/* Node n asks to join; the Join Response's status (enum onrp_cojp_status). */
int w_join(int n);
/* Called when the node has its answer and the record of its join is not
 * stored yet (what another task may do then); NULL: nothing. */
extern void (*w_in_join)(void);
/* The cloud sends node n's join record: it holds this Key Index and seals
 * with the one it does. */
void w_record(int n, uint8_t hold);
/* The answers of node n that were in the air arrive now. */
void w_late(int n);
/* It has the pair the radio seals with. */
bool w_in(int n);
/* In reach, and it seals with a pair the radio opens: its parent answers
 * with the same one. */
bool w_hears(const w_node_t *d);
/* It has the pair under this Key Index that the gateway has there. */
bool w_has(int n, uint8_t index);
/* The cloud's roster: node n in with this state, or out (state -1); the
 * gateway gets it if there is a connection. */
void w_list(int n, int state);
