// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/backup/backup_codec.c and backup_crypt.c: a backup survives
 * its file, and only its passphrase opens it. */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>

#include "check.h"
#include "modules/backup/backup_codec.h"
#include "modules/backup/backup_crypt.h"

#define ITER 1000U /* the tests' own count: 50 000 takes long on a PC too */

static backup_t s_a, s_b;
static uint8_t s_plain[BACKUP_PLAIN_MAX], s_back[BACKUP_PLAIN_MAX];
static char s_file[16384];

static void fill(backup_t *b, uint16_t count)
{
	memset(b, 0, sizeof(*b));
	b->network_id = 0xCAFE0042;
	b->sink_long_rd_id = 0x0001;
	b->long_first = 0x0100;
	b->long_last = 0x01FF;
	for (unsigned int i = 0; i < sizeof(b->join_key); i++) {
		b->join_key[i] = (uint8_t)(0xA0 + i);
	}
	b->count = count;
	for (uint16_t n = 0; n < count; n++) {
		backup_node_t *e = &b->node[n];

		for (int i = 0; i < 8; i++) {
			e->eui64[i] = (uint8_t)(n * 8 + i);
		}
		memset(e->x, (int)(n + 1), sizeof(e->x));
		memset(e->y, (int)(n + 2), sizeof(e->y));
		e->long_rd_id = 0x0100U + n;
		e->model = (uint16_t)(0x1234 + n);
		e->how = (uint8_t)(1 + n % 4);
	}
}

static int hex_eq(const uint8_t *b, const char *hex)
{
	for (size_t i = 0; hex[2 * i] != '\0'; i++) {
		unsigned int v;

		if (sscanf(&hex[2 * i], "%2x", &v) != 1 || b[i] != v) {
			return 0;
		}
	}
	return 1;
}

int main(void)
{
	static const uint8_t salt[BACKUP_SALT_LEN] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
	static const uint8_t nonce[BACKUP_NONCE_LEN] = {9, 8, 7, 6, 5, 4, 3, 2, 1};
	uint8_t key[BACKUP_KEY_LEN];
	size_t len, file_len, back_len;

	if (psa_crypto_init() != PSA_SUCCESS) {
		printf("t_backup: no PSA crypto\n");
		return 1;
	}

	CASE("PBKDF2-HMAC-SHA256 gives the known keys");
	CHECK(backup_kdf("passwd", (const uint8_t *)"salt", 4, 1, key) == 0);
	CHECK(hex_eq(key, "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"));
	CHECK(backup_kdf("password", (const uint8_t *)"salt", 4, 4096, key) == 0);
	CHECK(hex_eq(key, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a"));
	CHECK(backup_kdf("", salt, sizeof(salt), ITER, key) == -EINVAL);

	CASE("the plaintext: a network and every node back as they were");
	fill(&s_a, BACKUP_NODES_MAX);
	len = backup_encode(&s_a, s_plain, sizeof(s_plain));
	CHECK(len == BACKUP_PLAIN_MAX);
	CHECK(memcmp(s_plain, "ONRPBK\x01", 7) == 0);
	CHECK(backup_decode(s_plain, len, &s_b) == 0);
	CHECK(memcmp(&s_a, &s_b, sizeof(s_a)) == 0);

	CASE("the plaintext: no nodes, and one length that does not match its count");
	fill(&s_a, 0);
	len = backup_encode(&s_a, s_plain, sizeof(s_plain));
	CHECK(len == BACKUP_HEAD_LEN);
	CHECK(backup_decode(s_plain, len, &s_b) == 0 && s_b.count == 0);
	fill(&s_a, 3);
	len = backup_encode(&s_a, s_plain, sizeof(s_plain));
	CHECK(backup_decode(s_plain, len - 1, &s_b) == -EINVAL);
	CHECK(backup_encode(&s_a, s_plain, len - 1) == 0);
	s_plain[0] = 'X';
	CHECK(backup_decode(s_plain, len, &s_b) == -EINVAL);

	CASE("the file: its first line, and its passphrase opens it");
	fill(&s_a, 5);
	len = backup_encode(&s_a, s_plain, sizeof(s_plain));
	CHECK(backup_seal(s_plain, len, "correct horse", ITER, salt, nonce, s_file, sizeof(s_file),
			  &file_len) == 0);
	CHECK(strncmp(s_file, "ONRP-BACKUP 1 1000\n", 19) == 0);
	CHECK(file_len == strlen(s_file) && file_len < backup_file_max(len));
	CHECK(backup_open(s_file, file_len, "correct horse", s_back, sizeof(s_back), &back_len) == 0);
	CHECK(back_len == len && memcmp(s_plain, s_back, len) == 0);
	CHECK(backup_decode(s_back, back_len, &s_b) == 0);
	CHECK(memcmp(&s_a, &s_b, sizeof(s_a)) == 0);

	CASE("the file: a wrong passphrase does not open it");
	CHECK(backup_open(s_file, file_len, "correct horsf", s_back, sizeof(s_back), &back_len) ==
	      -EBADMSG);

	CASE("the file: one changed character, and its lines broken, as a mailer may");
	s_file[40] = s_file[40] == 'A' ? 'B' : 'A';
	CHECK(backup_open(s_file, file_len, "correct horse", s_back, sizeof(s_back), &back_len) ==
	      -EBADMSG);
	s_file[40] = s_file[40] == 'A' ? 'B' : 'A';
	memmove(&s_file[61], &s_file[60], file_len - 60 + 1);
	s_file[60] = '\n';
	CHECK(backup_open(s_file, file_len + 1, "correct horse", s_back, sizeof(s_back),
			  &back_len) == 0);

	CASE("not a backup: another first line, an iteration count out of range, no base64");
	CHECK(backup_open("hello\n", 6, "x", s_back, sizeof(s_back), &back_len) == -EINVAL);
	CHECK(backup_open("ONRP-BACKUP 1 0\nAAAA\n", 21, "x", s_back, sizeof(s_back), &back_len) ==
	      -EINVAL);
	CHECK(backup_open("ONRP-BACKUP 1 99999999\nAAAA\n", 28, "x", s_back, sizeof(s_back),
			  &back_len) == -EINVAL);
	CHECK(backup_open("ONRP-BACKUP 1 10\n!!!!\n", 22, "x", s_back, sizeof(s_back), &back_len) ==
	      -EINVAL);
	/* More pad characters than a group of four can end with. */
	CHECK(backup_open("ONRP-BACKUP 1 10\nAAAA====\n", 26, "x", s_back, sizeof(s_back),
			  &back_len) == -EINVAL);

	CASE("the count stands in the first line: none there is no backup, whatever follows");
	fill(&s_a, 1);
	len = backup_encode(&s_a, s_plain, sizeof(s_plain));
	CHECK(backup_seal(s_plain, len, "correct horse", ITER, salt, nonce, s_file, sizeof(s_file),
			  &file_len) == 0);
	/* The same file with its count on a line of its own. */
	memmove(&s_file[20], &s_file[19], file_len - 19 + 1);
	memcpy(s_file, "ONRP-BACKUP 1 \n1000\n", 20);
	CHECK(backup_open(s_file, file_len + 1, "correct horse", s_back, sizeof(s_back),
			  &back_len) == -EINVAL);
	/* Digits only: no sign, no space before them. */
	CHECK(backup_open("ONRP-BACKUP 1 +10\nAAAA\n", 23, "x", s_back, sizeof(s_back),
			  &back_len) == -EINVAL);

	CASE("base64 with more '=' than a group ends with is none");
	CHECK(backup_open("ONRP-BACKUP 1 10\n====\n", 22, "x", s_back, sizeof(s_back), &back_len) ==
	      -EINVAL);
	CHECK(backup_open("ONRP-BACKUP 1 10\nAAAAA===\n", 26, "x", s_back, sizeof(s_back),
			  &back_len) == -EINVAL);

	return t_result("t_backup");
}
