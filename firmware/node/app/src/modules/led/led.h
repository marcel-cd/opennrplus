// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The RGB LED (plan 01 5.3; the Thingy:91 X's pwm-leds: 0 red, 1 green,
 * 2 blue), first match wins:
 *   - joining: blue, blinking 0.5 s on, 0.5 s off;
 *   - joined or associated: green 1 s; a join that ended without: red 1 s;
 *     a member's short button press: white 0.2 s;
 *   - a member searching its network: a yellow flash every second;
 *   - else the operator's colour (OnrpLedSet), off by default.
 * doc/node/sensor-app.org. Only with CONFIG_ONRP_NODE_SENSOR_APP; stubs
 * otherwise.
 */

#ifndef LED_H_
#define LED_H_

#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_SENSOR_APP)

int led_init(void);
/* The operator's colour, 0..255 each; 0, 0, 0 off. Any thread. */
void led_set_user(uint8_t red, uint8_t green, uint8_t blue);

#else

static inline int led_init(void)
{
	return 0;
}

static inline void led_set_user(uint8_t red, uint8_t green, uint8_t blue)
{
	(void)red;
	(void)green;
	(void)blue;
}

#endif

#endif /* LED_H_ */
