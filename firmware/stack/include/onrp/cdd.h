// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ Configuration Data Distribution, CDD (TS 103 636-5 V2.2.1
 * Annex C; rules C1, O1; doc/stack/cdd.org). Plain C, part of the core.
 *
 * Every node keeps one Configuration Data Content (CDC): the sink's Long
 * RD ID and an Application Sequence Number (its metadata, C.1) and data
 * items, each for the management entity of one endpoint (its payload is
 * that entity's; the update's is the OTA Control Element, TS 103 874-4
 * Annex A). An FT tells each child (sink, number) by unicast, in the
 * Route Info IE of its answers — not in its beacons as C.2.1.1 has it
 * (rule C1); a PT whose parent tells another one asks that parent for the
 * CDC (C.2.2); an FT answers with it (C.2.3), sends it unasked to every
 * child when its CDC changed (C.2.3.1), and to a child that associates.
 * The sink's CDC is set through the API, each change with a new number.
 *
 *   Configuration Data Request (Figure C.3.1-1): Reserved (3 bits) | Type (5)
 *   Configuration Data Content (Figure C.3.2-1): Reserved (3) | Type (5),
 *     Sink Addr (4), Application Sequence Number (1), Number of CDC Data
 *     Items (1), then each item: EP address (2), Length (1), Payload
 *     (1..255 octets)
 *
 * Octets first octet first, bit 0 the MSB, numbers big-endian (-5 4.4).
 * Encoders return the octets written or -ENOBUFS; decoders -EMSGSIZE
 * (short or inconsistent), -EBADMSG (a reserved Type).
 */

#ifndef ONRP_CDD_H_
#define ONRP_CDD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The CDC's size (impl.): all items' payloads together, and the items.
 * The OTA Control Element is 10 to 12 octets; the network's settings
 * a few dozen. 256 keeps a Content PDU within one long CVG
 * SDU buffer's reach and two MAC SDUs at MCS3 with room to spare. */
#define ONRP_CDD_DATA_MAX  256U
#define ONRP_CDD_ITEMS_MAX 4U
#define ONRP_CDD_ITEM_HDR  3U   /* EP (2), Length (1) */
#define ONRP_CDD_META_LEN  7U   /* type, sink (4), number, count */
#define ONRP_CDD_PDU_MAX   (ONRP_CDD_META_LEN + ONRP_CDD_ITEMS_MAX * ONRP_CDD_ITEM_HDR + \
			    ONRP_CDD_DATA_MAX)

/* Type codes (Tables C.3.1-1, C.3.2-2); the others are reserved. */
#define ONRP_CDD_REQ_COMPLETE 0x00U /* Request for complete Configuration Data Content */
#define ONRP_CDD_CONTENT_FULL 0x00U /* Full Configuration Data Content PDU */

/* Application Sequence Number 0: the FT holds no CDC, or has not told
 * its number yet (impl.: the Route Info IE has no "none"; the sink's
 * numbers run 1..255). Every beacon carries 0 (rule C1). */
#define ONRP_CDD_SEQ_NONE 0U

struct onrp_cdc_item {
	uint16_t ep;
	uint8_t len;
	uint16_t off;  /* into data[] */
};

/* A CDC. Items in data[] back to back, in the order they were set. */
struct onrp_cdc {
	bool valid;
	uint32_t sink;  /* Sink Addr: the Long RD ID of the sink, its source */
	uint8_t seq;    /* Application Sequence Number */
	uint8_t n;
	uint16_t used;  /* octets of data[] taken */
	struct onrp_cdc_item item[ONRP_CDD_ITEMS_MAX];
	uint8_t data[ONRP_CDD_DATA_MAX];
};

/* ---- The CDC and its PDUs (cdd_pdu.c) ----------------------------------------------- */

void onrp_cdc_clear(struct onrp_cdc *c);
/* The item of endpoint ep set to len octets (it replaces one there; len
 * 0 removes it: C.3.2 has no empty payload). 0, -EINVAL (len > 255, data
 * NULL), -ENOSPC (no room: ONRP_CDD_ITEMS_MAX, ONRP_CDD_DATA_MAX). */
int onrp_cdc_item_set(struct onrp_cdc *c, uint16_t ep, const uint8_t *data, size_t len);
/* Its payload (NULL: none), its length into *len. */
const uint8_t *onrp_cdc_item_get(const struct onrp_cdc *c, uint16_t ep, size_t *len);
/* The two CDCs carry the same items (endpoints and payloads). */
bool onrp_cdc_item_same(const struct onrp_cdc *a, const struct onrp_cdc *b, uint16_t ep);

/* Configuration Data Request (C.3.1): 1 octet. */
int onrp_cdd_req_encode(uint8_t type, uint8_t *buf, size_t cap);
int onrp_cdd_req_decode(const uint8_t *buf, size_t len, uint8_t *type);
/* Configuration Data Content (C.3.2), Type full. Decoding fills a valid
 * CDC; -ENOSPC: more than this node keeps (ONRP_CDD_*_MAX). */
int onrp_cdd_content_encode(const struct onrp_cdc *c, uint8_t *buf, size_t cap);
int onrp_cdd_content_decode(const uint8_t *buf, size_t len, struct onrp_cdc *c);

/* ---- The CDD entity (cdd.c) --------------------------------------------------------- */

/* What the entity needs from its node.
 *  - send: a PDU on endpoint ep to the neighbour peer, hop by hop
 *    (C.2.2.1, C.2.3.2); > 0 taken, -ENOBUFS try again later, other < 0
 *    not now (no link).
 *  - announce: the FT tells its children this Application Sequence
 *    Number from now on, by unicast (C1; ONRP_CDD_SEQ_NONE: none).
 *  - item: the data item of ep is new, changed or gone (data NULL) —
 *    "signal the management entities" (C.2.3.3).
 *  - children: an FT's children now, up to max into ids (C.2.3.1). */
struct onrp_cdd_port {
	int (*send)(void *ctx, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len);
	void (*announce)(void *ctx, uint8_t seq);
	void (*item)(void *ctx, uint16_t ep, const uint8_t *data, size_t len);
	int (*children)(void *ctx, uint32_t *ids, int max);
	/* The content sent as handle (what send() returned) still waits to go
	 * (NULL: not known; then only a report of it counts). */
	bool (*pending)(void *ctx, int handle);
	void *ctx;
};

/* A request again after this without the content (impl.: the DLC repeats
 * a lost one). */
#define ONRP_CDD_RETRY_MS 10000U
/* Children waiting for the content sent unasked (C.2.3.1). */
#define ONRP_CDD_PUSH_MAX 32U

struct onrp_cdd_stats {
	uint32_t req_out, req_in;         /* Configuration Data Requests */
	uint32_t content_out, content_in; /* Configuration Data Content PDUs */
	uint32_t pushed;                  /* ... of them sent unasked */
	uint32_t updates;                 /* new CDCs taken */
	uint32_t bad;                     /* PDUs dropped: broken, reserved type */
};

struct onrp_cdd {
	struct onrp_cdd_port port;
	uint32_t self;          /* own Long RD ID */
	bool sink;
	struct onrp_cdc cdc;
	/* PT: what its parent announces (C.2.1.2), when it asked last. */
	uint32_t parent;
	uint32_t seen_sink;
	uint8_t seen_seq;
	bool asking;
	uint64_t asked_ms;
	/* FT: children owed the content (C.2.3.1, or they asked). */
	uint32_t owed[ONRP_CDD_PUSH_MAX];
	uint8_t n_owed;
	/* FT: the content on its way to a child (its handle): sent again if
	 * it was not delivered — reported so, or gone without a report (impl.:
	 * the push is how a child gets it). */
	struct {
		uint32_t child;
		int handle;
	} sent[ONRP_CDD_PUSH_MAX];
	uint8_t n_sent;
	uint64_t check_ms;      /* when to look at the ones on their way next */
	struct onrp_cdd_stats stats;
};

/* Set up, no CDC. self: own Long RD ID; sink: this node is the sink. */
void onrp_cdd_init(struct onrp_cdd *d, uint32_t self, bool sink, const struct onrp_cdd_port *port);
/* PT: its parent and what its Route Info IE says, in an answer to an
 * uplink (C.2.1.2; seq 0 until one came): a request when it differs. 0
 * parent: none (association lost). */
void onrp_cdd_parent(struct onrp_cdd *d, uint32_t parent, uint32_t sink, uint8_t seq,
		     uint64_t now_ms);
/* A PDU of a neighbour on ONRP_CVG_EP_CDD_REQ / _RESP (C.2.2.2, C.2.3.3). */
void onrp_cdd_rx(struct onrp_cdd *d, uint32_t from, uint16_t ep, const uint8_t *pdu, size_t len,
		 uint64_t now_ms);
/* FT: a child went (nothing owed to it any more). */
void onrp_cdd_child_gone(struct onrp_cdd *d, uint32_t child);
/* FT: a child came (associated, again): the content goes to it at once
 * (impl.: it knows no number yet). */
void onrp_cdd_child_came(struct onrp_cdd *d, uint32_t child);
/* FT: what became of a message it sent (any: one not the CDD's is no
 * matter) — content not delivered goes again. */
void onrp_cdd_sent(struct onrp_cdd *d, int handle, bool delivered);
/* An FT of this node started (a router appointed): it tells the number. */
void onrp_cdd_ft_started(struct onrp_cdd *d);
/* What is due now: content owed, a request again. */
void onrp_cdd_poll(struct onrp_cdd *d, uint64_t now_ms);
/* When onrp_cdd_poll() is due next (0: nothing waits). */
uint64_t onrp_cdd_due_ms(const struct onrp_cdd *d, uint64_t now_ms);
/* The sink: the item of ep set (len 0: removed), the CDC's number one
 * up (1..255), announced and sent to every child. Errors as
 * onrp_cdc_item_set(); -EPERM not the sink. */
int onrp_cdd_set(struct onrp_cdd *d, uint16_t ep, const uint8_t *data, size_t len);
/* The sink: the number the next change continues from (its master's
 * after a restart, so nodes do not take an older CDC for the current). */
void onrp_cdd_seq_set(struct onrp_cdd *d, uint8_t seq);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_CDD_H_ */
