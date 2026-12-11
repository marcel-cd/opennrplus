// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update file's store (struct onrp_ota_store; doc/stack/update.org,
 * "The store"): one file from offset 0, in a range of the external flash
 * — the device of the devicetree alias onrp-update-flash, from
 * CONFIG_ONRP_NODE_UPDATE_STORE_OFFSET, CONFIG_ONRP_NODE_UPDATE_STORE_SIZE
 * octets (at least 1 MB: TS 103 874-4 4.1.3).
 *
 * The entity calls in the node's context — the radio's event thread —
 * with the node's lock held, a block in every frame (plan 7.1c): nothing
 * there waits for the flash (a 4 KB erase holds it about 50 ms, the
 * Thingy:91 X's flash longer; the bench lost a router so). The flash
 * work runs on the update's queue (impl.):
 *
 *  - erase: the new file's length noted; its range is erased ahead from
 *    0 on, 64 KB at a time where aligned (else 4 KB).
 *  - write: copied into one of CHUNKS buffers, programmed once its range
 *    is erased (each octet once after the erase); none free: -EBUSY —
 *    the entity takes the block as not received and asks again, and asks
 *    for no more than room() says.
 *  - read: done on the queue after what waits to be written, then
 *    onrp_node_update_read_done() (-EINPROGRESS). Taking the file into
 *    use reads at once (node_upd_src, the update's own thread).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "node_upd_priv.h"
#include <onrp/node_adv.h>

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define STORE_NODE DT_ALIAS(onrp_update_flash)

#if !DT_NODE_HAS_STATUS_OKAY(STORE_NODE)
#error "CONFIG_ONRP_NODE_UPDATE: the board's devicetree needs the alias onrp-update-flash, an enabled flash (the app's board overlay)"
#endif

#define OFF    CONFIG_ONRP_NODE_UPDATE_STORE_OFFSET
#define SIZE   CONFIG_ONRP_NODE_UPDATE_STORE_SIZE
#define SECTOR 4096U  /* the smallest erase of a JEDEC SPI NOR flash (impl.) */
#define BLOCK  65536U /* its largest (64 KB block erase) */
#define CHUNKS 3U     /* blocks waiting to be written (the child asks for no more) */
#define CHUNK  640U   /* the longest block of the update's transfer TBs */

BUILD_ASSERT(OFF % SECTOR == 0 && SIZE % SECTOR == 0,
	     "the update's store must be aligned to the flash's 4 KB sectors");

static const struct device *const dev = DEVICE_DT_GET(STORE_NODE);
static K_MUTEX_DEFINE(lock); /* the tables below; never held over a flash call */
static uint32_t erased;      /* [0, erased) erased since the file's erase */
static uint32_t target;      /* ... erased ahead up to here (the file) */
static struct {
	bool used, busy;     /* busy: being written */
	uint16_t len;
	uint32_t off;
	uint8_t data[CHUNK];
} chunk[CHUNKS];
static struct {
	bool pending;
	uint32_t off;
	uint8_t *buf;
	size_t len;
} rd;

static void work_fn(struct k_work *w);
static K_WORK_DEFINE(work, work_fn);

static bool inside(uint32_t off, size_t len)
{
	return off <= SIZE && len <= SIZE - off;
}

static void kick(void)
{
	(void)k_work_submit_to_queue(node_upd_wq(), &work);
}

/* One erase step from `erased` on (update queue). */
static int erase_step(void)
{
	uint32_t at, n;
	int err;

	k_mutex_lock(&lock, K_FOREVER);
	at = erased;
	n = (OFF + at) % BLOCK == 0U && at + BLOCK <= SIZE ? BLOCK : SECTOR;
	k_mutex_unlock(&lock);
	err = flash_erase(dev, OFF + at, n);
	k_mutex_lock(&lock, K_FOREVER);
	if (err == 0 && erased == at) {
		erased = at + n; /* unless a new file began meanwhile */
	}
	k_mutex_unlock(&lock);
	return err;
}

/* The next chunk to write, its range erased first; false: none. */
static bool write_one(void)
{
	int i = -1;
	int err = 0;

	k_mutex_lock(&lock, K_FOREVER);
	for (unsigned int k = 0; k < CHUNKS; k++) {
		if (chunk[k].used && !chunk[k].busy && (i < 0 || chunk[k].off < chunk[i].off)) {
			i = (int)k;
		}
	}
	if (i >= 0) {
		chunk[i].busy = true;
	}
	k_mutex_unlock(&lock);
	if (i < 0) {
		return false;
	}
	while (err == 0 && erased < chunk[i].off + chunk[i].len) {
		err = erase_step();
	}
	err = err != 0 ? err : flash_write(dev, OFF + chunk[i].off, chunk[i].data, chunk[i].len);
	if (err != 0) {
		/* Not written: the file's check finds it (its image ID). */
		LOG_WRN("update: store write at %u failed (%d)", (unsigned int)chunk[i].off, err);
	}
	k_mutex_lock(&lock, K_FOREVER);
	chunk[i].used = chunk[i].busy = false;
	k_mutex_unlock(&lock);
	return true;
}

static void work_fn(struct k_work *w)
{
	ARG_UNUSED(w);
	while (write_one()) {
	}
	if (rd.pending) {
		int err = flash_read(dev, OFF + rd.off, rd.buf, rd.len);

		rd.pending = false;
		onrp_node_update_read_done(node_upd_node(), err != 0 ? err : (int)rd.len);
	}
	/* Erase ahead, a step at a time: a block that came meanwhile first. */
	if (erased < target && erase_step() == 0) {
		kick();
	}
}

static uint32_t st_capacity(void *ctx)
{
	ARG_UNUSED(ctx);
	return SIZE;
}

static int st_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	ARG_UNUSED(ctx);
	if (!inside(off, len) || rd.pending) {
		return -EINVAL;
	}
	rd.off = off;
	rd.buf = buf;
	rd.len = len;
	rd.pending = true;
	kick();
	return -EINPROGRESS; /* onrp_node_update_read_done() from the queue */
}

static int st_write(void *ctx, uint32_t off, const uint8_t *data, size_t len)
{
	unsigned int need = (unsigned int)DIV_ROUND_UP(len, CHUNK), free = 0;

	ARG_UNUSED(ctx);
	if (!inside(off, len) || !device_is_ready(dev)) {
		return -EINVAL;
	}
	k_mutex_lock(&lock, K_FOREVER);
	for (unsigned int k = 0; k < CHUNKS; k++) {
		free += !chunk[k].used;
	}
	for (unsigned int k = 0; free >= need && k < CHUNKS && len != 0U; k++) {
		size_t n = MIN(len, (size_t)CHUNK);

		if (chunk[k].used) {
			continue;
		}
		chunk[k].used = true;
		chunk[k].off = off;
		chunk[k].len = (uint16_t)n;
		memcpy(chunk[k].data, data, n);
		off += n;
		data += n;
		len -= n;
	}
	k_mutex_unlock(&lock);
	if (free < need) {
		return -EBUSY; /* asked for again (the entity) */
	}
	kick();
	return 0;
}

static int st_erase(void *ctx, uint32_t len)
{
	ARG_UNUSED(ctx);
	if (len > SIZE) {
		return -ENOSPC;
	}
	k_mutex_lock(&lock, K_FOREVER);
	erased = 0; /* the old file goes as the new one is written */
	target = ROUND_UP(len, SECTOR);
	k_mutex_unlock(&lock);
	kick();
	return 0;
}

static uint32_t st_room(void *ctx)
{
	uint32_t n = 0;

	ARG_UNUSED(ctx);
	k_mutex_lock(&lock, K_FOREVER);
	for (unsigned int k = 0; k < CHUNKS; k++) {
		n += chunk[k].used ? 0U : CHUNK;
	}
	k_mutex_unlock(&lock);
	return n;
}

static const struct onrp_ota_store store = {
	.capacity = st_capacity,
	.read = st_read,
	.write = st_write,
	.erase = st_erase,
	.room = st_room,
};

/* Taking it into use (the update's queue): at once, what waits written. */
static int src_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	int err;

	ARG_UNUSED(ctx);
	if (!inside(off, len)) {
		return -EINVAL;
	}
	while (write_one()) {
	}
	err = flash_read(dev, OFF + off, buf, len);
	return err != 0 ? err : (int)len;
}

const struct upd_src node_upd_src = {.read = src_read};

const struct onrp_ota_store *node_upd_store(void)
{
	return &store;
}
