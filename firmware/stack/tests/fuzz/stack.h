// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The harness fuzz_stack.c: a small network in the stack's simulator —
 * the gateway's radio (the sink), a router, a node at the gateway, a
 * node behind the router and a device that joins — and frames from a
 * stranger handed to their radios. Its parts:
 *
 *   stack_world.c   the network, brought into each state once and kept
 *   stack_radio.c   a frame arrives at a node's radio
 *   stack_frame.c   the frame's octets from the input
 *   stack_check.c   what must hold around a frame and at the end
 */

#ifndef ONRP_FUZZ_STACK_H_
#define ONRP_FUZZ_STACK_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/node.h>
#include <onrp/sim.h>
#include <onrp/sim/store.h>

enum { GW, ROUTER, NODE, CHILD, PLEDGE, STACK_NODES };

/* The states a run begins in (the input's first octet). */
enum stack_state {
	STACK_NO_LINK,   /* just started: nobody has a parent */
	STACK_LINKING,   /* the node asked the gateway, its link's counter is not set up */
	STACK_LINKED,    /* node and router linked and secured, the child still searching */
	STACK_CHILD,     /* the child linked to the router, its route known; a device joins */
	STACK_UPDATE,    /* an update file on its way to the node */
	STACK_WINDOW,    /* as STACK_CHILD, the gateway's broadcast window open */
	STACK_STATES,
};

#define STACK_MS(ms)    ONRP_PHY_MS_TO_TICKS(ms)
#define STACK_GW_ID     0x00000100U
#define STACK_ID(i)     (STACK_GW_ID + 0x100U * (uint32_t)(i))
#define STACK_STORE_CAP (16U * 1024U)

/* What a node's hooks saw. */
struct stack_seen {
	uint32_t app;       /* messages to the app, not a join's */
	uint32_t join;      /* a join's messages (over a link without security) */
	uint32_t probe;     /* the run's own message arrived (stack_check.c) */
	uint32_t children;  /* children that came or went, not joining ones */
	uint32_t forwarded;
	uint32_t config;    /* configuration data items */
	uint32_t update;    /* events of the update */
	uint32_t take;      /* an image taken into use */
	uint32_t links;     /* changes of its link */
	bool up;            /* its link is up */
};

struct stack_node {
	struct onrp_node dev;
	struct onrp_mac_cfg cfg;
	struct onrp_sim_store store;
	uint8_t mem[STACK_STORE_CAP];
	struct stack_seen seen;
};

#define STACK_HEARD    4096U /* receptions remembered (stack_seal.c) */
#define STACK_FRAME_ID 0x80000000U

/* Everything a run changes: restored whole before each (stack_world.c). */
struct stack {
	struct onrp_sim w;
	struct stack_node node[STACK_NODES];
	/* Every frame a node received from the network so far, as a number
	 * made of the node and the octets: the newest STACK_HEARD. */
	uint64_t heard[STACK_HEARD];
	uint32_t n_heard;
	/* The number of the last frame handed to a radio (stack_radio.c). The
	 * HARQ responses go by it as by the medium's own numbers, which count
	 * from 1: these count from STACK_FRAME_ID in every run, where the
	 * medium never gets. */
	uint32_t frame_id;
	/* stack_check_end() is sending its messages: only then one of them
	 * is the run's own. The same octets from a frame of the input are a
	 * message to an app like any other. */
	bool probing;
};

extern struct stack stack;
extern const uint8_t stack_key_cipher[16], stack_key_integrity[16];

/* Once: the network brought into every state. */
void stack_build(void);
/* The network as it was in state s. */
void stack_restore(enum stack_state s);

/* A frame from a stranger at node `node`: which of its reception
 * windows, how it is made (enum stack_make), the physical header's
 * octets and the payload. */
struct stack_frame {
	uint8_t node;
	uint8_t window;      /* the n-th of the windows the radio has open or planned */
	uint8_t make;        /* enum stack_make */
	uint8_t flags;       /* STACK_F_* */
	uint8_t peer;        /* whose name it bears, how far ahead its counters are */
	uint8_t plcf[10];
	const uint8_t *data;
	uint16_t len;
};

enum stack_make {
	STACK_AS_IS,   /* the octets as they are */
	STACK_NAMED,   /* ... with the identities a stranger reads on the air: the network's,
			* the receiver's and its peer's Short RD ID */
	STACK_SEALED,  /* a member's: sealed with the network's keys as the peer's next
			* PDU with its own counter; the payload is its IEs */
	STACK_DATA,    /* ... as the peer's next PDU on the link's counter */
};

#define STACK_F_TYPE1     0x01U /* a type 1 header (a beacon's), else type 2 */
#define STACK_F_BAD_CRC   0x02U /* the payload fails its check at the radio */
#define STACK_F_BAD_HDR   0x04U /* the header fails its check */
#define STACK_F_WEAK      0x08U /* heard weakly */
#define STACK_FRAMES_MAX  24U   /* frames of one input */

/* stack_frame.c: the next frame of the input; false: none left. */
struct fuzz_in;
bool stack_frame_next(struct fuzz_in *in, struct stack_frame *f, uint32_t *wait_ms);
/* The payload as node's instance mac receives it in the radio operation
 * `handle` (sealed, if asked and the link has what it takes) into out, and
 * the identities into the header h; its length. */
uint16_t stack_frame_payload(const struct stack_frame *f, struct onrp_mac *mac,
			     struct onrp_phy_plcf *h, uint32_t handle, uint8_t *out, uint16_t cap);

/* stack_seal.c. The network's own receptions noted from now on. A new
 * run: no frame handed over yet. The network's keys. The PDU opens with
 * them at instance mac: a member's. A PDU that node got before, from the
 * network or in this run (noted now if not): a recording played again. */
struct onrp_sec_keys;
void stack_seal_watch(void);
/* The frame of a reception that just ended at a node (the simulator's air
 * watcher): it is still on the medium. NULL: none, or no reception. */
const struct sim_tx *stack_seal_frame(const struct onrp_sim_air *a);
void stack_seal_begin(void);
const struct onrp_sec_keys *stack_seal_keys(void);
bool stack_seal_valid(const struct onrp_mac *mac, const uint8_t *pdu, uint16_t len);
bool stack_seal_again(uint8_t node, const uint8_t *pdu, uint16_t len);

/* stack_radio.c: the frame arrives, in the radio's next window if it has
 * none now; false: no window took it. *member set when it was a member's
 * (never cleared). */
bool stack_radio_rx(const struct stack_frame *f, bool *member);
/* The MAC instance of node `node` that owns the radio operation `handle`. */
struct onrp_mac *stack_radio_mac(int node, uint32_t handle);

/* stack_seeds.c: the first inputs — the network's own frames played
 * again, and a member's PDUs of every kind. */
void stack_seeds(void);

/* stack_check.c. Around a frame: before() notes what must stay, after()
 * compares; sealed: the frame came from a holder of the network's keys. */
void stack_check_before(void);
void stack_check_after(bool sealed, const char *where);
/* After the last frame: every node of `linked` (bit i: node i, as the
 * state began) still gets a message through, and one comes down. member:
 * a member's frame was among them — the network only runs on. */
void stack_check_end(uint8_t linked, bool member);
/* The nodes that had their secured link when state s was kept. */
uint8_t stack_linked(enum stack_state s);

#endif /* ONRP_FUZZ_STACK_H_ */
