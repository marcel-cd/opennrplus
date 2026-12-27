// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What stands around the hello's files in fuzz_hello.c: what the gateway
 * has on file (hello_world.c), the addresses that answer, and the
 * certificates of two clouds (hello_pki.c; made by ../make_pki.sh). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cloud_url.h"
#include "enrol.h"

#define H_LAN_URL   "http://192.168.1.20:3000/api" /* announced in the LAN */
#define H_PAIR_URL  "http://192.168.1.77:3000/api" /* typed by a person */
#define H_HTTPS_URL "https://cloud.example/api"
#define H_OTHER_URL "http://192.168.1.30:3000/api"
#define H_CODE      "GW-01" /* the name in the gateway's own certificates */
#define H_ANSWERS   3

/* The gateway: what is on file, and what a round did. */
extern struct h_gateway {
	char code[17], host[65], fp[65], cert[1280], chain[4096];
	uint16_t port;
	char url[CLOUD_URL_MAX];
	bool url_given;
	unsigned int nodes;
	bool lan;  /* a cloud is announced in the LAN */
	bool pair; /* a person typed an address and a code */
	int writes;
	unsigned int unlisted, replaced, asked;
	char unlisted_host[CLOUD_HOST_MAX];
} H;

/* The random numbers of a hello (its nonce) begin anew: every input gets
 * the same ones. */
void h_random_begin(void);

/* The answers of the addresses asked, in the order they are asked. */
extern struct h_answer {
	bool there;
	int status;
	uint8_t body[onrp_cloud_HelloResponse_size + 64];
	size_t len;
} h_answer[H_ANSWERS];

/* hello_pki.c. The certificates (DER) by number: the gateway's own, a
 * later one, one for another board's key, one of another cloud. */
enum { H_LEAF, H_LEAF2, H_LEAF_OTHER, H_LEAF_THEIRS, H_LEAVES };
void h_pki_load(void);
/* Its SHA-256 as the identity keeps it. */
const char *h_fp(int leaf);
/* A cloud's "added": this certificate, its cloud's chain (0 ours, 1 the
 * other cloud's, 2 none), into resp. */
void h_enrol(onrp_cloud_EnrolResponse *resp, int leaf, int chain);
/* The gateway's key (PEM) for keystore_load_pk(). */
extern uint8_t h_key[512];
extern size_t h_key_len;
