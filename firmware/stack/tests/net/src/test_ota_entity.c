// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity (<onrp/ota.h>, TS 103 874-4 V2.1.1 5.2 - 5.4): a parent
 * and a child wired directly, the time in our hands. Action 3 takes the
 * file into use when the process delay ran out after it was complete
 * (5.4); "general error" from the parent drops what the child has and
 * keeps it from a Start Transfer to that parent for 300 s (5.3). A child
 * that runs the file's version already does not take it again: a leaf
 * leaves, a router keeps it only to pass on (impl.). A block lost once:
 * the ones after it kept ahead, the file completes all the same.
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

	k.image = h.image;
	k.length = h.length;
	onrp_ota_control(&ft, &k, now);
	onrp_ota_control(&pt, &k, now);
}

ZTEST(ota_entity, test_take_after_delay)
{
	struct onrp_ota_status st;
	const struct onrp_ota_ctl ctl = {.process = 1, .action = ONRP_OTA_ACTION_USE_DELAY,
					 .delay_unit = ONRP_OTA_UNIT_MINUTES, .delay = 1};

	setup(&ctl, NULL);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete);
	zassert_true(st.mine);
	zassert_mem_equal(mem[1], file, total);
	zassert_equal(takes, 0, "not before the delay");
	/* The delay (1 minute) runs from when the file was there. */
	uint64_t due = onrp_ota_due_ms(&pt);

	zassert_true(due >= 1000U + 60000U && due <= now + 60000U, "due %llu",
		     (unsigned long long)due);
	now = due - 1000U;
	onrp_ota_poll(&pt, now);
	zassert_equal(takes, 0);
	now = due;
	onrp_ota_poll(&pt, now);
	zassert_equal(takes, 1, "5.4: after the process delay");
	onrp_ota_poll(&pt, now + 1000);
	zassert_equal(takes, 1, "once");
}

ZTEST(ota_entity, test_general_error_bans)
{
	const struct onrp_ota_ctl ctl = {.process = 2, .action = ONRP_OTA_ACTION_DISTRIBUTE};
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
	const struct onrp_ota_ctl ctl = {.process = 3, .action = ONRP_OTA_ACTION_USE};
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
	zassert_false(st.mine);
	zassert_equal(takes, 0, "not taken again");

	/* Another version: its own, taken into use. */
	c.runs.build = 1;
	setup(&ctl, &c);
	flow(200);
	onrp_ota_status(&pt, &st);
	zassert_true(st.complete && st.mine);
	zassert_equal(takes, 1);
}

/* The bench of 2026-12-10: a DK whose block came after the next ones —
 * the run kept ahead begins where that block ends — stayed at its offset
 * for hours: it asked for nothing more (it had the rest), its parent sent
 * the First Block every 30 s and nothing else. */
ZTEST(ota_entity, test_block_lost_once)
{
	struct onrp_ota_status st;
	const struct onrp_ota_ctl ctl = {.process = 4, .action = ONRP_OTA_ACTION_DISTRIBUTE};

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
