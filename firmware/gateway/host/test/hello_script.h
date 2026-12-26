// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The world around cloud/hello_where.c, hello_check.c and hello_offer.c
 * for their tests (hello_script.c): the clouds and their answers, the
 * LAN, the address on file, the clock — set by a test — and what the
 * tested code then did. */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hello_priv.h"

/* A cloud's addresses in the cases. */
#define OWN  "http://192.168.1.10:3000/api" /* host 192.168.1.10 */
#define LAN  "http://192.168.1.77:3000/api" /* host 192.168.1.77 */
#define LAN2 "http://10.0.0.5:3000/api"
#define FAR  "https://cloud.example/api"

#define SCRIPT_CLOUDS 4
#define SCRIPT_ASKS   4

/* ---- set by a test ---- */

/* Start a case: nothing remembered, no cloud anywhere, the network up,
 * `own` ("" none) the cloud's address on file. */
void script_reset(const char *own);
/* The address on file came from a person, with a pairing code. */
void script_own_given(void);
/* The gateway has a certificate, a pin (script_reset(): neither). */
void script_belongs(bool enrolled, bool pin);
/* The clock goes on by so many seconds. */
void script_later(int64_t seconds);
/* The cloud at url answers a hello so; any other address: no answer. A
 * cloud that would add the gateway (HELLO_ANSWER_OFFER) adds it if a
 * person or the maker chose it, as hello_ask.c does. */
void script_cloud(const char *url, hello_answer_t answer);
/* What the LAN announces at an even and at an odd turn (NULL: no cloud). */
void script_lan(const char *even, const char *odd);
/* A person's address and pairing code wait. */
void script_pair(const char *url, const char *code);
void script_net(bool up);

/* ---- what happened ---- */

typedef struct {
	char asked[SCRIPT_ASKS][CLOUD_URL_MAX]; /* the hellos, in their order */
	int n_asked;
	char code[HELLO_CODE_MAX];        /* the pairing code of the last one */
	char own[CLOUD_URL_MAX];          /* the cloud's address on file now */
	bool own_given;                   /* … marked as given by a person */
	bool chosen;                      /* the last one's cloud was */
	int kicked;                       /* hello_kick() */
	int looks;                        /* into the LAN */
	int enrolled;                     /* CLOUD_EVENT_ENROLLED published */
	int unlisted;                     /* hello_unlisted() called … */
	char unlisted_host[CLOUD_HOST_MAX]; /* … with this host */
	int replaced;                     /* hello_replaced() called … */
	char replaced_host[CLOUD_HOST_MAX]; /* … with this host */
	int pair_dropped;
	hello_state_t state;              /* the last hello_state_set() */
	char state_host[CLOUD_HOST_MAX];
} script_seen_t;

extern script_seen_t seen;

/* The i-th hello went to url. */
bool script_asked(int i, const char *url);
