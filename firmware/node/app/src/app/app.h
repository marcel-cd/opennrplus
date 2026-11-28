// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

#ifndef APP_APP_H_
#define APP_APP_H_

struct onrp_phy;

/* Composition root: init every module, then bring up the radio. */
int app_init(void);

/* The radio this firmware runs on (the PHY backend chosen in app.c). */
struct onrp_phy *app_phy(void);

#endif /* APP_APP_H_ */
