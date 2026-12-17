// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Zephyr's <zephyr/sys/printk.h> for an app in the simulator: a printk
 * line goes into the app's log. */

#ifndef SIM_ZEPHYR_SYS_PRINTK_H_
#define SIM_ZEPHYR_SYS_PRINTK_H_

#include <stdio.h>

void printk(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define snprintk snprintf

#endif /* SIM_ZEPHYR_SYS_PRINTK_H_ */
