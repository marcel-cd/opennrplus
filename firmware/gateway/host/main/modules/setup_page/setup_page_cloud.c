// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_cloud.c
 * @brief  The setup page's cloud part (cloud/hello.h) and its forms: a
 *         cloud in the LAN that wants to add a gateway with nodes, to
 *         accept; a cloud's address and a pairing code; Disconnect. Each
 *         waits for the gateway's button (setup_page_ask()). The pairing
 *         code never goes to the log or back onto a page.
 */
#include "setup_page_priv.h"

#include <stdio.h>
#include <string.h>

#include "cloud/hello.h"
#include "cloud/identity.h"
#include "modules/join_server/join_registry.h"
#include "modules/net_config/net_config.h"

/* A form's body, URL-encoded: an address and a code, with room. */
#define FORM_MAX 512
#define CODE_MAX 40 /* a pairing code as typed */

static const char OFFER[] =
	"<h2>A cloud wants to add this gateway</h2>"
	"<p>This gateway runs a network with nodes. A cloud that adds it gets the "
	"network&rsquo;s keys and can change the network. Accept it only if this is "
	"the address of your cloud: <code>";

static const char OFFER_FORM[] =
	"</code></p><form method=\"post\" action=\"/accept\">"
	"<input type=\"hidden\" name=\"address\" value=\"";

static const char OFFER_END[] = "\"><button type=\"submit\">Accept this cloud</button></form>";

static const char FORM[] =
	"<h2>Connect to a cloud</h2>"
	"<p>For a cloud that is not in this network: its address and the pairing "
	"code of its &ldquo;Add a gateway&rdquo;.</p>"
	"<form method=\"post\" action=\"/\">"
	"<label>Cloud address<input name=\"address\" required maxlength=\"120\" "
	"placeholder=\"cloud.example\" autocapitalize=\"none\" autocorrect=\"off\" "
	"spellcheck=\"false\"></label>"
	"<label>Pairing code<input name=\"code\" required maxlength=\"32\" "
	"placeholder=\"K7QP-M2XD\" autocomplete=\"off\" autocapitalize=\"characters\" "
	"spellcheck=\"false\"></label>"
	"<button type=\"submit\">Connect</button></form>";

static const char FORGET[] = "<h2>Disconnect from this cloud</h2>";

static const char FORGET_OWNER[] =
	"<p>The gateway forgets its cloud: its certificate and its name there, "
	"and what that cloud decided about nodes. Its radio network and its nodes "
	"stay. ";

static const char FORGET_FOLLOWER[] =
	"<p>The gateway forgets its cloud: its certificate and its name there, "
	"and the radio network of the gateway it follows &mdash; that network "
	"stops here, its nodes are no longer known here, and the gateway makes a "
	"network of its own. ";

static const char FORGET_ANY[] =
	"Any cloud in this network can then add the gateway. Remove it in its cloud "
	"first: a cloud that still lists it takes it back at once.</p>";

static const char FORGET_NODES[] =
	"It has nodes: the next cloud, this one too, adds it only once you accept "
	"that cloud on this page, or with a pairing code.</p>";

static const char FORGET_FORM[] =
	"<form method=\"post\" action=\"/forget\">"
	"<button type=\"submit\" class=\"warn\">Disconnect</button></form>";

/* After Disconnect the next cloud needs a person's word: the gateway
 * keeps a network with nodes. */
static bool keeps_nodes(void)
{
	return net_config_role() == NET_CONFIG_OWNER && !join_registry_is_empty();
}

esp_err_t setup_page_offer_send(httpd_req_t *req)
{
	char url[CLOUD_URL_MAX];
	esp_err_t err;

	if (identity_is_enrolled() || !hello_offer(url, sizeof(url))) {
		return ESP_OK;
	}
	err = setup_page_fixed(req, OFFER);
	err = err == ESP_OK ? setup_page_text(req, url) : err;
	err = err == ESP_OK ? setup_page_fixed(req, OFFER_FORM) : err;
	err = err == ESP_OK ? setup_page_text(req, url) : err;
	return err == ESP_OK ? setup_page_fixed(req, OFFER_END) : err;
}

esp_err_t setup_page_cloud_send(httpd_req_t *req)
{
	bool added = identity_is_enrolled();
	esp_err_t err = ESP_OK;

	/* A cloud's address and code while the gateway has no certificate;
	 * the way out of its cloud while it belongs to one — with a
	 * certificate, or still pinned to a cloud that no longer lists it
	 * (then both). */
	if (!added) {
		err = err == ESP_OK ? setup_page_fixed(req, FORM) : err;
	}
	if (added || identity_has_pin()) {
		bool own = net_config_role() == NET_CONFIG_OWNER;

		err = err == ESP_OK ? setup_page_fixed(req, FORGET) : err;
		err = err == ESP_OK ? setup_page_fixed(req, own ? FORGET_OWNER : FORGET_FOLLOWER) : err;
		err = err == ESP_OK ? setup_page_fixed(req, keeps_nodes() ? FORGET_NODES : FORGET_ANY)
				    : err;
		err = err == ESP_OK ? setup_page_fixed(req, FORGET_FORM) : err;
	}
	return err;
}

/* ---- Disconnect ---- */

/* A person lets the gateway go: its certificate, its name and the cloud
 * it belonged to are forgotten (its own network stays, a followed one
 * goes: net_config_role.c), and it says hello again. */
static void run_forget(setup_page_action_t *a, char *note, size_t cap)
{
	bool nodes = keeps_nodes();

	(void)a;
	hello_forget();
	snprintf(note, cap, "This gateway is disconnected from its cloud.%s",
		 nodes ? " It has nodes: the next cloud adds it only once you accept that cloud here."
		       : "");
}

esp_err_t setup_page_on_forget(httpd_req_t *req)
{
	setup_page_action_t *a;

	if (!identity_is_enrolled() && !identity_has_pin()) {
		return setup_page_send(req, "This gateway belongs to no cloud.");
	}
	a = setup_page_action_new(run_forget, "disconnect from the cloud");
	if (a != NULL) {
		snprintf(a->what, sizeof(a->what), "the gateway forgets its cloud%s.",
			 net_config_role() == NET_CONFIG_OWNER
				 ? "; its network and its nodes stay"
				 : ", and the network it follows with its nodes");
	}
	return setup_page_ask(req, a);
}

/* ---- a cloud accepted ---- */

static const char *accept_note(esp_err_t err)
{
	return err == ESP_OK ? "Accepted: that cloud may add this gateway now. Refresh to see how it "
			       "goes."
	       : err == ESP_ERR_INVALID_STATE ? "This gateway belongs to a cloud already."
					      : "That is not a cloud's address.";
}

static void run_accept(setup_page_action_t *a, char *note, size_t cap)
{
	strlcpy(note, accept_note(hello_accept(a->address)), cap);
}

esp_err_t setup_page_on_accept(httpd_req_t *req)
{
	char body[FORM_MAX], address[CLOUD_URL_MAX], offer[CLOUD_URL_MAX];
	setup_page_action_t *a;

	if (identity_is_enrolled() || identity_has_pin()) {
		return setup_page_send(req, accept_note(ESP_ERR_INVALID_STATE));
	}
	if (!setup_page_body(req, body, sizeof(body)) ||
	    httpd_query_key_value(body, "address", address, sizeof(address)) != ESP_OK) {
		return setup_page_send(req, accept_note(ESP_ERR_INVALID_ARG));
	}
	setup_page_form_decode(address);
	if (!hello_offer(offer, sizeof(offer)) || strcmp(offer, address) != 0) {
		return setup_page_send(req, "That cloud does not ask for this gateway any more.");
	}
	a = setup_page_action_new(run_accept, "accept a cloud");
	if (a != NULL) {
		strlcpy(a->address, address, sizeof(a->address));
		snprintf(a->what, sizeof(a->what), "the cloud at %s may add this gateway. It gets the "
			 "network's keys and can change the network.", address);
	}
	return setup_page_ask(req, a);
}

/* ---- a cloud's address and a pairing code ---- */

static const char *pair_note(esp_err_t err)
{
	return err == ESP_OK ? "Asking that cloud with the pairing code. Refresh to see how it goes."
	       : err == ESP_ERR_INVALID_STATE ? "This gateway is added to a cloud already."
					      : "That is not a cloud address and a pairing code this "
						"gateway can use.";
}

static void run_pair(setup_page_action_t *a, char *note, size_t cap)
{
	strlcpy(note, pair_note(hello_pair(a->address, a->secret)), cap);
}

esp_err_t setup_page_on_pair(httpd_req_t *req)
{
	char body[FORM_MAX], address[CLOUD_URL_MAX], code[CODE_MAX] = "";
	setup_page_action_t *a = NULL;
	esp_err_t err = ESP_ERR_INVALID_ARG;

	if (setup_page_body(req, body, sizeof(body)) &&
	    httpd_query_key_value(body, "address", address, sizeof(address)) == ESP_OK &&
	    httpd_query_key_value(body, "code", code, sizeof(code)) == ESP_OK) {
		setup_page_form_decode(address);
		setup_page_form_decode(code);
		err = hello_pair_check(address, code);
	}
	memset(body, 0, sizeof(body));
	if (err == ESP_OK && (a = setup_page_action_new(run_pair, "connect to a cloud")) != NULL) {
		strlcpy(a->address, address, sizeof(a->address));
		strlcpy(a->secret, code, sizeof(a->secret));
		snprintf(a->what, sizeof(a->what), "the gateway asks the cloud at %s to add it, with "
			 "the pairing code. That cloud gets its network's keys.", address);
	}
	memset(code, 0, sizeof(code));
	return err == ESP_OK ? setup_page_ask(req, a) : setup_page_send(req, pair_note(err));
}
