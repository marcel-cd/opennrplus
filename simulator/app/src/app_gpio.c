// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The pins of an app in the simulator (<zephyr/drivers/gpio.h>), by their
 * devicetree name: an output that changes goes to the engine (an event);
 * an input has the value the scenario set, and the callbacks for it run
 * when that matches the interrupt configured for it (an edge, or a level
 * reached), as on a board.
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <zephyr/drivers/gpio.h>

#include "app_priv.h"

#define PINS 32

const struct device z_sim_gpio_port = {.name = "gpio"};

struct pin {
	const char *name;
	int value;
	gpio_flags_t irq; /* the interrupt configured: GPIO_INT_EDGE_*, _LEVEL_* */
};

static struct pin pins[PINS];
static struct gpio_callback *callbacks;

/* The pin of that name; a new one with make (the name: the app's, it
 * stays). */
static struct pin *find(const char *name, bool make)
{
	for (int i = 0; i < PINS; i++) {
		if (pins[i].name == NULL) {
			if (!make) {
				return NULL;
			}
			pins[i].name = name;
			return &pins[i];
		}
		if (strcmp(pins[i].name, name) == 0) {
			return &pins[i];
		}
	}
	return NULL;
}

static int set(const char *name, int value, bool always)
{
	struct pin *p = find(name, true);

	if (p == NULL) {
		return -ENOMEM;
	}
	value = value != 0;
	if (always || p->value != value) {
		p->value = value;
		z_sim_host->gpio(z_sim_host->ctx, p->name, value);
	}
	return 0;
}

int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, gpio_flags_t extra_flags)
{
	gpio_flags_t f = spec->dt_flags | extra_flags;

	if ((f & GPIO_OUTPUT) != 0U) {
		return set(spec->name, (f & GPIO_OUTPUT_INIT_HIGH) != 0U, true);
	}
	return find(spec->name, true) != NULL ? 0 : -ENOMEM;
}

int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value)
{
	return set(spec->name, value, false);
}

int gpio_pin_get_dt(const struct gpio_dt_spec *spec)
{
	const struct pin *p = find(spec->name, true);

	return p != NULL ? p->value : -ENOMEM;
}

int gpio_pin_toggle_dt(const struct gpio_dt_spec *spec)
{
	const struct pin *p = find(spec->name, true);

	return p != NULL ? set(spec->name, !p->value, false) : -ENOMEM;
}

int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *spec, gpio_flags_t flags)
{
	struct pin *p = find(spec->name, true);

	if (p == NULL) {
		return -ENOMEM;
	}
	p->irq = (flags & GPIO_INT_DISABLE) != 0U
			 ? 0U
			 : flags & (GPIO_INT_EDGE_BOTH | GPIO_INT_LEVEL_ACTIVE | GPIO_INT_LEVEL_INACTIVE);
	return 0;
}

int gpio_add_callback(const struct device *port, struct gpio_callback *callback)
{
	(void)port;
	(void)gpio_remove_callback(port, callback);
	callback->next = callbacks;
	callbacks = callback;
	return 0;
}

int gpio_remove_callback(const struct device *port, struct gpio_callback *callback)
{
	(void)port;
	for (struct gpio_callback **p = &callbacks; *p != NULL; p = &(*p)->next) {
		if (*p == callback) {
			*p = callback->next;
			return 0;
		}
	}
	return -EINVAL;
}

int z_sim_gpio_input(const char *name, int value)
{
	struct pin *p = find(name, false); /* one the app named */

	if (p == NULL) {
		return -ENOENT;
	}
	if (p->value == (value != 0)) {
		return 0;
	}
	p->value = value != 0;
	/* A level interrupt fires once here: the scenario's value holds until
	 * it sets another, where a board would fire again and again. */
	gpio_flags_t want = p->value != 0 ? GPIO_INT_EDGE_RISING | GPIO_INT_LEVEL_ACTIVE
					  : GPIO_INT_EDGE_FALLING | GPIO_INT_LEVEL_INACTIVE;

	if ((p->irq & want) == 0U) {
		return 0;
	}
	for (struct gpio_callback *cb = callbacks, *next; cb != NULL; cb = next) {
		next = cb->next;
		if (cb->z_sim_pin == NULL || strcmp(cb->z_sim_pin, p->name) == 0) {
			cb->handler(&z_sim_gpio_port, cb, cb->pin_mask);
		}
	}
	return 0;
}
