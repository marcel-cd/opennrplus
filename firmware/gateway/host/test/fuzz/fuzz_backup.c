// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/backup/backup_crypt.c and backup_codec.c with random input: the
 * file a person uploads on the setup page to restore a network. The
 * input is that file, opened with the passphrase PASS; the same octets
 * are also read as what a file holds once it is open. */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>

#include "fuzz_common.h"
#include "modules/backup/backup_codec.h"
#include "modules/backup/backup_crypt.h"

#define PASS "correct horse"
/* A file names its own count of key rounds, up to a million: a second per
 * input. Here only files of a few rounds are opened, and those above the
 * limit, which are refused before any round. */
#define ROUNDS_MOST 64UL

static backup_t s_a, s_b;
static uint8_t s_plain[BACKUP_PLAIN_MAX + 1U], s_again[BACKUP_PLAIN_MAX];
static char s_file[24000];

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	FUZZ_CHECK(psa_crypto_init() == PSA_SUCCESS);
	return 0;
}

/* The count in the file's first line: every digit there is, as
 * backup_open() reads it (zeros in front too), and no further than the
 * first number above the limit. */
static unsigned long rounds_of(const uint8_t *data, size_t size)
{
	unsigned long n = 0;

	for (size_t i = 14; i < size && n <= BACKUP_ITERATIONS_MAX; i++) {
		if (data[i] < '0' || data[i] > '9') {
			break;
		}
		n = n * 10UL + (unsigned long)(data[i] - '0');
	}
	return n;
}

/* The file's first line is "ONRP-BACKUP 1 ", a count in digits and the
 * line's end, nothing else. */
static bool first_line(const uint8_t *data, size_t size)
{
	size_t i = 14;

	if (size < 16U || memcmp(data, "ONRP-BACKUP 1 ", 14) != 0) {
		return false;
	}
	while (i < size && data[i] >= '0' && data[i] <= '9') {
		i++;
	}
	i += i < size && data[i] == '\r' ? 1U : 0U;
	return i > 14U && i < size && data[i] == '\n' && data[14] != '\r';
}

/* Sealed into a file and opened again: the same octets, and only with
 * the passphrase. */
static void sealed(const uint8_t *in, size_t size)
{
	static const uint8_t salt[BACKUP_SALT_LEN] = {1}, nonce[BACKUP_NONCE_LEN] = {2};
	size_t len = 0, n = 0;

	FUZZ_CHECK(sizeof(s_file) >= backup_file_max(BACKUP_PLAIN_MAX));
	FUZZ_CHECK(backup_seal(in, size, PASS, 2, salt, nonce, s_file, sizeof(s_file), &len) == 0);
	FUZZ_CHECK(len == strlen(s_file) && len < backup_file_max(size));
	FUZZ_CHECK(backup_open(s_file, len, PASS, s_again, sizeof(s_again), &n) == 0);
	FUZZ_CHECK(n == size && memcmp(s_again, in, size) == 0);
	FUZZ_CHECK(backup_open(s_file, len, PASS "!", s_again, sizeof(s_again), &n) == -EBADMSG);
	FUZZ_CHECK(backup_seal(in, size, PASS, 2, salt, nonce, s_file, backup_file_max(size) - 1U,
			       &len) == -ENOSPC);
}

/* What a file holds: read, and written again it is the same octets. */
static void plain(const uint8_t *data, size_t size)
{
	uint8_t *in = fuzz_copy(data, size);

	if (backup_decode(in, size, &s_a) == 0) {
		FUZZ_CHECK(s_a.count <= BACKUP_NODES_MAX);
		FUZZ_CHECK(size == BACKUP_HEAD_LEN + s_a.count * BACKUP_NODE_LEN);
		FUZZ_CHECK(backup_encode(&s_a, s_again, sizeof(s_again)) == size);
		FUZZ_CHECK(memcmp(s_again, in, size) == 0);
		FUZZ_CHECK(backup_encode(&s_a, s_again, size - 1U) == 0U);
		FUZZ_CHECK(backup_decode(s_again, size, &s_b) == 0 &&
			   memcmp(&s_a, &s_b, sizeof(s_a)) == 0);
		sealed(in, size);
	} else {
		static const backup_t none;

		FUZZ_CHECK(memcmp(&s_a, &none, sizeof(none)) == 0); /* nothing half read */
	}
	free(in);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	unsigned long rounds = rounds_of(data, size);
	char *file = (char *)fuzz_copy(data, size);
	size_t n = SIZE_MAX;
	int err;

	plain(data, size);
	if (rounds <= ROUNDS_MOST || rounds > BACKUP_ITERATIONS_MAX) {
		s_plain[BACKUP_PLAIN_MAX] = 0xA5;
		err = backup_open(file, size, PASS, s_plain, BACKUP_PLAIN_MAX, &n);
		FUZZ_CHECK(s_plain[BACKUP_PLAIN_MAX] == 0xA5);
		FUZZ_CHECK(err == 0 || err == -EINVAL || err == -EBADMSG || err == -ENOSPC ||
			   err == -ENOMEM);
		/* Only a file with that first line gets as far as its
		 * passphrase: the count is not taken from anywhere else. */
		FUZZ_CHECK(err == -EINVAL || first_line(data, size));
		if (err == 0) {
			/* Opened: it was sealed with this passphrase, and holds
			 * no more than the room for it. */
			FUZZ_CHECK(n <= BACKUP_PLAIN_MAX);
			plain(s_plain, n);
		}
	}
	free(file);
	return 0;
}
