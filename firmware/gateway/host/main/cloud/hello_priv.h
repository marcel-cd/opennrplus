// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* hello internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>

#include "cloud_url.h"

/* A pairing code as the request carries it (HelloRequest.pairing_code),
 * with its NUL. */
#define HELLO_CODE_MAX 17

/* ---- hello_state.c: what the gateway is doing about its cloud -------- */

/* Each has its sentence in hello_state_text(). */
typedef enum {
	HELLO_NO_NET,      /* not on the network yet */
	HELLO_LOOKING,     /* looking for a cloud in this network */
	HELLO_WAITING,     /* a cloud answered: waiting to be added there */
	HELLO_PAIRING,     /* asking a cloud with the pairing code */
	HELLO_REFUSED,     /* the cloud refused */
	HELLO_UNREACHABLE, /* no answer from the cloud */
	HELLO_ADDED,       /* added: the code and the certificate are stored */
	HELLO_UNLISTED,    /* its own cloud no longer lists it */
	HELLO_NOT_OURS,    /* added by a cloud that is not its own: nothing taken */
	HELLO_OFFER,       /* a cloud wants to add it: waiting for a person's word */
	HELLO_ACCEPTED,    /* asking the cloud a person accepted */
} hello_state_t;

/* The state and the cloud's host it is about ("" where none); a change
 * goes to the log as its sentence. Any task. */
void hello_state_set(hello_state_t st, const char *host);

/* ---- hello_ask.c: one hello and its answer --------------------------- */

typedef enum {
	HELLO_ANSWER_NONE, /* no answer, or one that is none (logged) */
	HELLO_ANSWER_PENDING,
	HELLO_ANSWER_ADDED,    /* added, and something new is stored: the code and
	                        * certificate, or its broker's new address */
	HELLO_ANSWER_SAME,     /* added, with what the gateway has */
	HELLO_ANSWER_REFUSED,
	HELLO_ANSWER_NOT_OURS, /* added, but the pin says no: nothing stored */
	HELLO_ANSWER_OFFER,    /* added, but a person has to accept this cloud
	                        * first: nothing stored */
	HELLO_ANSWER_REPLACED, /* a new board took its place and its network: the
	                        * proof verified with the pin (enrol_pin_replaced) */
} hello_answer_t;

/* What a hello works with — the request, the answer, their encoded
 * forms: 11 KB from the heap (the PSRAM where there is one), for as
 * long as the task says hello. NULL: no memory. */
typedef struct hello_ask hello_ask_t;
hello_ask_t *hello_ask_new(void);
void hello_ask_free(hello_ask_t *a);

/* POST <url>/gateways/hello with the pairing code ("" none); blocks for
 * up to the HTTP timeout, before an https request also for the time.
 * chosen: a person or the gateway's maker named this address; a gateway
 * that belongs to no cloud and has nodes takes a certificate from no
 * other. */
hello_answer_t hello_ask(hello_ask_t *a, const char *url, const char *code, bool chosen);

/* ---- hello_pair.c: the address and pairing code a person gave -------- */

/* The pair into url (CLOUD_URL_MAX) and code (HELLO_CODE_MAX); false:
 * none is waiting. */
bool hello_pair_get(char *url, char *code);
/* Used or refused: forgotten — unless a person gave another since. */
void hello_pair_drop(const char *url, const char *code);
/* A person decided something else since: forgotten. */
void hello_pair_clear(void);

/* ---- hello_offer.c: a cloud in the LAN, a person's word for it ------- */

/* The cloud at url wants to add the gateway ("": none does any more). */
void hello_offer_set(const char *url);
/* The address a person accepted, into url (CLOUD_URL_MAX); false: none,
 * or its time is over. */
bool hello_accepted_get(char *url);
/* The offer and the word for it are used up, or do not count any more. */
void hello_offer_clear(void);

/* ---- hello_where.c: where a hello goes, one round of asking ---------- */

/* Who was asked, in the order of hello.h. */
typedef enum {
	HELLO_AT_NONE, /* nobody: no cloud to ask */
	HELLO_AT_PAIR,
	HELLO_AT_ACCEPTED,
	HELLO_AT_OWN,
	HELLO_AT_BUILT_IN,
	HELLO_AT_LAN,
} hello_at_t;

typedef struct {
	hello_answer_t answer;
	hello_at_t     at;                   /* who gave it, or was asked last */
	char           url[CLOUD_URL_MAX];   /* its address */
	char           host[CLOUD_HOST_MAX]; /* its host, for the texts */
} hello_round_t;

/**
 * One round on the hello task: a hello to the first address of the
 * order, and — where the gateway's own cloud gives no answer — one to
 * the next (the cloud may have moved). with_pair: an address a person
 * gave comes first and alone, one a person accepted before the others.
 * The address that answers "added" is kept as the cloud's — but one
 * found in the LAN does not take the place of one a person gave or of an
 * https one. Blocks for up to two HTTP timeouts and a look into the LAN.
 */
void hello_round(hello_ask_t *ask, bool with_pair, hello_round_t *r);

/* ---- hello_check.c: where an added gateway stands -------------------- */

/* One check and what follows from its answer. The hello task. */
void hello_check_run(hello_ask_t *ask);

/* ---- hello.c ---------------------------------------------------------- */

/* The next hello now: ends the task's pause, starts the task if the
 * gateway has no certificate and none runs. Any task. */
void hello_kick(void);

/* The gateway's own cloud no longer lists it: the certificate and the
 * code are wiped and CLOUD_EVENT_FORGOTTEN is published, the pin and
 * the cloud's address stay. The hello task, which then says hello
 * until the gateway is added again. */
void hello_unlisted(const char *host);

/* Its own cloud has a new board in its place, with the network it runs
 * (HELLO_ANSWER_REPLACED): as hello_unlisted() where it still has a
 * certificate, and the network goes (net_config_leave()); the gateway
 * makes one of its own and says hello with it. The hello task. */
void hello_replaced(const char *host);
