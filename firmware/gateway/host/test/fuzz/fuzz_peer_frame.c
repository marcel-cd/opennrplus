// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/mesh_relay/peer_frame.c with random input: the radio's frames
 * for messages between nodes under different gateways (`N`, `T`, `W`).
 * The input: for how long the frame was held (4, ms), then the frame. */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/mesh_relay/peer_frame.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	uint32_t held = fuzz_u32(&in);
	uint8_t *frame = fuzz_copy(in.p, in.left);
	size_t len = in.left;
	struct peer_frame f;
	uint8_t made[PEER_MSG_HDR];
	uint32_t left = peer_frame_left(frame, len, held);

	if (peer_frame_msg(frame, len, &f)) {
		/* Its message lies inside the frame, and its fields written
		 * again are the frame's header. */
		FUZZ_CHECK(len >= PEER_MSG_HDR && f.data == &frame[PEER_MSG_HDR] &&
			   f.len == len - PEER_MSG_HDR);
		peer_frame_put_msg(made, (char)frame[0], &f);
		FUZZ_CHECK(memcmp(made, frame, PEER_MSG_HDR) == 0);
		FUZZ_CHECK(left <= f.life_ms);
		FUZZ_CHECK(!peer_frame_word(frame, len, &f));
	} else if (peer_frame_word(frame, len, &f)) {
		FUZZ_CHECK(len >= PEER_WORD_LEN && f.qos <= 1U);
		peer_frame_put_word(made, f.to, f.num, f.qos != 0U, f.life_ms);
		FUZZ_CHECK(memcmp(made, frame, 7) == 0 && memcmp(&made[8], &frame[8], 4) == 0);
		FUZZ_CHECK(left == (held >= f.life_ms ? 0U : f.life_ms - held));
	} else {
		FUZZ_CHECK(left == 0U); /* not one of these: held no longer */
	}
	free(frame);
	return 0;
}
