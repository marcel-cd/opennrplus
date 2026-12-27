// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What stands around the host link's files in fuzz_slip.c (slip_world.c):
 * the clock, and what the handlers of the radio's frames handed on. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The frame the decoder holds right now: what a handler hands on lies
 * inside it. */
extern const uint8_t *w_frame;
extern size_t w_frame_len;

extern int64_t w_now_us;
/* An input begins: the clock ten minutes on (what the files keep of the
 * input before is old by then) and at the same place of the broker's
 * coming and going, so that an input runs alone as it ran in a series. */
void w_begin(void);
/* The broker comes and goes with the clock; true: it is there and stays. */
extern bool w_broker_stays;
/* An event of the bus to the files that subscribed to it. */
void w_bus(const char *event);
/* w_told: results of messages to nodes that went to the cloud. */
extern unsigned int w_heard, w_lost, w_published, w_told, w_sent, w_armed, w_alive;
/* The last frame the host sent to the radio. */
extern uint8_t w_tx[2048];
extern size_t w_tx_len;
