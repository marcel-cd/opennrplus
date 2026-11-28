// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

#ifndef BOARD_SLEEP_H_
#define BOARD_SLEEP_H_

/* Put unused board parts into their lowest state (see board_sleep.c).
 * Call once, first thing at boot. */
void board_sleep(void);

#endif /* BOARD_SLEEP_H_ */
