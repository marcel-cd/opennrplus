// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity (<onrp/ota.h>, TS 103 874-4 V2.1.1 5.2 - 5.4): a parent
 * and a child wired directly, the time in our hands. Action 3 takes the
 * file into use when the process delay ran out after it was complete
 * (5.4); "general error" from the parent drops what the child has and
 * keeps it from a Start Transfer to that parent for 300 s (5.3). A child
 * that runs the file's version already does not take it again: a leaf
 * leaves, a router keeps it only to pass on (impl.); so does a child of
 * another product, and its status says whose the file is once the
 * header is in. A block lost once: the ones after it kept ahead, the
 * file completes all the same.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/ota.h>

#define FT_ID 0x100U
#define PT_ID 0x200U
#define CAP   4096U

static struct onrp_ota ft, pt;
static uint8_t mem[2][CAP];
static uint8_t file[CAP];
static uint32_t total;
static uint64_t now;
static int takes, starts, skips;
static struct onrp_ota_evt seen; /* the child's last event */
static uint32_t lose_from = UINT32_MAX; /* the first Block Transfer from here on lost */
static uint32_t lost = UINT32_MAX;      /* ... its offset */
static struct {
	bool to_pt;
	uint8_t msg[ONRP_OTA_MSG_MAX_HDR + ONRP_OTA_BUF];
	size_t len;
} box[32];
static int n_box;

static uint32_t cap_of(void *ctx)
{
	return CAP;
}

static int rd(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	memcpy(buf, &((uint8_t *)ctx)[off], len);
	return (int)len;
}

static int wr(void *ctx, uint32_t off, const uint8_t *data, size_t len)
{
	memcpy(&((uint8_t *)ctx)[off], data, len);
	return 0;
}

static int er(void *ctx, uint32_t len)
{
	memset(ctx, 0xFF, CAP);
	return 0;
}

static int send(void *ctx, uint32_t peer, const uint8_t *msg, size_t len)
{
	box[n_box].to_pt = peer == PT_ID;
	memcpy(box[n_box].msg, msg, len);
	box[n_box].len = len;
	n_box++;
	return 1;
}

static size_t room(void *ctx, uint32_t peer)
{
	return 100; /* blocks of 91 octets */
}

static int kids(void *ctx, uint32_t *ids, int max)
{
	if (ctx != &ft) {
		return -ENODEV;
	}
	if (ids != NULL && max > 0) {
		ids[0] = PT_ID;
	}
	return 1;
}

static void event(void *ctx, const struct onrp_ota_evt *e)
{
	takes += ctx == &pt && e->type == ONRP_OTA_EVT_TAKE;
	starts += ctx == &pt && e->type == ONRP_OTA_EVT_STARTED;
	skips += ctx == &pt && e->type == ONRP_OTA_EVT_SKIPPED;
	seen = ctx == &pt ? *e : seen;
}

static uint32_t rnd(void *ctx)
{
	return 0; /* no random delay */
}

/* n rounds: both poll, the mailbox handed on. */
static void flow(int n)
{
	for (int r = 0; r < n; r++) {
		int k;

		onrp_ota_poll(&ft, now);
		onrp_ota_poll(&pt, now);
		k = n_box;
		n_box = 0;
		for (int i = 0; i < k; i++) {
			struct onrp_ota_msg m;

			if (box[i].to_pt && onrp_ota_msg_decode(box[i].msg, box[i].len, &m) == 0 &&
			    m.id == ONRP_OTA_MSG_BLOCK && m.offset >= lose_from) {
				lost = m.offset;
				lose_from = UINT32_MAX;
				continue;
			}
			onrp_ota_rx(box[i].to_pt ? &pt : &ft, box[i].to_pt ? FT_ID : PT_ID,
				    !box[i].to_pt, box[i].msg, box[i].len, now);
		}
		now += 10;
	}
}

/* The child's own configuration: pt_cfg, else the parent's. */
static void setup(const struct onrp_ota_ctl *ctl, const struct onrp_ota_cfg *pt_cfg)
{
	static const uint8_t vendor[16] = {1, 2, 3};
	const struct onrp_ota_cfg cfg = {.hw_model = 65, .vendor = {1, 2, 3}};
	struct onrp_ota_file_hdr h = {.vendor_type = ONRP_OTA_VENDOR_UUID};
	const struct onrp_ota_clear_hdr c = {.format = 1, .hw_model = 65, .image_len = 1000};
	const struct onrp_ota_port p = {.send = send, .room = room, .children = kids,
					.event = event, .random = rnd};
	struct onrp_ota_port q = p;
	struct onrp_ota_store s = {.capacity = cap_of, .read = rd, .write = wr, .erase = er};

	(void)onrp_ota_clear_hdr_encode(&c, &file[24], sizeof(file) - 24);
	for (int i = 0; i < 1000; i++) {
		file[24 + 58 + i] = (uint8_t)(i * 7);
	}
	h.length = 58 + 1000;
	h.image = onrp_ota_crc16(0, &file[24], h.length);
	memcpy(h.vendor, vendor, 16);
	(void)onrp_ota_file_hdr_encode(&h, file, sizeof(file));
	total = 24 + h.length;
	now = 1000;
	n_box = takes = starts = skips = 0;
	q.ctx = &ft;
	onrp_ota_init(&ft, &cfg, &q);
	q.ctx = &pt;
	onrp_ota_init(&pt, pt_cfg != NULL ? pt_cfg : &cfg, &q);
	s.ctx = mem[0];
	onrp_ota_store_set(&ft, &s);
	s.ctx = mem[1];
	onrp_ota_store_set(&pt, &s);
	memcpy(mem[0], file, total);
	zassert_ok(onrp_ota_hold(&ft, total, now));
	onrp_ota_parent(&pt, FT_ID, now);
	struct onrp_ota_ctl k = *ctl;

	k.image_id = h.image;
	k.image_len = h.length;
	onrp_ota_control(&ft, &k, now);
	onrp_ota_control(&pt, &k, now);
}

ZTEST(ota_entity, test_no_take_after_a_delay)
{
	/* Action 3, "after process delay" (1 minute), as another sink may
	 * send it: the file is fetched and never taken into use (rule O1). */
	static const uint8_t item[] = {1, 0, 0, 0, 0, 0, 0, 3, 0x41, 0};
	struct onrp_ota_status st;
	struct onrp_ota_ctl ctl;
	size_t used;

	zassert_ok(onrp_ota_ctl_decode(item, sizeof(item), &ctl, &used));
	setup(&ctl, NULL);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete);
	zassert_true(st.for_this_device);
	zassert_mem_equal(mem[1], file, total);
	zassert_equal(takes, 0);
	now += 2U * 60000U;
	onrp_ota_poll(&pt, now);
	zassert_equal(takes, 0, "no delay runs");
}

ZTEST(ota_entity, test_general_error_bans)
{
	const struct onrp_ota_ctl ctl = {.process_id = 2, .action = ONRP_OTA_ACTION_DISTRIBUTE};
	const struct onrp_ota_msg fail = {.id = ONRP_OTA_MSG_FAILURE, .process = 2,
					  .cause = ONRP_OTA_CAUSE_GENERAL};
	uint8_t b[16];
	int len;

	setup(&ctl, NULL);
	flow(3); /* offered, started, a few blocks */
	zassert_equal(starts, 1);
	n_box = 0;
	len = onrp_ota_msg_encode(&fail, b, sizeof(b));
	onrp_ota_rx(&pt, FT_ID, false, b, (size_t)len, now);
	zassert_equal(pt.pull.got, 0, "5.3: what it had is dropped");
	now += 299000;
	onrp_ota_poll(&pt, now);
	zassert_equal(n_box, 0, "no Start Transfer to it within 300 s");
	now += 2000;
	onrp_ota_poll(&pt, now);
	zassert_equal(n_box, 1);
	zassert_equal(box[0].msg[0], ONRP_OTA_MSG_START);
}

/* The file's version is 0.0.0+0 (setup()): the child runs it. */
ZTEST(ota_entity, test_runs_it_already)
{
	struct onrp_ota_status st;
	const struct onrp_ota_ctl ctl = {.process_id = 3, .action = ONRP_OTA_ACTION_USE};
	struct onrp_ota_cfg c = {.hw_model = 65, .vendor = {1, 2, 3}, .has_runs = true};

	/* A leaf: out after the first block, nothing taken into use. */
	setup(&ctl, &c);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_equal(skips, 1, "it leaves");
	zassert_false(st.complete);
	zassert_equal(takes, 0, "not taken again");

	/* A router: kept to pass on, as another device's, not taken. */
	c.can_route = true;
	setup(&ctl, &c);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete);
	zassert_false(st.for_this_device);
	zassert_equal(takes, 0, "not taken again");

	/* Another version: its own, taken into use. */
	c.runs.build = 1;
	setup(&ctl, &c);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete && st.for_this_device);
	zassert_equal(takes, 1);
}

/* Another product's file on the same hardware model (another vendor UUID). */
ZTEST(ota_entity, test_another_product)
{
	struct onrp_ota_status st;
	const struct onrp_ota_ctl ctl = {.process_id = 5, .action = ONRP_OTA_ACTION_USE};
	struct onrp_ota_cfg c = {.hw_model = 65, .vendor = {9}, .can_route = true};

	/* A router: not known before the first block, then not its own. */
	setup(&ctl, &c);
	onrp_ota_status(&pt, &st);
	zassert_false(st.header_read || st.for_this_device);
	flow(3);
	onrp_ota_status(&pt, &st);
	zassert_true(st.header_read && !st.complete, "known after the first block");
	zassert_false(st.for_this_device);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete && st.header_read && !st.for_this_device);
	zassert_true(seen.type == ONRP_OTA_EVT_COMPLETE && seen.header_read);
	zassert_equal(takes, 0, "kept to pass on");

	/* A leaf: out, and the event says the header decided it. */
	c.can_route = false;
	setup(&ctl, &c);
	flow(200);
	zassert_equal(skips, 1);
	zassert_true(seen.type == ONRP_OTA_EVT_SKIPPED && seen.header_read);
	zassert_false(seen.for_this_device);
}

/* The bench of 2026-12-10: a DK whose block came after the next ones —
 * the run kept ahead begins where that block ends — stayed at its offset
 * for hours: it asked for nothing more (it had the rest), its parent sent
 * the First Block every 30 s and nothing else. */
ZTEST(ota_entity, test_block_lost_once)
{
	struct onrp_ota_status st;
	const struct onrp_ota_ctl ctl = {.process_id = 4, .action = ONRP_OTA_ACTION_DISTRIBUTE};

	setup(&ctl, NULL);
	lose_from = 200U; /* blocks of 91 octets: one of the first few */
	lost = UINT32_MAX;
	flow(400);
	onrp_ota_status(&pt, &st);
	zassert_not_equal(lost, UINT32_MAX, "a block was lost");
	zassert_true(st.complete, "the file there (at %u of %u)", pt.pull.got, total);
	zassert_mem_equal(mem[1], file, total);
}

ZTEST_SUITE(ota_entity, NULL, NULL, NULL, NULL, NULL);
