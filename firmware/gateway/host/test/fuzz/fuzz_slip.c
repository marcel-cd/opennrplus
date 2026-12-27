// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The host link with random input: every octet the radio's line can
 * bring — noise, half frames, frames with a good CRC and any content —
 * through the firmware's own files: the frame layer
 * (modules/slip_bridge/), the handlers of the radio's frames (the nodes'
 * messages mesh_relay.c, mesh_update.c, mesh_result.c, mesh_peer.c; a
 * pledge's messages join_frames.c, join_inbox.c with the join library's
 * door; the update file's blocks update_link.c). What they hand on is
 * checked in slip_world.c. Then an honest radio must still get through.
 *
 * The input: octets as they are, or — after a first octet 0xC1 — frames
 * (length 2, content): each gets its CRC and its SLIP form here, so that
 * the content reaches the handlers.
 *
 * The files are started once and keep what they hold, so every input
 * leaves them as it found them (tidy()) and begins at the same place of
 * the clock (w_begin()): an input runs alone as it ran in a series. What
 * cannot be put back from outside are counters, the app messages kept
 * for the setup page and the number mesh_result.c gives the next message
 * (see result_number()); no check here reads the first two. */

#include <stdlib.h>
#include <string.h>

#include "bus/events.h"
#include "fuzz_common.h"
#include "modules/app_msgs/app_msgs.h"
#include "modules/join_server/join_priv.h"
#include "modules/mesh_relay/mesh_peer.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/slip_bridge/slip_priv.h"
#include "modules/update/update_priv.h"
#include "slip_world.h"

static struct slip_decoder dec;
static uint8_t wire[2U * SLIP_RX_FRAME_MAX + 8U];
static size_t wire_len;
/* What the handler of the tag 'Z' got: this harness's own. */
static uint8_t got[SLIP_RX_FRAME_MAX];
static size_t got_len;
static unsigned int got_n;

static void on_z(const uint8_t *payload, size_t len, void *user)
{
	FUZZ_CHECK(len < sizeof(got));
	memcpy(got, payload, len);
	got_len = len;
	got_n++;
}

static void on_diag(uint32_t seq, const uint8_t *report, size_t len)
{
	FUZZ_CHECK(report >= w_frame + 6 && report + len == w_frame + w_frame_len);
}

static void on_settings(uint8_t index, uint8_t total, const uint8_t *part, size_t len)
{
	FUZZ_CHECK(index < total && part + len == w_frame + w_frame_len);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	slip_test_init();
	FUZZ_CHECK(app_msgs_init() == ESP_OK && join_inbox_init() == ESP_OK);
	FUZZ_CHECK(mesh_relay_init() == ESP_OK && join_frames_init() == ESP_OK);
	mesh_result_init();
	update_link_init();
	slip_bridge_on_diag(on_diag);
	slip_bridge_on_settings(on_settings);
	FUZZ_CHECK(slip_bridge_register_app_handler('Z', on_z, NULL) == ESP_OK);
	FUZZ_CHECK(slip_bridge_register_app_handler('!', on_z, NULL) != ESP_OK);
	return 0;
}

static esp_err_t to_wire(const uint8_t *buf, size_t len)
{
	FUZZ_CHECK(len > 0U && len <= 128U && wire_len + len <= sizeof(wire));
	memcpy(&wire[wire_len], buf, len);
	wire_len += len;
	return ESP_OK;
}

/* Octets from the line into the decoder, with what must hold after each. */
static void line(const uint8_t *p, size_t n)
{
	slip_airtime_profile_t was[SLIP_AIRTIME_MAX], now[SLIP_AIRTIME_MAX];
	uint32_t gen_was, gen_now;
	unsigned int count = slip_bridge_airtime(was, &gen_was);

	for (size_t i = 0; i < n; i++) {
		w_now_us += 1000;
		slip_decoder_push(&dec, p[i]);
		FUZZ_CHECK(dec.len <= sizeof(dec.buf));
	}
	/* The radio's texts end inside their room; a report of its airtime
	 * profiles that was not taken left the last one as it was. */
	FUZZ_CHECK(memchr(slip_radio.radio_fw, '\0', sizeof(slip_radio.radio_fw)) != NULL);
	FUZZ_CHECK(memchr(slip_radio.modem_fw, '\0', sizeof(slip_radio.modem_fw)) != NULL);
	if (slip_bridge_airtime(now, &gen_now) == count && gen_now == gen_was) {
		FUZZ_CHECK(memcmp(was, now, sizeof(was)) == 0);
	}
	FUZZ_CHECK(slip_bridge_airtime(NULL, NULL) <= SLIP_AIRTIME_MAX);
	for (unsigned int k = 0; k < SLIP_AIRTIME_MAX; k++) {
		FUZZ_CHECK(memchr(now[k].name, '\0', sizeof(now[k].name)) != NULL &&
			   memchr(now[k].label, '\0', sizeof(now[k].label)) != NULL);
	}
}

/* A frame as an honest radio sends it. */
static void frame(const uint8_t *content, size_t len)
{
	wire_len = 0;
	FUZZ_CHECK(slip_encode(content, len, to_wire) == ESP_OK);
	w_frame_len = len;
	line(wire, wire_len);
}

/* After whatever came: a heartbeat, the result of the message that waits
 * for one and a frame for 'Z' arrive as sent. */
static void honest(const uint8_t *data, size_t size, uint16_t ref)
{
	uint8_t hb[19] = {'!', 'H', 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 2};
	uint8_t r[4] = {'R', (uint8_t)ref, (uint8_t)(ref >> 8), 1};
	uint8_t z[1U + 600U] = {'Z'};
	size_t n = size < 600U ? size : 600U;
	unsigned int armed, before;
	slip_bridge_link_info_t info;

	line((const uint8_t *)"\xC0", 1); /* the frame before ends */
	armed = w_armed;
	before = got_n;
	frame(hb, sizeof(hb));
	FUZZ_CHECK(w_armed == armed + 1U && slip_radio.hb_seen);
	FUZZ_CHECK(slip_radio.hb_uptime_s == 0x04030201U && slip_radio.hb_children == 0x100FU);
	/* Its result, twice: the cloud is told once, by this frame or by one
	 * of the input's with the same number. */
	frame(r, sizeof(r));
	frame(r, sizeof(r));
	FUZZ_CHECK(w_told == 1U);
	memcpy(&z[1], data, n);
	frame(z, n + 1U);
	FUZZ_CHECK(got_n == before + 1U && got_len == n && memcmp(got, data, n) == 0);
	slip_bridge_link_info(&info);
	FUZZ_CHECK(info.link_alive && info.radio_state == 2U && info.bad_len <= SLIP_RX_FRAME_MAX);
}

/* mesh_result.c numbers the messages that wait for a result on and on, 1
 * after a start. An `R` frame of the input names its message from 1 too:
 * it gets the number the waiting one has in this run, so that it finds it
 * (or not) alone as in a series. */
static void result_number(uint8_t *content, size_t n, uint16_t ref)
{
	if (n >= 3U && content[0] == 'R') {
		uint16_t num = (uint16_t)((content[1] | (unsigned int)content[2] << 8) + ref - 1U);

		content[1] = (uint8_t)num;
		content[2] = (uint8_t)(num >> 8);
	}
}

/* The files as the next input must find them: the messages between nodes
 * that were held go to the cloud (the broker is back), and one more goes
 * there at once, so none is held; the radio's airtime profiles are none. */
static void tidy(void)
{
	static const uint8_t msg[] = {'N', 1, 1, 0, 0, 5, 2, 0, 0, 0x74, 0x1c, 1, 7, 0, 2, 0xfa, 0, 0, 0,
				      0x60, 0xea, 0, 0, 'h', 'i'};
	static const uint8_t none[] = {'!', 'A', 0};
	unsigned int before;

	w_broker_stays = true;
	w_bus(BROKER_EVENT_CONNECTED);
	before = w_published;
	frame(msg, sizeof(msg));
	FUZZ_CHECK(w_published == before + 1U);
	frame(none, sizeof(none));
	FUZZ_CHECK(slip_bridge_airtime(NULL, NULL) == 0U);
	w_broker_stays = false;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const uint8_t node[8] = {0x02, 0, 0, 0, 0, 0, 0, 0x09};
	struct fuzz_in in = {data, size};
	item_t *it = malloc(sizeof(*it));
	uint16_t ref = mesh_result_expect(node, 77); /* a message to a node waits for its result */

	FUZZ_CHECK(it != NULL && ref != 0U);
	w_told = 0;
	/* As after a start, as far as the files let go of what they keep. */
	slip_decoder_reset(&dec);
	memset(&slip_radio, 0, sizeof(slip_radio));
	memset(&slip_bad, 0, sizeof(slip_bad));
	atomic_store(&slip_link_alive, false);
	atomic_store(&slip_rx_synced, false);
	w_begin();
	w_frame = dec.buf;
	w_frame_len = sizeof(dec.buf);
	if (size > 0U && data[0] == 0xC1U) {
		(void)fuzz_u8(&in);
		while (in.left > 0U) {
			uint8_t content[SLIP_FRAME_MAX];
			size_t n = fuzz_bytes(&in, content, fuzz_u16(&in) % (sizeof(content) + 1U));

			if (n > 0U) {
				result_number(content, n, ref);
				frame(content, n);
			}
		}
	} else {
		line(data, size);
	}
	w_frame_len = sizeof(dec.buf);
	honest(data, size, ref);
	/* What the pledges' messages left for the join task fits its room. */
	while (join_inbox_get(it)) {
		FUZZ_CHECK(it->len > 0U && it->len <= sizeof(it->data));
	}
	free(it);
	tidy();
	return 0;
}
