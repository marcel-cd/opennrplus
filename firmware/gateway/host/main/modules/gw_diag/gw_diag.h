// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   gw_diag.h
 * @brief  The gateway's diagnostics (plan 6.2, doc/stack/diagnostics.org):
 *         the operator's DiagCommand on tb/<gw>/diag/cmd turns them on
 *         for a time; every interval a round — the host's own section
 *         and the radio's (`?D` / `!D`), each a GatewayDiag on
 *         tb/<gw>/gw/diag.
 */
#ifndef MOD_GW_DIAG_H
#define MOD_GW_DIAG_H

#include "esp_err.h"

esp_err_t gw_diag_init(void);

#endif /* MOD_GW_DIAG_H */
