// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity's files among themselves (<onrp/ota.h>). Not an API.
 *
 *   ota.c        control (5.2), states, the events, taking into use (5.4)
 *   ota_pull.c   PT: retrieve — the transfer: First Block, Block Requests (5.3)
 *   ota_pull_ctl.c PT: the offer, failures heard, timers (5.3, 6.5)
 *   ota_serve.c  FT: distribute — offers, the child served, its turn (5.3)
 *   ota_fill.c   FT: its blocks — as messages, or in its transfer TBs
 *   ota_io.c     the store: one read at a time into the window ahead (the
 *                blocks to serve, the check)
 *   ota_msg.c, ota_ctl.c, ota_file.c: the formats (<onrp/ota_msg.h>)
 *
 * Times (impl. unless a clause is named):
 */

#ifndef ONRP_OTA_PRIV_H_
#define ONRP_OTA_PRIV_H_

#include <onrp/ota.h>

#define OTA_JITTER_MS     5000U   /* 5.3 "should apply random delay": 0..5 s */
#define OTA_HIGH_LOAD_MS  150000U /* Table 6.5-2: at least 150 s ... */
#define OTA_BACKOFF_MS    300000U /* ... plus 0..300 s */
#define OTA_BAN_MS        300000U /* 5.3: no Start Transfer to that FT for 300 s */
#define OTA_START_MS      10000U  /* no First Block: Start Transfer again */
#define OTA_REQ_MS        1000U   /* no answer to a Block Request: again */
#define OTA_LOST_MS       30000U  /* no answer at all: Start Transfer again */
#define OTA_IDLE_MS       10000U  /* FT: a child silent this long is no longer served */
#define OTA_DONE_MS       2000U   /* FT: ... this long once it had every block */
#define OTA_QUEUE_MS      30000U  /* FT: one waiting its turn silent this long: out */
#define OTA_FAST_MS       2000U   /* FT: no transfer TB this long: its blocks as messages */
#define OTA_SLOT_MS       30000U  /* FT: ... its first not this long after its airtime */
#define OTA_ROOM_MS       20U     /* PT: the store had no room: look again */
#define OTA_OFFER_MS      60000U  /* FT: Software Image Available again ... */
#define OTA_OFFER_TRIES   3U      /* ... at most this often to a child */
#define OTA_RETRY_MS      200U    /* a message the data service had no room for */
#define OTA_BLOCK_MIN     16U     /* a block shorter than this: the link is no use */

/* PT: its transfer (struct onrp_ota_pull.st). */
enum {
	PULL_NONE,    /* nothing offered */
	PULL_WAIT,    /* offered: Start Transfer at at_ms */
	PULL_START,   /* Start Transfer sent */
	PULL_RUN,     /* Block Requests */
	PULL_CHECK,   /* all here: the image ID checked */
	PULL_DONE,    /* complete, or out of this process */
};


/* ota.c */
void ota_event(struct onrp_ota *o, uint8_t type, uint8_t why);
uint32_t ota_random(const struct onrp_ota *o, uint32_t below);
/* The file in the store is the control element's target. */
bool ota_target(const struct onrp_ota *o);
/* State from the control element, the file and the FT (5.2). */
void ota_update_state(struct onrp_ota *o);
/* The file checked (ok) or not: complete, distribute, take into use. */
void ota_checked(struct onrp_ota *o, bool ok);
int ota_send(struct onrp_ota *o, uint32_t peer, const struct onrp_ota_msg *m);

/* ota_pull.c */
void ota_pull_rx(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m);
void ota_pull_poll(struct onrp_ota *o);
/* Block Transfer Completed owed: sent now if the data service takes it. */
void ota_pull_completed(struct onrp_ota *o);
uint64_t ota_pull_due(const struct onrp_ota *o);
/* Forget the transfer (keep the file's octets: resume) / drop it all. */
void ota_pull_stop(struct onrp_ota *o);
void ota_pull_drop(struct onrp_ota *o);
/* The headers of the first block: not this device's and it does not
 * route: out of this process (true). */
bool ota_pull_head(struct onrp_ota *o);
/* ota_pull.c for ota_pull_ctl.c: abort (general error, 5.3), the Block
 * Requests due, a First Block / Block Transfer of its parent. */
void ota_pull_abort(struct onrp_ota *o, uint8_t why);
void ota_pull_requests(struct onrp_ota *o);
void ota_pull_first(struct onrp_ota *o, const struct onrp_ota_msg *m);
void ota_pull_block(struct onrp_ota *o, const struct onrp_ota_msg *m);

/* ota_serve.c */
void ota_serve_rx(struct onrp_ota *o, uint32_t from, const struct onrp_ota_msg *m);
void ota_serve_poll(struct onrp_ota *o);
uint64_t ota_serve_due(const struct onrp_ota *o);
/* Every child told (again) / one child; the service ends (the child
 * served, the ones waiting). */
void ota_offer_all(struct onrp_ota *o);
void ota_offer(struct onrp_ota *o, uint32_t child);
void ota_serve_end_all(struct onrp_ota *o);
void ota_serve_forget(struct onrp_ota *o, uint32_t child);

/* ota_fill.c */
/* The child served's next block as a message (the First Block; its
 * blocks while it has no transfer TBs): sent if the window has it. */
void ota_fill_send(struct onrp_ota *o);
/* The lowest offset the child served still needs (UINT32_MAX none). */
uint32_t ota_fill_need(const struct onrp_ota *o);

/* ota_io.c */
/* Start the check of the whole file (its image ID). */
void ota_io_check(struct onrp_ota *o);
/* Reads due (the window ahead of the child served, the check's pieces),
 * the check's progress, a block owed as a message. */
void ota_io_pump(struct onrp_ota *o);
/* Reads only (in the MAC's context: no message sent). */
void ota_io_ahead(struct onrp_ota *o);
void ota_io_cancel(struct onrp_ota *o);
/* The window holds [off, off + len) (len 0: off itself, if before its end). */
bool ota_io_has(const struct onrp_ota *o, uint32_t off, uint32_t len);
/* Octets of the window from off on (0: off not in it). */
uint32_t ota_io_avail(const struct onrp_ota *o, uint32_t off);
const uint8_t *ota_io_at(const struct onrp_ota *o, uint32_t off);

#endif /* ONRP_OTA_PRIV_H_ */
