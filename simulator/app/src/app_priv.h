// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Inside one copy of the app in the simulator: its host, its clock (not
 * an interface). */

#ifndef SIM_APP_PRIV_H_
#define SIM_APP_PRIV_H_

#include <stdint.h>

#include <sim_app.h>

extern const struct onrp_sim_app_host *z_sim_host;
extern uint64_t z_sim_boot_ms; /* switched on at, the simulator's ms */

static inline uint64_t z_sim_now(void)
{
	return z_sim_host->now_ms(z_sim_host->ctx);
}

/* app_kernel.c: the work due by now; switched off: none left. */
void z_sim_work_run(uint64_t now_ms);
void z_sim_work_drop(void);

/* app_gpio.c: an input set from the scenario. */
int z_sim_gpio_input(const char *pin, int value);

#endif /* SIM_APP_PRIV_H_ */
