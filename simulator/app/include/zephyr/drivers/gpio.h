// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Zephyr's <zephyr/drivers/gpio.h> for an app in the simulator, through
 * a pin's devicetree name (src/app_gpio.c): an output that changes is an
 * event of the simulator ("gpio"); an input takes the value the scenario
 * sets (`gpio <node> <pin> 0|1`), and its callbacks run then, as its
 * interrupt was configured: on the edge asked for, or once when the level
 * asked for is reached; with no interrupt configured, none. Values are
 * logical: 1 is active, a rising edge goes to active. Pins of a port by
 * number are not here.
 */

#ifndef SIM_ZEPHYR_DRIVERS_GPIO_H_
#define SIM_ZEPHYR_DRIVERS_GPIO_H_

#include <stdint.h>

#include <zephyr/device.h>
#include <zephyr/sys/util.h>

typedef uint32_t gpio_flags_t;
typedef uint32_t gpio_port_pins_t;
typedef uint8_t gpio_pin_t;

#define GPIO_INPUT                 BIT(16)
#define GPIO_OUTPUT                BIT(17)
#define GPIO_OUTPUT_INIT_LOW       BIT(18)
#define GPIO_OUTPUT_INIT_HIGH      BIT(19)
#define GPIO_OUTPUT_INIT_LOGICAL   BIT(20)
#define GPIO_OUTPUT_LOW            (GPIO_OUTPUT | GPIO_OUTPUT_INIT_LOW)
#define GPIO_OUTPUT_HIGH           (GPIO_OUTPUT | GPIO_OUTPUT_INIT_HIGH)
#define GPIO_OUTPUT_INACTIVE       (GPIO_OUTPUT_LOW | GPIO_OUTPUT_INIT_LOGICAL)
#define GPIO_OUTPUT_ACTIVE         (GPIO_OUTPUT_HIGH | GPIO_OUTPUT_INIT_LOGICAL)
#define GPIO_DISCONNECTED          0U
#define GPIO_ACTIVE_LOW            BIT(0)
#define GPIO_PULL_UP               BIT(4)
#define GPIO_PULL_DOWN             BIT(5)
#define GPIO_INT_DISABLE           BIT(21)
#define GPIO_INT_EDGE_RISING       BIT(22)
#define GPIO_INT_EDGE_FALLING      BIT(23)
#define GPIO_INT_EDGE_BOTH         (GPIO_INT_EDGE_RISING | GPIO_INT_EDGE_FALLING)
#define GPIO_INT_EDGE_TO_ACTIVE    GPIO_INT_EDGE_RISING
#define GPIO_INT_EDGE_TO_INACTIVE  GPIO_INT_EDGE_FALLING
#define GPIO_INT_LEVEL_ACTIVE      BIT(24)
#define GPIO_INT_LEVEL_INACTIVE    BIT(25)

extern const struct device z_sim_gpio_port;

struct gpio_dt_spec {
	const struct device *port;
	gpio_pin_t pin;
	gpio_flags_t dt_flags;
	const char *name; /* the simulator's: the pin's devicetree name */
};

#define GPIO_DT_SPEC_GET(node_id, prop)  {.port = &z_sim_gpio_port, .name = (node_id)}
#define GPIO_DT_SPEC_GET_OR(node_id, prop, default_value) GPIO_DT_SPEC_GET(node_id, prop)
#define GPIO_DT_SPEC_GET_BY_IDX(node_id, prop, idx) GPIO_DT_SPEC_GET(node_id, prop)

struct gpio_callback;
typedef void (*gpio_callback_handler_t)(const struct device *port, struct gpio_callback *cb,
					gpio_port_pins_t pins);

struct gpio_callback {
	struct gpio_callback *next;
	gpio_callback_handler_t handler;
	gpio_port_pins_t pin_mask;
	const char *z_sim_pin; /* the simulator's: its pin's name; NULL any pin */
};

static inline void gpio_init_callback(struct gpio_callback *cb, gpio_callback_handler_t handler,
				      gpio_port_pins_t pin_mask)
{
	cb->handler = handler;
	cb->pin_mask = pin_mask;
	cb->z_sim_pin = NULL;
}

static inline int gpio_is_ready_dt(const struct gpio_dt_spec *spec)
{
	return spec->port != 0;
}

int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, gpio_flags_t extra_flags);
int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value);
int gpio_pin_get_dt(const struct gpio_dt_spec *spec);
int gpio_pin_toggle_dt(const struct gpio_dt_spec *spec);
int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *spec, gpio_flags_t flags);
/* A callback added here runs for any input's interrupt; through
 * gpio_add_callback_dt() only for its pin's. */
int gpio_add_callback(const struct device *port, struct gpio_callback *callback);
int gpio_remove_callback(const struct device *port, struct gpio_callback *callback);

static inline int gpio_add_callback_dt(const struct gpio_dt_spec *spec,
				       struct gpio_callback *callback)
{
	int err = gpio_add_callback(spec->port, callback);

	callback->z_sim_pin = err == 0 ? spec->name : NULL;
	return err;
}

#endif /* SIM_ZEPHYR_DRIVERS_GPIO_H_ */
