// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See hello_world.h: what the hello's files call — the identity in RAM
 * (as test/t_enrol.c has it), the addresses that answer, the LAN, a
 * person's pairing code, and what hello.c does with a round's result. */

#include "hello_world.h"

#include <string.h>

#include "bus/tybus.h"
#include "discover.h"
#include "esp_app_desc.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "fuzz_common.h"
#include "hello.h"
#include "hello_priv.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "modules/join_server/join_registry.h"
#include "modules/net/net.h"
#include "modules/net_config/net_config.h"
#include "time_sync/time_sync.h"

struct h_gateway H;
struct h_answer h_answer[H_ANSWERS];

/* ---- the addresses: each hello gets the next answer ---- */

esp_err_t enrol_http_post(const char *url, const uint8_t *body, size_t body_len, uint8_t *rx,
			  size_t rx_cap, size_t *rx_len, int *status)
{
	const struct h_answer *a = &h_answer[H.asked < H_ANSWERS ? H.asked : H_ANSWERS - 1U];

	FUZZ_CHECK(strncmp(url, "http", 4) == 0 && body != NULL && body_len > 0U);
	if (H.asked++ >= H_ANSWERS || !a->there) {
		return ESP_FAIL; /* nobody there */
	}
	if (a->len > rx_cap) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(rx, a->body, a->len);
	*rx_len = a->len;
	*status = a->status;
	return ESP_OK;
}

esp_err_t discover_cloud(char *url, size_t cap, unsigned int turn)
{
	if (!H.lan) {
		return ESP_ERR_NOT_FOUND;
	}
	strlcpy(url, H_LAN_URL, cap);
	return ESP_OK;
}

bool hello_pair_get(char *url, char *code)
{
	if (H.pair) {
		strlcpy(url, H_PAIR_URL, CLOUD_URL_MAX);
		strlcpy(code, "ABCD2345", HELLO_CODE_MAX);
	}
	return H.pair;
}

void hello_pair_drop(const char *url, const char *code) { H.pair = false; }
void hello_pair_clear(void) { H.pair = false; }
void hello_kick(void) {}
void hello_state_set(hello_state_t st, const char *host) {}
bool net_is_up(void) { return true; }
bool time_sync_is_synced(void) { return true; }
esp_err_t time_sync_wait(uint32_t timeout_ms) { return ESP_OK; }
int64_t esp_timer_get_time(void) { return 1000000; }
int tyBusPublish(const char *event, void *data, size_t len) { return 0; }

static uint8_t s_random;

void h_random_begin(void)
{
	s_random = 0;
}

void esp_fill_random(void *buf, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		((uint8_t *)buf)[i] = s_random++;
	}
}

/* hello.c: its own cloud no longer lists the gateway — the certificate
 * and the code go, the pin and the address stay. */
void hello_unlisted(const char *host)
{
	H.unlisted++;
	strlcpy(H.unlisted_host, host, sizeof(H.unlisted_host));
	identity_forget_cloud(true);
}

void hello_replaced(const char *host) { H.replaced++; }

/* ---- the gateway's key, its network, its nodes ---- */

esp_err_t keystore_init(void) { return ESP_OK; }

esp_err_t keystore_build_csr_der(const char *cn, uint8_t *out, size_t cap, size_t *written)
{
	FUZZ_CHECK(cap >= 4U);
	memcpy(out, "\x30\x02\x05\x00", 4);
	*written = 4;
	return ESP_OK;
}

const esp_app_desc_t *esp_app_get_description(void)
{
	static const esp_app_desc_t d = {.version = "0.5.1"};

	return &d;
}

bool net_config_net_get(net_config_net_t *out)
{
	memset(out, 0, sizeof(*out));
	out->network_id = 0x5C3A91E7;
	return true;
}

unsigned int join_registry_count(void) { return H.nodes; }
bool join_registry_is_empty(void) { return H.nodes == 0U; }

/* ---- what is on file (identity.c) ---- */

static esp_err_t wrote(void)
{
	H.writes++;
	return ESP_OK;
}

esp_err_t identity_get_code(char *out, size_t cap)
{
	strlcpy(out, H.code, cap);
	return ESP_OK;
}

esp_err_t identity_get_cert_fingerprint(char *out, size_t cap)
{
	strlcpy(out, H.fp, cap);
	return ESP_OK;
}

esp_err_t identity_get_broker_host(char *out, size_t cap)
{
	strlcpy(out, H.host, cap);
	return ESP_OK;
}

esp_err_t identity_get_broker_port(uint16_t *out)
{
	*out = H.port;
	return ESP_OK;
}

esp_err_t identity_get_chain_pem(void *out, size_t cap, size_t *written)
{
	strlcpy(out, H.chain, cap);
	*written = strlen(H.chain) + 1U;
	return H.chain[0] != '\0' ? ESP_OK : ESP_ERR_NOT_FOUND;
}

bool identity_is_enrolled(void) { return H.cert[0] != '\0' && H.code[0] != '\0'; }
bool identity_has_pin(void) { return H.chain[0] != '\0'; }
bool identity_cloud_url_given(void) { return H.url_given; }

esp_err_t identity_get_cloud_url(char *out, size_t cap)
{
	strlcpy(out, H.url, cap);
	return ESP_OK;
}

esp_err_t identity_set_cloud_url(const char *url, bool given)
{
	FUZZ_CHECK(strlen(url) < sizeof(H.url));
	strlcpy(H.url, url, sizeof(H.url));
	H.url_given = given;
	return wrote();
}

esp_err_t identity_set_code(const char *code)
{
	FUZZ_CHECK(strlen(code) < sizeof(H.code));
	strlcpy(H.code, code, sizeof(H.code));
	return wrote();
}

esp_err_t identity_set_broker(const char *host, uint16_t port)
{
	FUZZ_CHECK(strlen(host) < sizeof(H.host));
	strlcpy(H.host, host, sizeof(H.host));
	H.port = port;
	return wrote();
}

esp_err_t identity_persist_cloud_bundle(const char *cert_pem, size_t cert_len,
					const char *chain_pem, size_t chain_len,
					const char *broker_host, uint16_t broker_port,
					const char *valid_until, const char *fingerprint)
{
	/* Each as text with its NUL, inside the room the identity has. */
	FUZZ_CHECK(cert_len > 1U && cert_len <= sizeof(H.cert) && cert_pem[cert_len - 1U] == '\0');
	FUZZ_CHECK(chain_len <= sizeof(H.chain) && strlen(fingerprint) == 64U);
	FUZZ_CHECK(strlen(broker_host) < sizeof(H.host) && strlen(valid_until) < 32U);
	if (chain_len > 0U) {
		FUZZ_CHECK(chain_pem[chain_len - 1U] == '\0');
		memcpy(H.chain, chain_pem, chain_len);
	}
	memcpy(H.cert, cert_pem, cert_len);
	strlcpy(H.host, broker_host, sizeof(H.host));
	H.port = broker_port;
	strlcpy(H.fp, fingerprint, sizeof(H.fp));
	return wrote();
}

void identity_forget_cloud(bool keep_pin)
{
	H.code[0] = H.host[0] = H.fp[0] = H.cert[0] = '\0';
	H.port = 0;
	if (!keep_pin) {
		H.chain[0] = '\0';
	}
	H.writes++;
}
