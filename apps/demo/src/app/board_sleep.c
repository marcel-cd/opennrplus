// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * board_sleep — put board parts the firmware doesn't use into their
 * lowest state, once at boot.
 *
 * External SPI NOR flash (nRF9151 DK: GD25WB256 on spi3, devicetree label
 * gd25wb256): unused. Left alone, its pins float and it draws tens of µA
 * from the measured supply. We send it Deep Power-Down (0xB9) by driving
 * the SPI pins directly — no SPI or GPIO driver, so nothing else gets
 * switched on — then keep chip select high and SCK / MOSI low. Pins come
 * from the devicetree; without the node this does nothing.
 *
 * A build that runs the flash's driver (the update's store, CONFIG_SPI_NOR
 * with the node enabled in apps/boards/nrf9151dk_nrf9151_ns.overlay) leaves it
 * to the driver: device runtime PM keeps it in deep power-down between
 * accesses, and these pins are the SPI driver's.
 */

#include <zephyr/devicetree.h>
#include <zephyr/dt-bindings/pinctrl/nrf-pinctrl.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include <hal/nrf_gpio.h>
#include <zephyr/drivers/spi.h>

#include "board_sleep.h"

#define FLASH_NODE DT_NODELABEL(gd25wb256)

/* The flash is ours, not a driver's. */
#define FLASH_BY_HAND                                                             \
	(DT_NODE_EXISTS(FLASH_NODE) &&                                            \
	 !(DT_NODE_HAS_STATUS_OKAY(FLASH_NODE) && IS_ENABLED(CONFIG_SPI_NOR)))

#if FLASH_BY_HAND

#define SPI_NODE      DT_BUS(FLASH_NODE)
#define PINCTRL_STATE DT_PINCTRL_BY_NAME(SPI_NODE, default, 0)

/* Chip select: the bus's cs-gpios entry for this device. */
#define CS_PIN                                                                    \
	(DT_PROP(DT_SPI_DEV_CS_GPIOS_CTLR(FLASH_NODE), port) * 32 +                \
	 DT_SPI_DEV_CS_GPIOS_PIN(FLASH_NODE))

/* All psels of the bus's default pinctrl state. */
#define PSEL_ENTRY(node, prop, idx) DT_PROP_BY_IDX(node, prop, idx),
#define GROUP_PSELS(group)          DT_FOREACH_PROP_ELEM(group, psels, PSEL_ENTRY)

static const uint32_t spi_psels[] = {DT_FOREACH_CHILD(PINCTRL_STATE, GROUP_PSELS)};

/* JEDEC Deep Power-Down. */
#define CMD_DPD 0xB9

/* t-enter-dpd from the devicetree is in ns. */
#define T_ENTER_DPD_US (DT_PROP_OR(FLASH_NODE, t_enter_dpd, 3000) / 1000 + 1)

static int spi_pin(uint32_t fun)
{
	for (size_t i = 0; i < ARRAY_SIZE(spi_psels); i++) {
		if (((spi_psels[i] >> NRF_FUN_POS) & NRF_FUN_MSK) == fun) {
			return (spi_psels[i] >> NRF_PIN_POS) & NRF_PIN_MSK;
		}
	}
	return -1;
}

static void flash_dpd(void)
{
	int sck = spi_pin(NRF_FUN_SPIM_SCK);
	int mosi = spi_pin(NRF_FUN_SPIM_MOSI);
	uint32_t cs = CS_PIN;

	if (sck < 0 || mosi < 0) {
		return;
	}

	/* Levels first, then outputs: no glitch on chip select. */
	nrf_gpio_pin_set(cs);
	nrf_gpio_cfg_output(cs);
	nrf_gpio_pin_clear(sck);
	nrf_gpio_cfg_output(sck);
	nrf_gpio_pin_clear(mosi);
	nrf_gpio_cfg_output(mosi);
	k_busy_wait(1);

	/* SPI mode 0, MSB first; far below any clock limit. */
	nrf_gpio_pin_clear(cs);
	k_busy_wait(1);
	for (int bit = 7; bit >= 0; bit--) {
		nrf_gpio_pin_write(mosi, (CMD_DPD >> bit) & 1);
		k_busy_wait(1);
		nrf_gpio_pin_set(sck);
		k_busy_wait(1);
		nrf_gpio_pin_clear(sck);
	}
	nrf_gpio_pin_clear(mosi);
	k_busy_wait(1);
	nrf_gpio_pin_set(cs);
	k_busy_wait(T_ENTER_DPD_US);

	/* Stay as is: CS high (deselected), SCK / MOSI low — no input of
	 * the flash floats. */
}

#endif /* FLASH_BY_HAND */

void board_sleep(void)
{
#if FLASH_BY_HAND
	flash_dpd();
#endif
}
