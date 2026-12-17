// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_update — see gw_update.h. One read at a time: the stack asks for a
 * piece of the file ahead of the child it serves, up to 1 KB (the node's
 * context, its lock held, ONRP_OTA_READ_MAX), the request goes
 * to the host at once, the answer comes on the link work queue; a host
 * that does not answer within READ_WAIT fails the read (the stack asks
 * again). At 1 Mbaud a read of 1 KB is about 11 ms there and back: about
 * 90 KB/s, more than the transfer slot takes (about 55 KB/s).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/sink.h>
#include <onrp/ota_msg.h>

#include "gw_mac.h"
#include "gw_update.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_update, CONFIG_APP_LOG_LEVEL);

/* What one of the host's slots holds (its partitions_4mb.csv). */
#define FILE_MAX  (448U * 1024U)
#define READ_WAIT K_MSEC(500)

static K_MUTEX_DEFINE(lock);
static struct {
	uint8_t *buf;
	size_t len;
	uint32_t off;
	uint16_t image;
	bool busy;
} rd;
static struct onrp_ota_ctl ctl;
static bool have_ctl;
static uint8_t ctl_seq;
static bool have_seq; /* the host sent its element (also "none") */
static uint32_t rd_t0;
static struct gw_update_stats stats;

void gw_update_stats(struct gw_update_stats *st)
{
	k_mutex_lock(&lock, K_FOREVER);
	*st = stats;
	st->have_ctl = have_ctl;
	st->ctl = ctl;
	st->seq = ctl_seq;
	k_mutex_unlock(&lock);
}

static void finish(int result)
{
	onrp_node_update_read_done(gw_mac_node(), result);
}

static void timeout_fn(struct k_work *w)
{
	bool late;

	ARG_UNUSED(w);
	k_mutex_lock(&lock, K_FOREVER);
	late = rd.busy;
	rd.busy = false;
	stats.timeouts += late;
	k_mutex_unlock(&lock);
	if (late) {
		LOG_WRN("host did not answer the read at %u", (unsigned int)rd.off);
		finish(-ETIMEDOUT);
	}
}

static K_WORK_DELAYABLE_DEFINE(timeout_work, timeout_fn);

static uint32_t capacity(void *ctx)
{
	ARG_UNUSED(ctx);
	return FILE_MAX;
}

static int st_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	ARG_UNUSED(ctx);
	if (!have_ctl) {
		return -ENOENT;
	}
	k_mutex_lock(&lock, K_FOREVER);
	if (rd.busy) {
		k_mutex_unlock(&lock);
		return -EBUSY;
	}
	rd.buf = buf;
	rd.len = MIN(len, (size_t)UINT16_MAX);
	rd.off = off;
	rd.image = ctl.image_id;
	rd.busy = true;
	rd_t0 = k_cycle_get_32();
	k_mutex_unlock(&lock);
	if (link_update_read(rd.image, off, (uint16_t)rd.len) < 0) {
		rd.busy = false;
		return -EIO;
	}
	(void)k_work_reschedule(&timeout_work, READ_WAIT);
	return -EINPROGRESS;
}

/* The sink keeps no file of its own: the host does. */
static int st_write(void *ctx, uint32_t off, const uint8_t *data, size_t len)
{
	ARG_UNUSED(ctx);
	ARG_UNUSED(off);
	ARG_UNUSED(data);
	ARG_UNUSED(len);
	return -ENOTSUP;
}

static int st_erase(void *ctx, uint32_t len)
{
	ARG_UNUSED(ctx);
	ARG_UNUSED(len);
	return -ENOTSUP;
}

static const struct onrp_ota_store store = {
	.capacity = capacity,
	.read = st_read,
	.write = st_write,
	.erase = st_erase,
};

/* `U` 0x02 (link work queue). */
static void on_block(uint16_t image, uint32_t off, uint8_t status, const uint8_t *data,
		     size_t len)
{
	int result;

	k_mutex_lock(&lock, K_FOREVER);
	if (!rd.busy || image != rd.image || off != rd.off) {
		k_mutex_unlock(&lock);
		return; /* an answer that came too late */
	}
	if (status == 0U) {
		result = (int)MIN(len, rd.len);
		memcpy(rd.buf, data, (size_t)result);
	} else {
		result = status == 2U ? -ERANGE : -ENOENT;
	}
	rd.busy = false;
	uint32_t us = k_cyc_to_us_floor32(k_cycle_get_32() - rd_t0);

	stats.reads++;
	stats.octets += result > 0 ? (uint32_t)result : 0U;
	stats.us += us;
	stats.us_max = MAX(stats.us_max, us);
	k_mutex_unlock(&lock);
	(void)k_work_cancel_delayable(&timeout_work);
	finish(result);
}

/* Into the CDD under the number of the host's count and the settings'
 * version (gw_mac_cdd_number(), -5 C.3.2: the next change continues from
 * the one before it); the file it names held — checked by reading it back
 * from the host, then offered to the children. Refused while the MAC is
 * not up: again at its start. */
static void apply(uint8_t seq, const struct onrp_ota_ctl *c, const char *when)
{
	struct onrp_node *node = gw_mac_node();
	uint8_t num = gw_mac_cdd_number(seq);
	int err;

	(void)onrp_node_cdd_seq_set(node, num == 1U ? 255U : (uint8_t)(num - 1U));
	err = onrp_sink_update_control(node, c); /* and the file it names held */
	LOG_INF("update control %s: process %u, file 0x%04x, %u octets, action %u (CDD %u)%s",
		when, c->process_id, c->image_id, (unsigned int)c->image_len, c->action, seq,
		err == -EINVAL ? ", MAC not up: at its start" : err ? ", file not held" : "");
}

/* `U` 0x03 (link work queue): the host's control element and number. */
static void on_control(uint8_t seq, const uint8_t *elem, size_t n)
{
	struct onrp_ota_ctl c = {0};
	size_t used;

	if (n == 0U && seq == 0U) {
		return; /* the host never had one: no CDD */
	}
	if (n != 0U && onrp_ota_ctl_decode(elem, n, &c, &used) < 0) {
		LOG_WRN("control element from the host does not decode");
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	ctl = c;
	ctl_seq = seq;
	have_seq = true;
	have_ctl = c.action != 0U; /* st_read() reads the host's file */
	k_mutex_unlock(&lock);
	apply(seq, &c, "from the host");
}

uint8_t gw_update_host_seq(void)
{
	uint8_t seq;

	k_mutex_lock(&lock, K_FOREVER);
	seq = have_seq ? ctl_seq : 0U;
	k_mutex_unlock(&lock);
	return seq;
}

void gw_update_started(void)
{
	struct onrp_ota_ctl c;
	uint8_t seq;
	bool have;

	k_mutex_lock(&lock, K_FOREVER);
	c = ctl;
	seq = ctl_seq;
	have = have_seq;
	k_mutex_unlock(&lock);
	/* The host sends its element when the link comes up, mostly before
	 * `!F`; the sink's Long RD ID from it starts a new CDD (node.c). */
	if (have) {
		apply(seq, &c, "at the MAC's start");
	}
}

const struct onrp_ota_store *gw_update_init(void)
{
	link_update_handlers_set(on_block, on_control);
	return &store;
}
