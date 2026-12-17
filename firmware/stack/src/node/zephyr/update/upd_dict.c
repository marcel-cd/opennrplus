// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The LZMA2 decoder's dictionary on MCUboot's second slot (upd_unpack.h;
 * nrf_compress's external dictionary, impl.). The decoder keeps a window
 * of the dictionary's size (the file's: 8 KB) as a ring and writes it out
 * in order through a small cache: each write here is the next part of the
 * image, so it goes to the slot and into the hash. A read at a position
 * of the ring is the image octet that position holds now — written in
 * this round of the ring if it lies before the next write, else one
 * round earlier — and comes back from the slot.
 *
 * On the way the image is checked against the header in clear: never
 * longer than its image length; MCUboot's header (its first 32 octets,
 * little endian: magic, load address, header size, protected TLV size,
 * image size, flags, version) has its magic and the same version; the
 * SHA-256 runs over header, image and protected TLVs — what MCUboot's
 * hash TLV covers.
 */

#include <errno.h>
#include <string.h>

#include <nrf_compress/implementation.h>
#include <nrf_compress/lzma_types.h>

#include "upd_unpack.h"

#define DICT_MAX      8192U       /* the file's dictionary (doc/node/update.org) */
#define MCUBOOT_MAGIC 0x96f3b83dU /* image header, version 1 */
#define MCUBOOT_HDR   32U

static struct {
	const struct upd_slot *slot;
	const struct onrp_ota_clear_hdr *h;
	size_t size;       /* the ring's (a round) */
	uint32_t written;  /* octets of the image in the slot */
	uint32_t hashed;   /* octets MCUboot's hash covers, 0 not known yet */
	uint8_t hdr[MCUBOOT_HDR];
	int err;
} d;

static uint32_t le(const uint8_t *p, unsigned int n)
{
	uint32_t v = 0;

	while (n-- > 0U) {
		v = (v << 8) | p[n];
	}
	return v;
}

/* MCUboot's header, once its 32 octets are there. */
static int header(const uint8_t *data, size_t len)
{
	const struct onrp_ota_clear_hdr *h = d.h;
	size_t k = MCUBOOT_HDR - d.written < len ? MCUBOOT_HDR - d.written : len;

	if (d.written >= MCUBOOT_HDR) {
		return 0;
	}
	memcpy(&d.hdr[d.written], data, k);
	if (d.written + k < MCUBOOT_HDR) {
		return 0;
	}
	uint32_t hdr_size = le(&d.hdr[8], 2), prot = le(&d.hdr[10], 2), body = le(&d.hdr[12], 4);
	uint64_t hashed = (uint64_t)hdr_size + prot + body;

	if (le(&d.hdr[0], 4) != MCUBOOT_MAGIC || hdr_size < MCUBOOT_HDR ||
	    hashed > h->image_len || d.hdr[20] != h->major || d.hdr[21] != h->minor ||
	    le(&d.hdr[22], 2) != h->revision || le(&d.hdr[24], 4) != h->build) {
		return -EBADMSG;
	}
	d.hashed = (uint32_t)hashed;
	return 0;
}

static int d_open(size_t size, size_t *buf_size)
{
	if (size == 0U || size > DICT_MAX) {
		*buf_size = DICT_MAX;
		return -ENOMEM; /* the file's is 8 KB: another is refused */
	}
	d.size = size;
	*buf_size = size;
	return 0;
}

static int d_close(void)
{
	return 0;
}

static size_t d_write(size_t pos, const uint8_t *data, size_t len)
{
	uint32_t limit;
	int err;

	if (d.err != 0) {
		return 0;
	}
	if (d.size == 0U || pos != d.written % d.size || len > d.h->image_len - d.written) {
		d.err = -EBADMSG; /* out of order, or longer than the header says */
		return 0;
	}
	err = header(data, len);
	err = err != 0 ? err : d.slot->write(d.slot->ctx, data, len);
	if (err != 0) {
		d.err = err;
		return 0;
	}
	/* Before the header is known only header octets come: all hashed. */
	limit = d.hashed != 0U ? d.hashed : d.written + len;
	if (d.written < limit) {
		upd_sha_add(data, (limit - d.written < len ? limit - d.written : len));
	}
	d.written += len;
	return len;
}

static size_t d_read(size_t pos, uint8_t *data, size_t len)
{
	size_t cur = d.size != 0U ? d.written % d.size : 0U;
	uint32_t base = d.written - cur; /* where this round of the ring began */
	size_t done = 0;

	while (d.err == 0 && done < len && pos < d.size) {
		bool before = pos >= cur; /* one round earlier */
		size_t n = before ? len - done : (cur - pos < len - done ? cur - pos : len - done);

		if (before && base < d.size) {
			memset(&data[done], 0, n); /* no earlier round: never referenced */
		} else {
			uint32_t at = before ? base - d.size + pos : base + pos;
			int err = d.slot->read(d.slot->ctx, at, &data[done], n);

			if (err != 0) {
				d.err = err;
				break;
			}
		}
		pos += n;
		done += n;
	}
	return done;
}

static const lzma_codec codec = {
	.dict_if = {.open = d_open, .close = d_close, .write = d_write, .read = d_read},
};

void *upd_dict_begin(const struct upd_slot *slot, const struct onrp_ota_clear_hdr *h)
{
	memset(&d, 0, sizeof(d));
	d.slot = slot;
	d.h = h;
	upd_sha_start();
	return (void *)&codec; /* nrf_compress takes it as void *, reads it only */
}

int upd_dict_err(void)
{
	return d.err;
}

int upd_dict_end(void)
{
	uint8_t hash[UPD_HASH_LEN];
	int err = d.err;

	upd_sha_end(hash);
	if (err == 0 && (d.written != d.h->image_len || d.hashed == 0U ||
			 memcmp(hash, d.h->hash, sizeof(hash)) != 0)) {
		err = -EBADMSG;
	}
	return err;
}
