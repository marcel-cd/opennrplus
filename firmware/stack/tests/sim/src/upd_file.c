// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The update tests' file and stores (upd_file.h). */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/ota_msg.h>
#include <onrp/node_adv.h>

#include "scenario.h"
#include "upd_file.h"

const uint8_t upd_vendor_a[16] = {0x6f, 0x6e, 0x72, 0x70, 0x2d, 0x74, 0x65, 0x73,
				  0x74, 0x2d, 0x41, 0x00, 0x11, 0x22, 0x33, 0x44};
const uint8_t upd_vendor_b[16] = {0x6f, 0x6e, 0x72, 0x70, 0x2d, 0x74, 0x65, 0x73,
				  0x74, 0x2d, 0x42, 0x00, 0x55, 0x66, 0x77, 0x88};

static uint8_t mem[MESH_MAX][UPD_STORE_CAP];
static struct onrp_sim_store store[ARRAY_SIZE(mem)];
static struct onrp_node *gw_dev;

uint32_t upd_file_make(uint8_t *buf, uint32_t cap, const uint8_t vendor[16], uint8_t model,
		       uint32_t payload, uint32_t seed, uint16_t *image)
{
	struct onrp_ota_file_hdr h = {.vendor_type = ONRP_OTA_VENDOR_UUID};
	const struct onrp_ota_clear_hdr c = {.format = ONRP_OTA_CLEAR_FORMAT, .hw_model = model,
					     .major = 0, .minor = 2, .revision = 0, .build = 7,
					     .image_len = payload};
	uint32_t hl = ONRP_OTA_FILE_HDR_UUID, len = ONRP_OTA_CLEAR_LEN + payload;
	uint32_t x = seed | 1U;

	zassert_true(hl + len <= cap);
	(void)onrp_ota_clear_hdr_encode(&c, &buf[hl], cap - hl);
	for (uint32_t i = 0; i < payload; i++) {
		x = x * 1664525U + 1013904223U; /* random enough for an encrypted image */
		buf[hl + ONRP_OTA_CLEAR_LEN + i] = (uint8_t)(x >> 24);
	}
	h.length = len;
	h.image = onrp_ota_crc16(0, &buf[hl], len); /* 4.2: CRC of the image file */
	memcpy(h.vendor, vendor, 16);
	zassert_equal(onrp_ota_file_hdr_encode(&h, buf, cap), (int)hl);
	*image = h.image;
	return hl + len;
}

static void gw_done(void *user, int result)
{
	(void)user;
	onrp_node_update_read_done(gw_dev, result);
}

void upd_stores(struct mesh *m, bool gw_async)
{
	zassert_true(m->n <= (int)ARRAY_SIZE(mem));
	for (int i = 0; i < m->n; i++) {
		onrp_sim_store_init(&store[i], mem[i], UPD_STORE_CAP);
		if (m->node[i].kind == MESH_GW && gw_async) {
			/* The host link: a read's frames at 1 Mbaud (10 µs an
			 * octet), the host's flash and turn about 1.5 ms. */
			zassert_ok(onrp_sim_store_latency(m->w, &store[i], 1500U, 10000U));
			store[i].done = gw_done;
			gw_dev = &m->node[i].dev;
		} else if (m->node[i].kind != MESH_GW) {
			/* A node's: three blocks buffered, written at 200 KB/s
			 * (node_upd_store.c, its flash erased ahead). */
			onrp_sim_store_write_rate(m->w, &store[i], 3U * 640U, 200000U);
		}
		zassert_ok(onrp_node_update_store(&m->node[i].dev, onrp_sim_store_ops(&store[i])));
	}
}

struct onrp_sim_store *upd_store(int i)
{
	return &store[i];
}

void upd_finish(void)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(store); i++) {
		if (store[i].w == NULL) { /* else it ends by itself */
			(void)onrp_sim_store_finish(&store[i]);
		}
	}
}

void upd_run(struct onrp_sim *w, uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 10U) {
		onrp_sim_run_for(w, MS(10));
		upd_finish();
	}
}
