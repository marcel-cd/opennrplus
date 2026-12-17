// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
#define OTA_OFFER_LATE_MS 300000U /* FT: ... then every this long to a child not done (impl.) */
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
/* FT: a pass only where it carries more than the children one at a time.
 * Every child gets the window's SDU per frame — the weakest link's, about
 * what that child's own link carries (the port's room()); one child alone
 * gets its transfer slot's TB, 11 subslots against 4: 11/4 of its own.
 * Worth it when sum over the children of (weakest / own) exceeds 11/4 with
 * a margin of 1.5 for the telling and the gaps: OTA_PASS_WORTH per mille.
 * Equal links: five children; one weak link among strong ones: more. */
#define OTA_PASS_WORTH    4125U
#define OTA_PASS_MIN      2U      /* fewer: never (the rule above needs 5 equal ones) */
/* FT: the pass's blocks wait for every child in it to know the window, at
 * most this long (32 children are told in about 25 s: each in its own DL
 * at its next occurrence; one that misses the start fetches it after). */
#define OTA_PASS_TELL_MS  30000U
#define OTA_PASS_RETRY_MS 5000U   /* FT: no window for a pass now: not tried again before this */
#define OTA_PASS_GATHER_MS (OTA_JITTER_MS + 1000U) /* FT: after the offers, before a pass */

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
/* ota_pull_ctl.c: its parent's window is on (a pass): it asks for nothing. */
bool ota_pull_in_pass(const struct onrp_ota *o);

/* ota_runs.c: what of the file the child holds — [0, got) and the runs.
 * Held: their octets. Skip: off, or the end of the held range it lies
 * in. New: the parts of [a, b) not held, into out (at most max; -1 more).
 * Fits: [a, b) can be held (it reaches got or a run, or the list has
 * room). Add: [a, b) held from now on. */
uint32_t ota_runs_held(const struct onrp_ota_pull *p);
uint32_t ota_runs_skip(const struct onrp_ota_pull *p, uint32_t off);
int ota_runs_new(const struct onrp_ota_pull *p, uint32_t a, uint32_t b, struct onrp_ota_run *out,
		 int max);
bool ota_runs_fits(const struct onrp_ota_pull *p, uint32_t a, uint32_t b);
void ota_runs_add(struct onrp_ota_pull *p, uint32_t a, uint32_t b);

/* ota_pass.c: the pass. Start: one for the children waiting and `also`
 * (the child served alone now, 0 none: the caller ends its service when it
 * began) — true: it began. Rx: a Start Transfer / Block Request of child f while it runs
 * (true: taken). Left: f completed or left. Send: First Blocks and blocks
 * due (the pump). End: the window closes. Need: the offset it reads next
 * (UINT32_MAX none). Due: when to look again (0: not running). */
bool ota_pass_start(struct onrp_ota *o, uint32_t also);
bool ota_pass_rx(struct onrp_ota *o, struct onrp_ota_offer *f, const struct onrp_ota_msg *m);
void ota_pass_left(struct onrp_ota *o, struct onrp_ota_offer *f);
void ota_pass_send(struct onrp_ota *o);
void ota_pass_end(struct onrp_ota *o);
uint32_t ota_pass_need(const struct onrp_ota *o);
uint64_t ota_pass_due(const struct onrp_ota *o);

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
