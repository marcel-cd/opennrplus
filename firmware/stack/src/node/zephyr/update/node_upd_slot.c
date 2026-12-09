// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MCUboot's second slot as the unpacker's slot (upd_unpack.h): the image
 * written in order from offset 0, read back where it was written (the
 * LZMA2 dictionary, upd_dict.c). The DK's slot is in the internal flash,
 * the Thingy:91 X's in the external one (doc/node/update.org, "The
 * bootloader and the slots"); the partition manager names it
 * (slot1_partition: mcuboot_secondary).
 *
 *  - Its last page, where MCUboot's trailer lies (magic, image ok, swap
 *    information), is erased first: boot_request_upgrade() writes there.
 *    An image may use the slot up to it (impl.).
 *  - The others are erased as the writing reaches them (impl.), so a
 *    failure early erases little again.
 *  - Writes go out in the flash's write blocks; what is left of a block
 *    waits in tail[] (and is read from there) until the next write or
 *    the end.
 *  - The dictionary reads a few octets at a time, mostly in a row: they
 *    come through a read-ahead of RA_LEN octets (impl.).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/storage/flash_map.h>

#include "node_upd_priv.h"

#define SLOT_ID   FIXED_PARTITION_ID(slot1_partition)
#define TAIL_MAX  16U
#define RA_LEN    64U

static struct {
	const struct flash_area *fa;
	size_t page;      /* the erase unit */
	uint32_t erased;  /* [0, erased) erased */
	uint32_t done;    /* [0, done) in the flash */
	size_t align;     /* the write block */
	uint8_t tail[TAIL_MAX];
	size_t tail_n;
	uint8_t ra[RA_LEN];
	uint32_t ra_off;
	size_t ra_n;
} s;

static int page_of(const struct flash_area *fa, off_t at, size_t *page)
{
	struct flash_pages_info pi;
	int err = flash_get_page_info_by_offs(flash_area_get_device(fa), fa->fa_off + at, &pi);

	*page = err == 0 ? pi.size : 0U;
	return err != 0 ? err : (pi.size == 0U || fa->fa_size % pi.size != 0U ? -EINVAL : 0);
}

int node_upd_slot_max(uint32_t *max)
{
	const struct flash_area *fa;
	size_t page;
	int err = flash_area_open(SLOT_ID, &fa);

	if (err != 0) {
		return err;
	}
	err = page_of(fa, 0, &page);
	*max = err == 0 ? (uint32_t)(fa->fa_size - page) : 0U; /* the last page: the trailer */
	flash_area_close(fa);
	return err;
}

/* n octets (whole write blocks) at done. */
static int put(const uint8_t *data, size_t n)
{
	int err;

	while (s.erased < s.done + n) {
		err = flash_area_flatten(s.fa, s.erased, s.page);
		if (err != 0) {
			return err;
		}
		s.erased += (uint32_t)s.page;
	}
	err = flash_area_write(s.fa, s.done, data, n);
	s.done += err == 0 ? (uint32_t)n : 0U;
	return err;
}

static int sl_write(void *ctx, const uint8_t *data, size_t len)
{
	int err = 0;

	ARG_UNUSED(ctx);
	while (err == 0 && len > 0U) {
		if (s.tail_n > 0U || len < s.align) {
			size_t k = MIN(s.align - s.tail_n, len);

			memcpy(&s.tail[s.tail_n], data, k);
			s.tail_n += k;
			data += k;
			len -= k;
			if (s.tail_n == s.align) {
				err = put(s.tail, s.align);
				s.tail_n = 0;
			}
			continue;
		}
		size_t n = len - len % s.align;

		err = put(data, n);
		data += n;
		len -= n;
	}
	return err;
}

static int sl_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	ARG_UNUSED(ctx);
	while (len > 0U) {
		if (off >= s.done) { /* not in the flash yet */
			if (off - s.done + len > s.tail_n) {
				return -EINVAL;
			}
			memcpy(buf, &s.tail[off - s.done], len);
			return 0;
		}
		if (off < s.ra_off || off >= s.ra_off + s.ra_n) {
			s.ra_off = off;
			s.ra_n = MIN((size_t)RA_LEN, s.done - off);
			int err = flash_area_read(s.fa, off, s.ra, s.ra_n);

			if (err != 0) {
				s.ra_n = 0;
				return err;
			}
		}
		size_t k = MIN(len, s.ra_off + s.ra_n - off);

		memcpy(buf, &s.ra[off - s.ra_off], k);
		buf += k;
		off += (uint32_t)k;
		len -= k;
	}
	return 0;
}

int node_upd_slot_open(struct upd_slot *u)
{
	int err;

	memset(&s, 0, sizeof(s));
	err = flash_area_open(SLOT_ID, &s.fa);
	if (err != 0) {
		return err;
	}
	err = page_of(s.fa, 0, &s.page);
	s.align = flash_area_align(s.fa);
	if (err == 0 && (s.align == 0U || s.align > TAIL_MAX)) {
		err = -ENOTSUP;
	}
	if (err == 0) { /* MCUboot's trailer */
		err = flash_area_flatten(s.fa, s.fa->fa_size - s.page, s.page);
	}
	if (err != 0) {
		flash_area_close(s.fa);
		s.fa = NULL;
		return err;
	}
	*u = (struct upd_slot){.write = sl_write, .read = sl_read};
	return 0;
}

int node_upd_slot_finish(void)
{
	if (s.tail_n == 0U) {
		return 0;
	}
	memset(&s.tail[s.tail_n], flash_area_erased_val(s.fa), s.align - s.tail_n);
	s.tail_n = 0;
	return put(s.tail, s.align);
}

void node_upd_slot_close(bool erase)
{
	if (s.fa == NULL) {
		return;
	}
	if (erase) { /* what this take wrote, and the trailer */
		if (s.erased != 0U) {
			(void)flash_area_flatten(s.fa, 0, s.erased);
		}
		(void)flash_area_flatten(s.fa, s.fa->fa_size - s.page, s.page);
	}
	flash_area_close(s.fa);
	s.fa = NULL;
}

int node_upd_slot_clean(void)
{
	return boot_erase_img_bank(SLOT_ID);
}
