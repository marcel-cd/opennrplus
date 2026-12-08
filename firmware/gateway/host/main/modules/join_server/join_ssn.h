// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_ssn — the numbers the join server's Parameter Updates go under
 * (plan 2.9; rules K2, C1): the OSCORE Sender Sequence Number of a
 * member's context, which must never be used twice with its Sender Key
 * (RFC 8613 7.2.1). A member's record may be at two gateways for a while
 * — the one that admitted it and the one it moved to. So that no two ever
 * send under the same number, each gateway numbers
 *
 *     (counter << 8) | block
 *
 * block: the number of its Long RD ID block in the NetworkConfig (1..239;
 * 0 without a cloud), counter rising by one per update. The member's
 * replay window takes only numbers above the ones it has seen (7.4), so
 * a gateway that takes a record over starts a few counters on. The
 * Partial IV's 40 bits leave the counter 32 (the join library refuses
 * to send beyond).
 *
 * Plain logic: no storage, no clock (host/test/t_ssn.c).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define JOIN_SSN_BLOCK_MAX 239U
/* A record from the cloud starts this many counters on: above what the
 * gateway that had it used since it told the cloud last. */
#define JOIN_SSN_AHEAD 16U
/* So the cloud is told the numbers at least this often, answer or not. */
#define JOIN_SSN_TELL_EVERY 8U

/* The block number of the Long RD ID block that starts at long_first
 * (block b is b * 0x100 .. b * 0x100 + 0xFF); 0: none, or not a block. */
uint8_t join_ssn_block(uint32_t long_first);

/* The number to send under: the record's stored one, in this gateway's
 * block. */
uint64_t join_ssn_now(uint64_t stored, uint8_t block);
/* The number to store once `used` was sent under: the next counter. */
uint64_t join_ssn_after(uint64_t used);

/* A record stored before the gateways numbered this way holds the plain
 * next number (0, 1, 2, …): the one to store in its place, above every
 * number used. */
uint64_t join_ssn_from_plain(uint64_t plain, uint8_t block);

/* A record from the cloud, `imported` its stored number; `own` the stored
 * number of a record this gateway has for the same member (0: none) — it
 * may be the same context, so never below its own either. The number to
 * store. */
uint64_t join_ssn_imported(uint64_t imported, uint64_t own, uint8_t block);

/* After a number was used and `stored` is the next: true every
 * JOIN_SSN_TELL_EVERY counters — the cloud is told the record again, so
 * that what it has is never JOIN_SSN_AHEAD behind. */
bool join_ssn_tell(uint64_t stored);

/* Whether a number may be used now. A gateway of a cloud (it has its
 * certificate) uses none while it has no broker session: the cloud could
 * not be told, and the record it hands to the next gateway — or to this
 * one, added again under the same block — would fall more than
 * JOIN_SSN_AHEAD behind: a number used twice under one key (7.2.1). A
 * gateway without a cloud hands no record on and is not held back. */
bool join_ssn_may_use(bool has_cloud, bool connected);
