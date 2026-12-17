// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* keystore internals shared by its files (not an API). */

#pragma once

#include "esp_err.h"
#include "mbedtls/pk.h"

/* The key pair from NVS into an initialised pk (keystore.c); the caller
 * frees it. 0, or an mbedtls error or -1 (logged). */
int keystore_load_pk(mbedtls_pk_context *pk);

/* The fingerprint of the key pair on file, for keystore_fingerprint()
 * (keystore_fp.c). */
esp_err_t keystore_fp_compute(void);
