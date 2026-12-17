// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The build's settings for the tests on the PC: no built-in cloud,
 * unless a test is built with one (-DCONFIG_ONRP_CLOUD_URL=…). */

#pragma once

#ifndef CONFIG_ONRP_CLOUD_URL
#define CONFIG_ONRP_CLOUD_URL ""
#endif
