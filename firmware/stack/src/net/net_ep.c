// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The data service's endpoints (TS 103 636-5 6.2.4.2): the ones its app
 * serves, and at a router the join relay's (plan 4.5d-2) whatever the
 * app chose — CoJP to its pledges, the relay endpoint both ways.
 */

#include <onrp/cvg/ep.h>
#include <onrp/net.h>

#include "net_priv.h"

const struct onrp_net_ep *onrp_net_ep_find(const struct onrp_net *n, uint16_t ep)
{
	for (unsigned int i = 0; i < n->n_ep; i++) {
		if (n->ep[i].ep == ep) {
			return &n->ep[i];
		}
	}
	return NULL;
}

bool net_ep_arq(const struct onrp_net *n, uint16_t ep)
{
	const struct onrp_net_ep *e = onrp_net_ep_find(n, ep);

	return e != NULL && e->arq;
}

/* A router serves the relay itself, whatever its app's endpoints. */
static bool router(const struct onrp_net *n)
{
	return !n->sink && n->down != NULL;
}

bool net_ep_tx(const struct onrp_net *n, uint16_t ep)
{
	return onrp_net_ep_find(n, ep) != NULL ||
	       (router(n) && (ep == ONRP_CVG_EP_COJP_RELAY || ep == ONRP_CVG_EP_COJP));
}

bool net_ep_rx(const struct onrp_net *n, uint16_t ep, uint8_t flags)
{
	if ((flags & NET_RX_RELAY) != 0) {
		return ep == ONRP_CVG_EP_COJP; /* a pledge's: the join only (J1) */
	}
	return onrp_net_ep_find(n, ep) != NULL || (router(n) && ep == ONRP_CVG_EP_COJP_RELAY);
}
