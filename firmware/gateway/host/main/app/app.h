// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   app.h
 * @brief  Composition root — brings up modules in dependency order.
 */
#ifndef APP_APP_H
#define APP_APP_H

#include "esp_err.h"

esp_err_t app_init(void);

#endif /* APP_APP_H */
