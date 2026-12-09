// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ software update — the OTA management application of TS 103
 * 874-4 V2.1.1 (rule O1; doc/stack/update.org), one entity per node, in
 * the core. Plain C; the node runs it (<onrp/node.h>), the formats are
 * <onrp/ota_msg.h>.
 *
 *  - Controlled through CDD: the OTA Control Element (Annex A) names the
 *    process, the image and what is allowed (onrp_ota_control()).
 *  - States (5.2, Figures 5.2-2 / 5.2-3): idle; retrieve — it pulls the
 *    file from its parent; distribute — an FT that holds the whole file
 *    offers it to its children and serves them one at a time, the others
 *    in the order they asked (no "high load" for a parent merely busy).
 *  - The file lives in the platform's store (struct onrp_ota_store),
 *    whose reads may complete later (onrp_ota_read_done()).
 *  - Taking it into use (5.4) and the progress are events to the node.
 */

#ifndef ONRP_OTA_H_
#define ONRP_OTA_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/ota_msg.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_OTA_IN_FLIGHT  4U   /* Block Requests a child keeps open (impl.) */
#define ONRP_OTA_WANT_MAX   8U   /* Block Requests of the child served, to answer */
#define ONRP_OTA_OFFER_MAX  32U  /* children a parent tells and queues (one per child) */
#define ONRP_OTA_BUF        256U /* a block sent as a message (the First Block) */
/* The file ahead of the child served (and the check's pieces): one read
 * of the store at a time into it, so a block is there when its transfer
 * TB is built (impl.: a block and the next read — at a gateway's host
 * link, 1 Mbaud, a read of 900 octets in about 10 ms: 90 KB/s). */
#define ONRP_OTA_RA         1536U
#define ONRP_OTA_READ_MAX   1024U /* the longest read */
/* The OTA file header with a UUID and the header in clear: what a node
 * reads from the first block to know whether the file is its own. */
#define ONRP_OTA_HEAD_LEN   (ONRP_OTA_FILE_HDR_UUID + ONRP_OTA_CLEAR_LEN)

/* The file's store, the platform's (external flash on a node, the host's
 * flash behind a gateway's radio). One file, from offset 0.
 *  - capacity: the octets it holds at most.
 *  - read: len octets at off into buf: len when done, -EINPROGRESS when
 *    it completes later (the platform calls onrp_ota_read_done() — buf
 *    stays the entity's until then), another < 0 on an error.
 *  - write: len octets at off (each octet written once after an erase).
 *  - erase: room for a new file of len octets; the old one goes.
 * Called with the node's lock held, in its context: keep them short (a
 * platform with slow flash buffers its writes and erases lazily). */
struct onrp_ota_store {
	uint32_t (*capacity)(void *ctx);
	int (*read)(void *ctx, uint32_t off, uint8_t *buf, size_t len);
	int (*write)(void *ctx, uint32_t off, const uint8_t *data, size_t len);
	int (*erase)(void *ctx, uint32_t len);
	/* Optional: octets write() takes now at once (a platform that writes
	 * from a buffer behind it); NULL: any. A child asks for no more blocks
	 * than that (impl.). */
	uint32_t (*room)(void *ctx);
	void *ctx;
};

enum onrp_ota_state {
	ONRP_OTA_IDLE,
	ONRP_OTA_RETRIEVE,
	ONRP_OTA_DISTRIBUTE,
};

/* What the entity tells the node (its app gets them as hooks). */
enum onrp_ota_evt_type {
	ONRP_OTA_EVT_STARTED,  /* a transfer from the parent began (total) */
	ONRP_OTA_EVT_PROGRESS, /* another 10 % (offset, percent) */
	ONRP_OTA_EVT_COMPLETE, /* the whole file is here and its image ID checks */
	ONRP_OTA_EVT_FAILED,   /* why: enum onrp_ota_why */
	ONRP_OTA_EVT_SKIPPED,  /* not for this device: it stays out of the process */
	ONRP_OTA_EVT_TAKE,     /* take the file into use now (5.4) */
	ONRP_OTA_EVT_ASKED,    /* Start Transfer sent: it waits for its turn */
};

enum onrp_ota_why {
	ONRP_OTA_WHY_NONE,
	ONRP_OTA_WHY_ABORTED,   /* its parent sent "general error" */
	ONRP_OTA_WHY_LENGTH,    /* the length differs from the control element's */
	ONRP_OTA_WHY_CHECK,     /* the image ID does not match the file */
	ONRP_OTA_WHY_STORE,     /* the store failed, or is too small */
	ONRP_OTA_WHY_HIGH_LOAD, /* its parent is busy: it comes back later */
	/* Taking it into use failed (the platform's, after TAKE): no update
	 * key, or the file did not decrypt, unpack or check. The node runs
	 * on with the image it has. */
	ONRP_OTA_WHY_TAKE,
};

struct onrp_ota_evt {
	uint8_t type;     /* enum onrp_ota_evt_type */
	uint8_t why;      /* enum onrp_ota_why */
	uint8_t process;
	uint16_t image;
	uint8_t percent;
	bool mine;        /* COMPLETE: vendor and model are this device's */
	uint32_t offset;  /* octets received in order */
	uint32_t total;   /* octets of the OTA file (header and image file) */
};

/* What the entity needs from the node.
 *  - send: a message to the neighbour peer on endpoint 0x8007, hop by
 *    hop; > 0 taken, -ENOBUFS later, other < 0 not now.
 *  - room: the longest message to peer that one MAC SDU carries (the
 *    block size, 6.7: "up to the maximum CVG SDU" — the FT's choice).
 *  - airtime: the update's airtime for child on / off; on: 0
 *    given, < 0 none free now.
 *  - children: an FT's children (up to max into ids), 0 without one.
 *  - event: see above. random: a random number. */
struct onrp_ota_port {
	int (*send)(void *ctx, uint32_t peer, const uint8_t *msg, size_t len);
	size_t (*room)(void *ctx, uint32_t peer);
	int (*airtime)(void *ctx, uint32_t child, bool on);
	int (*children)(void *ctx, uint32_t *ids, int max);
	void (*event)(void *ctx, const struct onrp_ota_evt *e);
	uint32_t (*random)(void *ctx);
	void *ctx;
};

/* An image's version, as the file's header in clear names it (MCUboot's). */
struct onrp_ota_version {
	uint8_t major, minor;
	uint16_t revision;
	uint32_t build;
};

/* The device (5.4): its vendor (a UUID per product) and hardware model;
 * can_route: it keeps a file of another device to pass it on; ep: a
 * vendor EndPoint it recognises (Annex A.2 extension; 0 none); runs (when
 * has_runs): the version it runs — a file of its model with that version
 * is not its own to take again, only one to pass on (impl.). */
struct onrp_ota_cfg {
	uint8_t vendor[16];
	uint8_t hw_model;
	bool can_route;
	uint16_t ep;
	bool has_runs;
	struct onrp_ota_version runs;
};

/* ---- Internal state (ota_priv.h works on it) -------------------------------------- */

/* The file the store holds. */
struct onrp_ota_file {
	bool valid;        /* image, length, total hold (a transfer began) */
	bool complete;     /* all of it, its image ID checked */
	bool mine;         /* vendor and model are this device's */
	bool head;         /* the headers were read */
	uint8_t process;
	uint16_t image;
	uint32_t length;   /* the software image file's (4.2) */
	uint32_t total;    /* the OTA file's: header + length */
	uint16_t hdr_len;
};

/* PT: its transfer from its parent. */
struct onrp_ota_pull {
	uint8_t st;        /* ota_priv.h PULL_* */
	uint32_t parent;   /* the FT that offered it */
	uint8_t process;
	uint64_t at_ms;    /* the next Start Transfer not before */
	uint64_t last_ms;  /* its last answer */
	uint64_t start_ms; /* the transfer's start (its rate) */
	uint32_t start_got;
	uint32_t got;      /* [0, got) received */
	uint32_t ahead, ahead_end; /* one run beyond it */
	uint16_t bs;       /* the block size its parent sends */
	uint8_t pct;
	uint8_t skip;      /* 1 + a process it stays out of, 0 none */
	bool owe_done;     /* Block Transfer Completed not taken by the data service yet */
	uint32_t ban_ft;   /* no Start Transfer to it before ban_ms (5.3) */
	uint64_t ban_ms;
	struct {
		bool used;
		uint32_t off;
		uint64_t at_ms;
	} req[ONRP_OTA_IN_FLIGHT];
	uint16_t head_n;   /* octets of head[] known */
	uint8_t head[ONRP_OTA_HEAD_LEN];
};

/* FT: the child it serves (one at a time). */
struct onrp_ota_serve {
	bool used;
	bool airtime;      /* it has the update's airtime (from its first Block Request) */
	bool first;        /* a First Block Transfer owed */
	bool fast;         /* its blocks go in the transfer slot's TBs (onrp_ota_fill()) */
	uint8_t n_want;
	uint32_t child;
	uint64_t start_ms, last_ms, fill_ms;
	uint32_t sent;     /* octets of the file sent to it */
	uint32_t hi;       /* the furthest octet sent + 1 */
	uint32_t want[ONRP_OTA_WANT_MAX]; /* Block Requests to answer */
};

/* FT: a child told the image is there, or waiting for its turn. */
struct onrp_ota_offer {
	uint32_t child;
	uint8_t fail;      /* 1 + a Block Transfer Failure cause owed to it, 0 none */
	uint8_t tries;     /* Software Image Available sent */
	bool owed;         /* one to send */
	bool done;         /* it completed (or stays out) */
	bool queued;       /* it asked (Start Transfer, a Block Request): served in turn */
	uint64_t at_ms;    /* the next one not before */
	uint64_t q_ms;     /* queued since; its turn by that */
	uint64_t seen_ms;  /* its last Start Transfer or Block Request */
};

struct onrp_ota_stats {
	uint32_t msg_in, msg_out, bad;
	uint32_t blocks_in, blocks_out;   /* Block (and First Block) Transfers */
	uint32_t high_load;               /* "high load" sent (FT) / heard (PT) */
	uint32_t served;                  /* children that completed here */
	uint32_t queued;                  /* children that waited for their turn */
	uint32_t reads;                   /* reads of the store */
};

struct onrp_ota {
	struct onrp_ota_cfg cfg;
	struct onrp_ota_store store;
	struct onrp_ota_port port;
	bool has_store;
	bool has_ctl;
	struct onrp_ota_ctl ctl;
	uint8_t state;     /* enum onrp_ota_state */
	uint64_t now_ms;
	struct onrp_ota_file file;
	struct onrp_ota_pull pull;
	struct onrp_ota_serve serve;
	struct onrp_ota_offer offer[ONRP_OTA_OFFER_MAX];
	uint8_t n_offer;
	/* Taking into use (5.4): once per process; after the delay (3). */
	uint8_t taken;     /* 1 + the process taken into use, 0 none */
	uint64_t take_ms;
	/* The store (ota_io.c): rb holds [ra_off, ra_off + ra_n) of the file;
	 * one read at a time appends to it. */
	bool rd_wait;      /* -EINPROGRESS: onrp_ota_read_done() comes */
	uint32_t rd_off;   /* the read with the store: where, how long */
	uint16_t rd_len;
	uint8_t rd_gen;    /* a read for an older window counts for nothing */
	uint8_t rd_err;    /* reads failed in a row */
	uint8_t ra_gen;
	uint32_t ra_off;
	uint16_t ra_n;
	bool staged;       /* a message's data the data service did not take yet */
	uint32_t chk_off;  /* the check: next octet, CRC so far */
	uint16_t chk_crc;
	uint8_t rb[ONRP_OTA_RA];
	struct onrp_ota_stats stats;
};

/* ---- API ---------------------------------------------------------------------------- */

void onrp_ota_init(struct onrp_ota *o, const struct onrp_ota_cfg *cfg,
		   const struct onrp_ota_port *port);
/* The platform's store (NULL: none — no update on this node). */
void onrp_ota_store_set(struct onrp_ota *o, const struct onrp_ota_store *s);
/* The OTA Control Element of the node's CDC changed (NULL: gone). */
void onrp_ota_control(struct onrp_ota *o, const struct onrp_ota_ctl *c, uint64_t now_ms);
/* The store holds a complete OTA file of `total` octets (the sink's from
 * its host; a node's after a restart): checked, then distributed. */
int onrp_ota_hold(struct onrp_ota *o, uint32_t total, uint64_t now_ms);
/* A message from the neighbour `from` on endpoint 0x8007; from_child: it
 * came from a child of this node's FT (else from its parent). */
void onrp_ota_rx(struct onrp_ota *o, uint32_t from, bool from_child, const uint8_t *msg,
		 size_t len, uint64_t now_ms);
/* PT: its parent now (0: none). */
void onrp_ota_parent(struct onrp_ota *o, uint32_t parent, uint64_t now_ms);
/* FT: a child came or went. */
void onrp_ota_child(struct onrp_ota *o, uint32_t child, bool came, uint64_t now_ms);
/* The read the store took with -EINPROGRESS ended: len octets, or < 0. */
void onrp_ota_read_done(struct onrp_ota *o, int result, uint64_t now_ms);
/* FT, the transfer slot's TB for child (onrp_mac_xfer_fill_set()): the
 * next Block Transfer it asked for, written to msg (at most cap octets),
 * its length; 0 none now. Reads ahead; sends nothing. */
int onrp_ota_fill(struct onrp_ota *o, uint32_t child, uint8_t *msg, size_t cap, uint64_t now_ms);
/* Timers and what waits for a buffer; when to call it next (0: never). */
void onrp_ota_poll(struct onrp_ota *o, uint64_t now_ms);
uint64_t onrp_ota_due_ms(const struct onrp_ota *o);

struct onrp_ota_status {
	uint8_t state;      /* enum onrp_ota_state */
	bool has_ctl;
	struct onrp_ota_ctl ctl;
	bool complete;      /* the store holds the whole file, checked */
	bool mine;
	uint32_t parent;    /* PT: the FT it pulls from, 0 none */
	uint32_t offset;    /* octets received in order */
	uint32_t total;
	uint8_t serving;    /* FT: children served now (0, 1) */
	uint8_t waiting;    /* PT: 1 while it waits (back-off, high load) */
	bool started;       /* PT: Start Transfer sent, no First Block yet (its turn) */
	uint32_t rate;      /* octets per second: PT received, FT sent to the child served */
	/* FT: the child served — its Long RD ID, the furthest octet sent, on
	 * its transfer slot's TBs; the children waiting their turn, in order. */
	uint32_t child;
	uint32_t child_off;
	bool child_fast;
	uint8_t n_queue;
	uint32_t queue[8];
	struct onrp_ota_stats stats;
};
void onrp_ota_status(const struct onrp_ota *o, struct onrp_ota_status *st);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_OTA_H_ */
