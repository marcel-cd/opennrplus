// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger without the network's keys: a radio that sends plain Cluster
 * Beacons in the name of a node's parent, at the time the node expects
 * the parent's own — a copy of what the parent would send there with one
 * field changed. Next to the node, so it covers the parent's beacon.
 */

#ifndef ONRP_TEST_SIM_FORGE_H_
#define ONRP_TEST_SIM_FORGE_H_

#include "mesh_net.h"

enum forge_what {
	FORGE_NOTHING,     /* no beacon sent: the same run without the stranger */
	FORGE_JOIN_OPEN,   /* a Joining Information IE */
	FORGE_JOIN_CLOSED, /* ... none */
	FORGE_NO_ROUTE,    /* route cost 255 */
	FORGE_COST,        /* route cost 90 */
	FORGE_SINK,        /* another sink */
	FORGE_CHANNEL,     /* the cell changes to FORGE_TO in half a second (F1) */
	FORGE_SHORT_ID,    /* another Short RD ID in the PLCF */
	FORGE_HARQ_DELAY,  /* HARQ feedback delay 0 */
	FORGE_PERIOD_LONG, /* Cluster Beacon period 32 s */
	FORGE_PERIOD_SHORT, /* ... 100 ms */
	FORGE_PERIOD_2S,   /* ... 2 s */
	FORGE_NONCE,       /* a Beacon Nonce the parent never sent */
	FORGE_DOOR,        /* a door where the parent does not listen */
	FORGE_SHUT,        /* a door valid for no frame */
	FORGE_NO_RACH,     /* no Random Access Resource IE */
};

#define FORGE_TO  TEST_CHANNEL(9)
#define FORGE_SINK_ID 0x00000999U

/* The stranger's radio at (x, y) metres; after mesh_init(). */
void forge_init(struct mesh *m, int32_t x, int32_t y);
/* Runs the world to the next Cluster Beacon node i waits for and past it:
 * the stranger's in its place. */
void forge_beacon(struct mesh *m, int i, enum forge_what what);

#endif /* ONRP_TEST_SIM_FORGE_H_ */
