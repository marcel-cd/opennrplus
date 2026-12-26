// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/enrol_store.c with enrol_pin.c and enrol_broker.c: what an answer
 * leaves on file. The hostile ones: a cloud nobody chose, for a gateway
 * with nodes; the gateway's own certificate — it is no secret — with
 * another broker or code beside it. The certificates: run.sh, as for
 * t_pin.c; the identity (identity.c): in RAM here. */

#include <string.h>

#include <mbedtls/pk.h>
#include <mbedtls/psa_util.h>

#include "check.h"
#include "enrol.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "keystore/keystore_priv.h"

static struct {
	char code[17], host[65], fp[65], cert[1280], chain[4096];
	uint16_t port;
} s_id;
static int s_writes;
static bool s_broken; /* no write succeeds */

static esp_err_t wrote(void)
{
	s_writes++;
	return s_broken ? ESP_FAIL : ESP_OK;
}

/* ---- identity.c and the keystore, as enrol_*.c use them ---- */

esp_err_t identity_get_code(char *out, size_t cap)
{
	strlcpy(out, s_id.code, cap);
	return ESP_OK;
}

esp_err_t identity_get_cert_fingerprint(char *out, size_t cap)
{
	strlcpy(out, s_id.fp, cap);
	return ESP_OK;
}

esp_err_t identity_get_broker_host(char *out, size_t cap)
{
	strlcpy(out, s_id.host, cap);
	return ESP_OK;
}

esp_err_t identity_get_broker_port(uint16_t *out)
{
	*out = s_id.port;
	return ESP_OK;
}

esp_err_t identity_get_chain_pem(void *out, size_t cap, size_t *written)
{
	strlcpy(out, s_id.chain, cap);
	*written = strlen(s_id.chain) + 1U;
	return s_id.chain[0] != '\0' ? ESP_OK : ESP_ERR_NOT_FOUND;
}

bool identity_is_enrolled(void)
{
	return s_id.cert[0] != '\0' && s_id.code[0] != '\0';
}

bool identity_has_pin(void)
{
	return s_id.chain[0] != '\0';
}

esp_err_t identity_set_code(const char *code)
{
	if (wrote() == ESP_OK) {
		strlcpy(s_id.code, code, sizeof(s_id.code));
		return ESP_OK;
	}
	return ESP_FAIL;
}

esp_err_t identity_set_broker(const char *host, uint16_t port)
{
	if (wrote() == ESP_OK) {
		strlcpy(s_id.host, host, sizeof(s_id.host));
		s_id.port = port;
		return ESP_OK;
	}
	return ESP_FAIL;
}

esp_err_t identity_persist_cloud_bundle(const char *cert_pem, size_t cert_len, const char *chain_pem,
                                        size_t chain_len, const char *broker_host,
                                        uint16_t broker_port, const char *valid_until,
                                        const char *fingerprint)
{
	if (wrote() != ESP_OK) {
		return ESP_FAIL;
	}
	if (chain_len > 0U) {
		memcpy(s_id.chain, chain_pem, chain_len);
	}
	memcpy(s_id.cert, cert_pem, cert_len);
	strlcpy(s_id.host, broker_host, sizeof(s_id.host));
	s_id.port = broker_port;
	strlcpy(s_id.fp, fingerprint, sizeof(s_id.fp));
	(void)valid_until;
	return ESP_OK;
}

void identity_forget_cloud(bool keep_pin)
{
	char chain[sizeof(s_id.chain)];

	memcpy(chain, s_id.chain, sizeof(chain));
	memset(&s_id, 0, sizeof(s_id));
	if (keep_pin) {
		memcpy(s_id.chain, chain, sizeof(chain));
	}
}

int keystore_load_pk(mbedtls_pk_context *pk)
{
#if MBEDTLS_VERSION_MAJOR >= 4
	return mbedtls_pk_parse_keyfile(pk, "pki/gw.key", NULL);
#else
	return mbedtls_pk_parse_keyfile(pk, "pki/gw.key", NULL, mbedtls_psa_get_random,
	                                MBEDTLS_PSA_RANDOM_STATE);
#endif
}

/* ---- the answers ---- */

static size_t file(const char *path, void *out, size_t cap)
{
	FILE *f = fopen(path, "rb");
	size_t n = f != NULL ? fread(out, 1, cap, f) : 0;

	if (f != NULL) {
		fclose(f);
	}
	return n;
}

static onrp_cloud_EnrolResponse resp;

/* "pki/<leaf>.der" with its cloud's chain (NULL: none) and this broker. */
static void answer(const char *leaf, const char *issuing, const char *root, const char *host,
                   uint32_t port)
{
	const char *chain[] = {issuing, root};

	memset(&resp, 0, sizeof(resp));
	resp.cert_der.size = (pb_size_t)file(leaf, resp.cert_der.bytes, sizeof(resp.cert_der.bytes));
	for (int i = 0; i < 2 && chain[i] != NULL; i++) {
		resp.chain_certs_der[i].size = (pb_size_t)file(chain[i], resp.chain_certs_der[i].bytes,
		                                               sizeof(resp.chain_certs_der[i].bytes));
		resp.chain_certs_der_count++;
	}
	strlcpy(resp.broker_host, host, sizeof(resp.broker_host));
	resp.broker_port = port;
}

#define OURS   "pki/issuing.der", "pki/root.der"
#define THEIRS "pki/fissuing.der", "pki/froot.der"
#define BROKER "192.168.1.10"

/* Added by its cloud, a moment ago. */
static void added(void)
{
	memset(&s_id, 0, sizeof(s_id));
	answer("pki/leaf.der", OURS, BROKER, 8883);
	if (enrol_store("GW-01", &resp, true) != ENROL_STORED) {
		printf("  the gateway was not added\n");
	}
	s_writes = 0;
}

static void first_cloud(void)
{
	CASE("a cloud nobody chose, a gateway with nodes: an offer, nothing written");
	answer("pki/leaf.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_OFFER && s_writes == 0);
	CHECK(!identity_is_enrolled() && !identity_has_pin());

	CASE("chosen, or no nodes: stored, and it belongs to that cloud");
	CHECK(enrol_store("GW-01", &resp, true) == ENROL_STORED);
	CHECK(identity_is_enrolled() && identity_has_pin() && strcmp(s_id.code, "GW-01") == 0);
	CHECK(strcmp(s_id.host, BROKER) == 0 && s_id.port == 8883);

	CASE("a first answer without its CA chain: nothing written, no gateway without a pin");
	memset(&s_id, 0, sizeof(s_id));
	s_writes = 0;
	answer("pki/leaf.der", NULL, NULL, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, true) == ENROL_FAILED && s_writes == 0);

	CASE("a broker's address no client can be built with: nothing written");
	answer("pki/leaf.der", OURS, "a b", 8883);
	CHECK(enrol_store("GW-01", &resp, true) == ENROL_FAILED && s_writes == 0);

	CASE("the storage fails: no half of an identity");
	s_broken = true;
	answer("pki/leaf.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, true) == ENROL_FAILED);
	CHECK(!identity_is_enrolled() && !identity_has_pin());
	s_broken = false;
}

static void its_certificate_again(void)
{
	CASE("the same answer again: nothing written");
	added();
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_UNCHANGED && s_writes == 0);

	CASE("a broker with another address, another port: followed");
	answer("pki/leaf.der", OURS, "10.0.0.5", 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED && strcmp(s_id.host, "10.0.0.5") == 0);
	answer("pki/leaf.der", NULL, NULL, "10.0.0.5", 8884);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED && s_id.port == 8884);

	CASE("a forged one: it lasts until its cloud's next answer, certificate and pin stay");
	added();
	answer("pki/leaf.der", NULL, NULL, "evil.example", 1);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED);
	answer("pki/leaf.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED);
	CHECK(strcmp(s_id.host, BROKER) == 0 && s_id.port == 8883 && identity_has_pin());
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_UNCHANGED);

	CASE("a forged one no client can be built with: nothing written");
	added();
	answer("pki/leaf.der", NULL, NULL, "x/y", 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_FAILED && s_writes == 0);

	CASE("a forged code beside its certificate: nothing written");
	answer("pki/leaf.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-02", &resp, false) == ENROL_FAILED);
	CHECK(enrol_store("GW-0", &resp, false) == ENROL_FAILED);
	CHECK(enrol_store("GW-011", &resp, false) == ENROL_FAILED);
	CHECK(enrol_store("", &resp, false) == ENROL_FAILED);
	CHECK(enrol_store(NULL, &resp, false) == ENROL_FAILED);
	CHECK(s_writes == 0 && strcmp(s_id.code, "GW-01") == 0);

	CASE("a wrong code on file: its cloud's answer puts it right");
	strcpy(s_id.code, "GW-99");
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED && strcmp(s_id.code, "GW-01") == 0);

	CASE("the storage fails: what is on file stays, the next answer is stored");
	added();
	answer("pki/leaf.der", OURS, "10.0.0.5", 8883);
	s_broken = true;
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_FAILED && identity_is_enrolled());
	s_broken = false;
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED && strcmp(s_id.host, "10.0.0.5") == 0);
}

static void another_certificate(void)
{
	CASE("a renewed certificate of its cloud: taken, no word needed, the pin stays");
	added();
	answer("pki/leaf2.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED && identity_has_pin());

	CASE("another cloud's certificate, even with a person's word: not taken while it has a pin");
	added();
	answer("pki/fleaf.der", THEIRS, "evil.example", 8883);
	CHECK(enrol_store("GW-07", &resp, true) == ENROL_NOT_OURS && s_writes == 0);
	CHECK(strcmp(s_id.host, BROKER) == 0);

	CASE("no longer listed, its pin kept: its own cloud adds it again without a word");
	identity_forget_cloud(true);
	answer("pki/leaf2.der", OURS, BROKER, 8883);
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_STORED);

	CASE("disconnected, with nodes: the same cloud, too, is an offer again");
	identity_forget_cloud(false);
	s_writes = 0;
	CHECK(enrol_store("GW-01", &resp, false) == ENROL_OFFER && s_writes == 0);
}

static void brokers(void)
{
	static const char *const good[] = {"192.168.1.10", "broker.example", "my_pc", "a",
	                                   "cloud-1.lan", "[fd00::1]", "[::ffff:10.0.0.5]"};
	static const char *const bad[] = {"", " ", "a b", "a/b", "a:1", "a@b", "a?b", "a#b", "-a", ".a",
	                                  "a%20b", "a\nb", "\xc3\xa4", "fd00::1", "[fd00::1", "[]", "[a]",
	                                  "[fd00::1]x", "[fd00::1%25en0]", "mqtts://a", "a\"b"};

	CASE("brokers' addresses the client can be built with");
	for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
		CHECK(enrol_broker_ok(good[i], 8883));
	}
	CASE("and ones it cannot");
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK(!enrol_broker_ok(bad[i], 8883));
	}
	CHECK(!enrol_broker_ok(NULL, 8883) && !enrol_broker_ok("a", 0) && !enrol_broker_ok("a", 65536));
	CHECK(enrol_broker_ok("a", 65535) && enrol_broker_ok("a", 1));
}

int main(void)
{
	first_cloud();
	its_certificate_again();
	another_certificate();
	brokers();
	return t_result("t_store");
}
