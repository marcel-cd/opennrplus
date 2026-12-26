// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_state.c
 * @brief  What the gateway is doing about its cloud, in plain words:
 *         one sentence for the log, the shell and the setup page.
 */
#include "hello.h"
#include "hello_priv.h"

#include <stdio.h>
#include <string.h>

#include "cloud_url.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "identity.h"
#include "keystore/keystore.h"

static const char *TAG = "cloud.hello";

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static hello_state_t s_state;
static char s_host[CLOUD_HOST_MAX];

void hello_state_text(char *out, size_t cap)
{
	char host[CLOUD_HOST_MAX];
	char code[17] = {0};

	taskENTER_CRITICAL(&s_mux);
	hello_state_t st = s_state;

	memcpy(host, s_host, sizeof(host));
	taskEXIT_CRITICAL(&s_mux);

	/* Added is what the storage says: also after a restart, when no
	 * hello was said. A cloud that is not its own, or that needs a
	 * person's word, is still worth telling: the person at the gateway
	 * is the one who can act. */
	if (identity_is_enrolled() && st != HELLO_NOT_OURS && st != HELLO_OFFER) {
		(void)identity_get_code(code, sizeof(code));
		snprintf(out, cap, "added to the cloud as %s", code);
		return;
	}
	switch (st) {
	case HELLO_NO_NET:
		snprintf(out, cap, "not on the network yet");
		break;
	case HELLO_WAITING:
		snprintf(out, cap, "found a cloud at %s: waiting to be added there (fingerprint %s)",
		         host, keystore_fingerprint());
		break;
	case HELLO_PAIRING:
		snprintf(out, cap, "asking the cloud at %s with the pairing code", host);
		break;
	case HELLO_REFUSED:
		snprintf(out, cap,
		         "the cloud at %s refused: the pairing code is wrong or expired, "
		         "or this gateway is not in the cloud's network",
		         host);
		break;
	case HELLO_UNREACHABLE:
		snprintf(out, cap, "cannot reach the cloud at %s", host);
		break;
	case HELLO_UNLISTED:
		snprintf(out, cap,
		         "no longer listed at the cloud at %s: waiting to be added there again",
		         host);
		break;
	case HELLO_NOT_OURS:
		snprintf(out, cap,
		         "the cloud at %s is not this gateway's cloud: Disconnect on the setup "
		         "page lets it go",
		         host);
		break;
	case HELLO_OFFER:
		snprintf(out, cap,
		         "the cloud at %s wants to add this gateway, which runs a network with "
		         "nodes: if it is your cloud, accept it on the setup page (hold the button)",
		         host);
		break;
	case HELLO_ACCEPTED:
		snprintf(out, cap, "asking the cloud at %s, accepted at this gateway", host);
		break;
	case HELLO_LOOKING:
	case HELLO_ADDED: /* and its certificate wiped since: looking again */
	default:
		snprintf(out, cap, "looking for a cloud in this network");
		break;
	}
}

void hello_state_set(hello_state_t st, const char *host)
{
	char text[HELLO_TEXT_MAX];

	taskENTER_CRITICAL(&s_mux);
	bool changed = st != s_state || strncmp(host, s_host, sizeof(s_host) - 1) != 0;

	s_state = st;
	strlcpy(s_host, host, sizeof(s_host));
	taskEXIT_CRITICAL(&s_mux);
	if (changed) {
		hello_state_text(text, sizeof(text));
		ESP_LOGI(TAG, "%s", text);
	}
}
