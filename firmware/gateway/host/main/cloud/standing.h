// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   standing.h
 * @brief  When an added gateway asks its cloud where it stands
 *         (hello_check()).
 *
 * A cloud can take a gateway out, replace its board, or let its
 * certificate run out. The broker then refuses the gateway — or does
 * not, and nothing at the gateway would tell. So it asks:
 *   - when three attempts to reach the broker, or sessions with it,
 *     failed or ended in a row while the network was up; for as long
 *     as that goes on, again every five minutes at most;
 *   - a minute after the start and once a day: the cloud hands out a
 *     new certificate before the old one ends, and a gateway it removed
 *     learns it also from a broker that still lets it in.
 *
 * Asking changes nothing by itself. What follows from the cloud's
 * answer: hello_check.c.
 */
#ifndef CLOUD_STANDING_H
#define CLOUD_STANDING_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Follows the broker's and the network's events; starts the timer of
 * the first check. After hello_init(). */
esp_err_t standing_init(void);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_STANDING_H */
