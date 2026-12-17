// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   cloud_url.h
 * @brief  A cloud's address: the base URL of its API, e.g.
 *         "https://cloud.example/api" or "http://192.168.1.10:3000/api".
 */
#ifndef CLOUD_CLOUD_URL_H
#define CLOUD_CLOUD_URL_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* A base URL and its NUL. */
#define CLOUD_URL_MAX  128
/* A base URL's host and its NUL. */
#define CLOUD_HOST_MAX 64

/**
 * An address as a person types it into the base URL: "cloud.example"
 * -> "https://cloud.example/api", "http://192.168.1.10:3000" ->
 * "http://192.168.1.10:3000/api", "https://cloud.example/x/" ->
 * "https://cloud.example/x". Without a scheme it is https; an empty
 * path becomes "/api". ESP_ERR_INVALID_ARG: not an address (another
 * scheme, a character no host or path has, too long).
 */
esp_err_t cloud_url_normalise(const char *typed, char *out, size_t cap);

/* The host of a base URL, without scheme, port and path: for texts. */
void cloud_url_host(const char *url, char *out, size_t cap);

/* TLS (https://) or plain HTTP. */
bool cloud_url_is_https(const char *url);

#endif /* CLOUD_CLOUD_URL_H */
