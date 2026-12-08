// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity — the product's part of the device's identity: the serial's
 * format on its label and the hardware model the cloud knows it by. The
 * identity itself — EUI-64, key pair, the serial stored — is the stack's
 * (<onrp/node_id.h>, plan 4.5n; doc/node/identity.org).
 */

#ifndef IDENTITY_H_
#define IDENTITY_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/node_id.h>

/* "DNR-" and up to 12 of A-Z, 0-9 (the label). */
bool identity_serial_valid(const char *s);
/* This board's number (CONFIG_ONRP_NODE_HW_MODEL,
 * cloud/packages/shared/src/entities/hw-models.ts). */
uint8_t identity_hw_model(void);

#endif /* IDENTITY_H_ */
