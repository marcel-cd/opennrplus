// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * about — what the node is, to the backend (plan 01 7.1a,
 * doc/node/update.org): an OnrpNodeInfo (proto/mesh-messages_001.proto)
 * with its hardware model (CONFIG_ONRP_NODE_HW_MODEL), the running
 * image's version (the app's VERSION file, as MCUboot has it) and the
 * source it was built from, once after each start and each join. It goes
 * with QoS 1: repeated until the gateway's radio confirmed it, waiting for
 * a link (rule Q1). Only with CONFIG_ONRP_NODE_JOIN (a member); a stub
 * otherwise.
 */

#ifndef ABOUT_H_
#define ABOUT_H_

#if defined(CONFIG_ONRP_NODE_JOIN)

int about_init(void);

#else

static inline int about_init(void)
{
	return 0;
}

#endif

#endif /* ABOUT_H_ */
