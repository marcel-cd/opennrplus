// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   pub_hold.h
 * @brief  Messages kept while they cannot go to the broker: a first-in,
 *         first-out list in one block of memory (plain C, tested on the
 *         PC: test/t_hold.c).
 *
 * A record is what the caller gives: some octets, kept as they are. When
 * a new one does not fit, the oldest ones go until it does: the newest
 * state of a node is worth more than its oldest. No locking: the caller's.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct pub_hold {
	uint8_t *mem;     /* the block */
	size_t cap;       /* its size */
	size_t head;      /* where the oldest record starts */
	size_t used;      /* octets taken, each record with its length (4) */
	uint32_t count;   /* records in it */
	uint32_t dropped; /* records that went for a newer one, since the start */
};

/** An empty list in mem[cap]; mem NULL or cap 0: a list that keeps nothing. */
void pub_hold_init(struct pub_hold *h, uint8_t *mem, size_t cap);

/**
 * Keep rec[len] as the newest record. Oldest records go until it fits.
 * @return false if it can never fit (len 0, or longer than the block holds)
 */
bool pub_hold_put(struct pub_hold *h, const void *rec, size_t len);

/** The oldest record's length; 0: the list is empty. */
size_t pub_hold_next(const struct pub_hold *h);

/**
 * The oldest record into out[cap], and out of the list.
 * @return its length; 0: the list is empty, or the record is longer than
 *         cap (it stays)
 */
size_t pub_hold_take(struct pub_hold *h, void *out, size_t cap);
