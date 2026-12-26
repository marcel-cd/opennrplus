// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello.h
 * @brief  The gateway and its cloud (rule G1;
 *         cloud-enrol_001.proto, HelloRequest).
 *
 * Getting added: a gateway without a certificate finds a cloud, says
 * hello — POST <cloud>/gateways/hello with a certificate request made
 * with its own key — and repeats it until an operator adds it there:
 * the answer then carries its code and its certificate (enrol_store.c),
 * and CLOUD_EVENT_ENROLLED starts MQTT.
 *
 * Staying added: the cloud knows the gateway by its key, so the same
 * hello asks where it stands (hello_check()) — still added, a new
 * certificate, or no longer listed.
 *
 * Where the cloud is, in this order:
 *   1. an address given with a pairing code (the setup page's form, the
 *      shell's `cloud pair`), kept until used or refused;
 *   2. one a person accepted (hello_accept()), for ten minutes;
 *   3. where its own cloud last answered "added" (identity.h);
 *   4. the one built in (CONFIG_ONRP_CLOUD_URL);
 *   5. the one that announces itself in the LAN (discover.c).
 *
 * The gateway belongs to the cloud that added it first (the pin,
 * identity.h) until a person lets it go: hello_forget(), hello_pair().
 * Whoever adds it gets its network's keys. So a gateway that belongs to
 * no cloud and runs a network with nodes takes a cloud found in the LAN
 * only once a person accepted it (hello_offer(), hello_accept()); one
 * without nodes, the first that adds it.
 */
#ifndef CLOUD_HELLO_H
#define CLOUD_HELLO_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Room for hello_state_text(). */
#define HELLO_TEXT_MAX 224

/**
 * The gateway's key and fingerprint, its name in the LAN, and — without
 * a certificate — the hello task, which waits for NET_EVENT_UP. Before
 * net_init().
 */
esp_err_t hello_init(void);

/**
 * A cloud's address and a pairing code, as typed: the next hello goes
 * there, at once. The code is kept in RAM only and never logged. A
 * person's decision: a gateway that still belongs to a cloud that no
 * longer lists it is let go first (as hello_forget()).
 *
 * @return ESP_OK; ESP_ERR_INVALID_ARG: not an address or not a code;
 *         ESP_ERR_INVALID_STATE: the gateway is added to a cloud.
 */
esp_err_t hello_pair(const char *address, const char *code);

/* Whether hello_pair() would take the two: its return value, and nothing
 * happens yet. Any task. */
esp_err_t hello_pair_check(const char *address, const char *code);

/**
 * The cloud that wants to add this gateway and waits for a person's
 * word: its address (cloud_url.h) into url (at least CLOUD_URL_MAX);
 * false: none. Any task.
 */
bool hello_offer(char *url, size_t cap);

/**
 * A person's word: the cloud at this address may add the gateway,
 * whatever network it runs. The next hello goes there, at once; the
 * word is used up by the adding and ends after ten minutes. In RAM
 * only.
 *
 * @return ESP_OK; ESP_ERR_INVALID_ARG: not an address;
 *         ESP_ERR_INVALID_STATE: the gateway belongs to a cloud
 *         (hello_forget() first).
 */
esp_err_t hello_accept(const char *address);

/**
 * A person lets the gateway go from its cloud: the certificate, the
 * code, the cloud's address and the pin are wiped (the key pair stays),
 * CLOUD_EVENT_FORGOTTEN makes every module drop what it holds of that
 * cloud's network, and the gateway says hello again — to any cloud.
 * Any task.
 */
void hello_forget(void);

/**
 * Ask the cloud where this gateway stands: one hello on the hello
 * task, and what follows from its answer (hello_check.c). Returns at
 * once; `cloud` and the log show the outcome. Any task.
 *
 * @return ESP_OK: asked; ESP_ERR_INVALID_STATE: the gateway has no
 *         certificate (it says hello anyway); ESP_ERR_NO_MEM: no task.
 */
esp_err_t hello_check(void);

/* What the gateway is doing now, in plain words: for the log, the
 * shell and the setup page. Any task. */
void hello_state_text(char *out, size_t cap);

/* The address of the cloud last said hello to ("" none since the
 * start; at least CLOUD_URL_MAX). Any task. */
void hello_cloud_url(char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_HELLO_H */
