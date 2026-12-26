// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_confirm.h
 * @brief  The one action of the setup page that waits for the gateway's
 *         button: the rule, without the action itself.
 *
 *     NONE ──begin──> WAITING ──presses──> PRESSED ──take──> RUNNING
 *       ^                                                        │ done
 *       └────── its time is over ────── DONE <──fetch── FILE <───┤
 *                                        ^───────────────────────┘
 *
 * The page has no login: every device in the LAN reaches it. A form only
 * names what it wants; a person at the gateway lets it happen, with short
 * presses one after the other. How many confirm it (3 to 5), only the
 * browser that asked is told: a press meant for something else, or for an
 * action whose time is over, does not confirm another one that took its
 * place. One press alone lets a node join, always. Whoever sent the form
 * gets a random token, and only with it the result or the file — the file
 * once.
 *
 * Plain C: the caller brings the time (any clock in us that only goes
 * forward), the random octets, the lock and the action.
 */
#ifndef SETUP_PAGE_CONFIRM_H
#define SETUP_PAGE_CONFIRM_H

#include <stdbool.h>
#include <stdint.h>

/* How long an action waits for the press, and how long its result waits
 * to be fetched. */
#define PAGE_CONFIRM_US (60LL * 1000000LL)

/* The presses that confirm an action. Two are none: a second one when the
 * first shows nothing is easily made. */
#define PAGE_PRESSES_MIN 3U
#define PAGE_PRESSES_MAX 5U
/* So long after the last one was let go no more belong to them. */
#define PAGE_GAP_US (1500LL * 1000LL)
/* A result nobody asked for makes way for a new action after this; the
 * page asks every 2 s. */
#define PAGE_READ_US (10LL * 1000000LL)

#define PAGE_TOKEN_LEN 16U                          /* 128 random bits */
#define PAGE_TOKEN_HEX (2U * PAGE_TOKEN_LEN + 1U)   /* as text, with its NUL */

typedef enum {
	PAGE_NONE,    /* nothing, or not with this token */
	PAGE_WAITING, /* for the press */
	PAGE_PRESSED, /* confirmed: to be carried out */
	PAGE_RUNNING,
	PAGE_FILE,    /* carried out: its file waits to be fetched */
	PAGE_DONE,    /* over, its result can still be read */
} page_state_t;

typedef struct {
	page_state_t state;
	uint8_t token[PAGE_TOKEN_LEN];
	int64_t until_us;
	uint8_t want;    /* so many presses confirm it; the last action's, too */
	uint8_t presses; /* made so far */
	bool down;       /* the button went down while it waits */
	bool read;       /* its result was shown */
} page_confirm_t;

/* What the presses meant, once no more came. */
typedef enum {
	PAGE_COUNT_NOTHING,   /* none, or not as many as it takes */
	PAGE_COUNT_JOIN,      /* one: let a node join */
	PAGE_COUNT_CONFIRMED, /* the action that waits */
} page_count_t;

/* A new action waits from now on, for a number of presses that `random`
 * (an octet of any random value) draws, never the last action's. false:
 * another one is not finished, or its result was not shown yet — nothing
 * changes, neither for it nor for its time. */
bool page_confirm_begin(page_confirm_t *c, const uint8_t token[PAGE_TOKEN_LEN], uint8_t random,
			int64_t now);

/* The button went down. true: an action waits, so the press counts; what
 * it means is known only PAGE_GAP_US after the last one. */
bool page_confirm_down(page_confirm_t *c, int64_t now);
/* It was let go soon. true: counted. Not when the action came after the
 * button went down. */
bool page_confirm_up(page_confirm_t *c);
/* It is held instead: that opens the page, and none of the presses
 * before it counts. */
void page_confirm_held(page_confirm_t *c);
/* PAGE_GAP_US after the last press counted, and the button is up. */
page_count_t page_confirm_count(page_confirm_t *c, int64_t now);

/* PRESSED -> RUNNING. true once: carry it out now. */
bool page_confirm_take(page_confirm_t *c, int64_t now);
/* RUNNING -> FILE or DONE. */
void page_confirm_done(page_confirm_t *c, bool file, int64_t now);

/* What became of the action with this token (its text; NULL: none);
 * PAGE_NONE for every other token. Its result counts as shown then. */
page_state_t page_confirm_look(page_confirm_t *c, const char *token, int64_t now);
/* The file, with its token: FILE -> DONE. true once. */
bool page_confirm_fetch(page_confirm_t *c, const char *token, int64_t now);

/* An action waits for the press, whoever asks: the seconds left, else 0. */
uint32_t page_confirm_left_s(const page_confirm_t *c, int64_t now);

/* Its time is over: back to NONE, and the caller wipes what it keeps of
 * the action. Never while it runs. */
bool page_confirm_over(page_confirm_t *c, int64_t now);

/* A token as text. */
void page_confirm_text(const uint8_t token[PAGE_TOKEN_LEN], char out[PAGE_TOKEN_HEX]);

#endif /* SETUP_PAGE_CONFIRM_H */
