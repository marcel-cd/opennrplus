// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* identity — see identity.h. */

#include <string.h>

#include "identity.h"

bool identity_serial_valid(const char *s)
{
	static const char prefix[] = "DNR-";
	size_t n = strlen(s), p = sizeof(prefix) - 1U;

	if (n <= p || n > ONRP_NODE_SERIAL_MAX || strncmp(s, prefix, p) != 0) {
		return false;
	}
	for (size_t i = p; i < n; i++) {
		if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) {
			return false;
		}
	}
	return true;
}

uint8_t identity_hw_model(void)
{
	/* cloud/packages/shared/src/entities/hw-models.ts */
#if defined(CONFIG_BOARD_THINGY91X)
	return 64U; /* Node-Thingy91X */
#elif defined(CONFIG_BOARD_NRF9151DK)
	return 65U; /* Node-nRF9151DK */
#else
	return 0U;
#endif
}
