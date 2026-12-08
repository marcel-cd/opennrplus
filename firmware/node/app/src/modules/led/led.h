// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's LED: its join and its link.
 *
 * With the sensor app, the RGB LED (led.c; plan 01 5.3; the Thingy:91 X's
 * pwm-leds: 0 red, 1 green, 2 blue), first match wins:
 *   - joining: blue, blinking 0.5 s on, 0.5 s off;
 *   - joined or associated: green 1 s; a join that ended without: red 1 s;
 *     a member's short button press: white 0.2 s;
 *   - a member searching its network: a yellow flash every second;
 *   - else the operator's colour (OnrpLedSet), off by default.
 * doc/node/sensor-app.org.
 *
 * Without it, with joining, one plain LED (led_gpio.c; alias led0, the
 * DK's LED 1): blinking while a join runs or the member searches its
 * network, on while its link is up. Stubs in the builds without joining.
 */

#ifndef LED_H_
#define LED_H_

#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_JOIN)
int led_init(void);
#else
static inline int led_init(void)
{
	return 0;
}
#endif

#if defined(CONFIG_ONRP_NODE_SENSOR_APP)

/* The operator's colour, 0..255 each; 0, 0, 0 off. Any thread. */
void led_set_user(uint8_t red, uint8_t green, uint8_t blue);

#else

static inline void led_set_user(uint8_t red, uint8_t green, uint8_t blue)
{
	(void)red;
	(void)green;
	(void)blue;
}

#endif

#endif /* LED_H_ */
