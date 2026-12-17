// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Internals of gw_settings, shared by its files. Not an API. */

#pragma once

#include <onrp/mac/config_pb.h>

/* The MAC settings' starting values for the report (gw_settings_mac.c):
 * a whole MacConfig on the heap — the caller frees it; NULL: no memory. */
onrp_cfg_MacConfig *gw_settings_mac_initial(void);
