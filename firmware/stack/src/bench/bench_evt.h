// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The test tools' events among themselves (tybus; storage in bench.c). */

#ifndef ONRP_BENCH_EVT_H_
#define ONRP_BENCH_EVT_H_

#include <tybus/tybus.h>

/* The radio is usable / goes down on request (`radio off`, `radio
 * shutdown`): published by bench.c and the `radio` command, consumed by
 * ping-pong. No payload. */
TB_EVENT_GLOBAL(BENCH, PHY_UP);
TB_EVENT_GLOBAL(BENCH, PHY_DOWN);

#endif /* ONRP_BENCH_EVT_H_ */
