// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update_store.c
 * @brief  Update files in the `update` partition (partitions_4mb.csv).
 *
 * Two slots of half the partition each (impl.): the file the control
 * element names and the next one. Which slot holds which file, and whether
 * it is complete, is a table in NVS (namespace "update", key "slots"); a
 * slot being written counts as empty after a restart. Sectors are erased
 * as the writing reaches them, so a piece costs at most one erase.
 */
#include "update_priv.h"

#include <errno.h>
#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "nvs.h"

static const char *TAG = "update";

#define NS        "update"
#define KEY       "slots"
#define SLOTS     2
#define SUBTYPE   0x40 /* partitions_4mb.csv */
#define SECTOR    4096u

enum { EMPTY = 0, WRITING = 1, COMPLETE = 2 };

typedef struct {
	uint32_t length;   /* the whole file */
	uint16_t image_id;
	uint8_t  state;
	uint8_t  rsv;
} slot_rec_t;

static const esp_partition_t *s_part;
static slot_rec_t s_tab[SLOTS];
static size_t s_slot_size;
static size_t s_erased; /* the slot being written: erased up to here */

static void save(void)
{
	nvs_handle_t h;

	if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
	(void)nvs_set_blob(h, KEY, s_tab, sizeof(s_tab));
	(void)nvs_commit(h);
	nvs_close(h);
}

int update_store_init(void)
{
	nvs_handle_t h;
	size_t n = sizeof(s_tab);

	s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, SUBTYPE, "update");
	if (!s_part) {
		ESP_LOGE(TAG, "no `update` partition: flash the partition table (make host-flash)");
		return -ENODEV;
	}
	s_slot_size = (s_part->size / SLOTS) & ~(SECTOR - 1u);
	if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
		if (nvs_get_blob(h, KEY, s_tab, &n) != ESP_OK || n != sizeof(s_tab)) {
			memset(s_tab, 0, sizeof(s_tab));
		}
		nvs_close(h);
	}
	for (int i = 0; i < SLOTS; i++) {
		if (s_tab[i].state == COMPLETE) {
			ESP_LOGI(TAG, "slot %d: file 0x%04x, %u octets", i, s_tab[i].image_id,
			         (unsigned)s_tab[i].length);
		} else {
			s_tab[i].state = EMPTY;
		}
	}
	return 0;
}

int update_store_begin(size_t total, int keep)
{
	int slot = -1;

	if (!s_part) return -ENODEV;
	if (total > s_slot_size) return -EFBIG;
	for (int i = 0; i < SLOTS && slot < 0; i++) {
		if (s_tab[i].state != COMPLETE) slot = i;
	}
	for (int i = 0; i < SLOTS && slot < 0; i++) {
		if (s_tab[i].image_id != keep) slot = i;
	}
	if (slot < 0) return -ENOSPC;
	s_tab[slot] = (slot_rec_t){ .length = (uint32_t)total, .state = WRITING };
	s_erased = 0;
	save();
	return slot;
}

int update_store_write(int slot, size_t off, const uint8_t *d, size_t n)
{
	size_t base = (size_t)slot * s_slot_size;

	if (slot < 0 || slot >= SLOTS || s_tab[slot].state != WRITING ||
	    off + n > s_tab[slot].length) {
		return -EINVAL;
	}
	while (s_erased < off + n) {
		if (esp_partition_erase_range(s_part, base + s_erased, SECTOR) != ESP_OK) return -EIO;
		s_erased += SECTOR;
	}
	return esp_partition_write(s_part, base + off, d, n) == ESP_OK ? 0 : -EIO;
}

int update_store_finish(int slot, size_t total, update_hdr_t *h)
{
	uint8_t buf[256];
	uint16_t crc = 0;
	size_t base = (size_t)slot * s_slot_size;

	if (slot < 0 || slot >= SLOTS || s_tab[slot].state != WRITING || total < UPDATE_HDR_LEN ||
	    esp_partition_read(s_part, base, buf, UPDATE_HDR_LEN) != ESP_OK ||
	    update_hdr_parse(buf, total, h) != 0) {
		return -EINVAL;
	}
	for (size_t off = UPDATE_HDR_LEN; off < total;) {
		size_t n = total - off < sizeof(buf) ? total - off : sizeof(buf);
		if (esp_partition_read(s_part, base + off, buf, n) != ESP_OK) return -EIO;
		crc = update_crc16(crc, buf, n);
		off += n;
	}
	if (crc != h->image_id) return -EBADMSG;
	for (int i = 0; i < SLOTS; i++) {
		if (i != slot && s_tab[i].state == COMPLETE && s_tab[i].image_id == h->image_id) {
			s_tab[i].state = EMPTY; /* the same file again: one copy */
		}
	}
	s_tab[slot].image_id = h->image_id;
	s_tab[slot].state = COMPLETE;
	save();
	return 0;
}

int update_store_read(uint16_t image_id, uint32_t off, uint8_t *buf, size_t n)
{
	for (int i = 0; i < SLOTS; i++) {
		if (s_tab[i].state == COMPLETE && s_tab[i].image_id == image_id) {
			if (off >= s_tab[i].length) return -ERANGE;
			if (n > s_tab[i].length - off) n = s_tab[i].length - off;
			return esp_partition_read(s_part, (size_t)i * s_slot_size + off, buf, n) ==
				       ESP_OK ? (int)n : -EIO;
		}
	}
	return -ENOENT;
}
