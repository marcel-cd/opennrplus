// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/* gw_diag internals shared by its files (not an API). */
#ifndef MOD_GW_DIAG_PRIV_H
#define MOD_GW_DIAG_PRIV_H

#include <stddef.h>
#include <stdint.h>

/* The host's section of round seq (tybus task). */
void gw_diag_pub_host(uint32_t seq);
/* One of the radio's sections, its bytes as the radio encoded them
 * (slip_rx task). */
void gw_diag_pub_radio(uint32_t seq, const uint8_t *report, size_t len);

#endif /* MOD_GW_DIAG_PRIV_H */
