// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The parts of the mac_sec target (fuzz_mac_sec.c). */

#ifndef ONRP_FUZZ_MAC_SEC_H_
#define ONRP_FUZZ_MAC_SEC_H_

#include "fuzz_common.h"

/* The input as a series of steps on a link's counters (mac_sec_ctr.c). */
void mac_sec_counters(struct fuzz_in *in);

#endif /* ONRP_FUZZ_MAC_SEC_H_ */
