// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_check.c
 * @brief  Where an added gateway stands at its cloud: one hello, and
 *         what follows from the answer.
 *
 * The cloud knows the gateway by its key and answers a hello from it:
 *   - added, with the certificate, the broker and the code it has:
 *     nothing to do;
 *   - added, with another certificate (the old one is about to end) or
 *     another broker's address (the cloud moved, or the one on file was
 *     a stranger's: the answer does not sign it): stored — a certificate
 *     if the pin allows it — and MQTT connects with it;
 *   - pending or refused: the cloud no longer lists the gateway. Its
 *     certificate and its code are wiped, and with them what it holds
 *     of the cloud's network; it still belongs to that cloud (the pin)
 *     and says hello until it is added there again;
 *   - replaced, with its cloud's proof (hello_ask.c): a new board took
 *     its place and its network — as not listed, and the network goes
 *     (hello_replaced()). The proof counts from any address;
 *   - no answer: nothing changes.
 *
 * Asked first where the cloud last answered "added"; without an answer
 * there, in the usual order (hello.h) — the cloud may have moved, and
 * the address that answers "added" is kept.
 *
 * "No longer listed" is believed only from the cloud's own address.
 * Every cloud that does not know a gateway answers pending or refused:
 * a second cloud in the same LAN must not make a gateway stop its
 * network while its own cloud is away for a moment.
 */
#include "hello.h"
#include "hello_priv.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "esp_log.h"
#include "identity.h"
#include "modules/net/net.h"

static const char *TAG = "cloud.hello";

void hello_check_run(hello_ask_t *ask)
{
	hello_round_t r;
	char own[CLOUD_URL_MAX] = "";

	if (!net_is_up()) {
		return; /* nobody to ask: nothing changes */
	}

	bool has_own = identity_get_cloud_url(own, sizeof(own)) == ESP_OK && own[0] != '\0';

	hello_round(ask, false, &r);
	switch (r.answer) {
	case HELLO_ANSWER_SAME:
		hello_state_set(HELLO_ADDED, r.host);
		break;
	case HELLO_ANSWER_ADDED:
		ESP_LOGI(TAG, "a new certificate or broker from the cloud at %s", r.host);
		hello_state_set(HELLO_ADDED, r.host);
		tyBusPublish(CLOUD_EVENT_ENROLLED, NULL, 0); /* MQTT connects with it */
		break;
	case HELLO_ANSWER_PENDING:
	case HELLO_ANSWER_REFUSED:
		if (r.at != HELLO_AT_OWN && has_own) {
			ESP_LOGW(TAG, "the cloud at %s does not list this gateway, but its own "
			              "cloud gave no answer: nothing changes", r.host);
			break;
		}
		if (!has_own) {
			/* Added before the address was kept: the cloud of the
			 * usual order is its own, and is asked first from now on. */
			(void)identity_set_cloud_url(r.url, false);
		}
		hello_unlisted(r.host);
		break;
	case HELLO_ANSWER_NOT_OURS:
		hello_state_set(HELLO_NOT_OURS, r.host);
		break;
	case HELLO_ANSWER_OFFER: /* it has a certificate, but no pin (any more) */
		hello_state_set(HELLO_OFFER, r.host);
		break;
	case HELLO_ANSWER_REPLACED:
		hello_replaced(r.host);
		break;
	default:
		break; /* no answer (logged by the hello): nothing changes */
	}
}
