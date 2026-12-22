// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `modem_update` — Nordic's modem firmware over the radio's console, in
 * place of a J-Link (firmware/tools/modem_update.py on the PC, `make
 * radio-modem-update`). By cable only (rule O2).
 *
 * The command stops the network, puts the modem into its bootloader and
 * takes the console over: from then on it carries frames, one at a time,
 * each answered before the next, until the restart.
 *
 *   frame    'M' 'U' type seq addr(4) len(2) 0(2) data(len) crc32(4),
 *            little endian, the CRC over all before it
 *   answer   a line "#mu <seq> <result>[ <hex>]": 0 or a negative errno
 *
 *   B  data          a piece of the modem's bootloader (the package's first
 *                    segment)
 *   A                the pieces since the last A are complete
 *   V  data          the package's manifest: the modem checks its signature,
 *                    before anything of the old firmware is erased
 *   F  addr, data    a piece of the firmware
 *   D  addr, end(4)  the SHA-256 of a range of the modem's flash
 *   R                restart
 *
 * The answer to the last frame is kept: a frame that comes again (its
 * answer was lost) is answered again, not written again. Interrupted, the
 * modem has no firmware: the radio starts without its PHY, its shell runs,
 * and the update is started again.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/reboot.h>

#include <modem/nrf_modem_lib.h>
#include <nrf_modem.h>
#include <nrf_modem_bootloader.h>

#include <onrp/node.h>
#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "gw_mac.h"

#define HEAD_LEN     12U
#define DATA_MAX     384U /* more than the manifest */
#define CRC_LEN      4U
#define FRAME_GAP_MS 500 /* a longer pause inside a frame: it is dropped */
#define CTRL_C       0x03

/* The shell's thread also prints the log: a frame that arrives meanwhile
 * waits in the console's receive buffer, whole. */
BUILD_ASSERT(CONFIG_SHELL_BACKEND_SERIAL_RX_RING_BUFFER_SIZE >= HEAD_LEN + DATA_MAX + CRC_LEN);

static uint8_t frame[HEAD_LEN + DATA_MAX + CRC_LEN] __aligned(4);
static size_t have;
static int64_t last_rx;
static int last_seq = -1;
static int last_result;
static struct nrf_modem_bootloader_digest digest;
static bool with_digest;

static void answer(const struct shell *sh, uint8_t seq, int result)
{
	char hex[2 * sizeof(digest) + 1] = "";

	if (with_digest && result == 0) {
		(void)bin2hex((const uint8_t *)&digest, sizeof(digest), hex, sizeof(hex));
	}
	shell_print(sh, "\n#mu %u %d %s", seq, result, hex);
}

static void restart(const struct shell *sh)
{
	shell_print(sh, "restarting");
	k_msleep(100); /* the line goes out */
	sys_reboot(SYS_REBOOT_COLD);
}

static int run(uint8_t type, uint32_t addr, uint8_t *data, size_t len)
{
	switch (type) {
	case 'B':
		return nrf_modem_bootloader_bl_write(data, len);
	case 'A':
		return nrf_modem_bootloader_update();
	case 'V':
		return nrf_modem_bootloader_verify(data, len);
	case 'F':
		return nrf_modem_bootloader_fw_write(addr, data, len);
	case 'D': {
		if (len != sizeof(uint32_t)) {
			return -EINVAL;
		}
		struct nrf_modem_bootloader_fw_segment seg = {
			.start_addr = addr,
			.end_addr = sys_get_le32(data),
		};

		with_digest = true;
		return nrf_modem_bootloader_digest(&seg, 1, &digest);
	}
	default:
		return -ENOTSUP;
	}
}

static void frame_done(const struct shell *sh, size_t len)
{
	uint8_t type = frame[2], seq = frame[3];

	if (crc32_ieee(frame, HEAD_LEN + len) != sys_get_le32(&frame[HEAD_LEN + len])) {
		shell_print(sh, "\n#mu %u %d", seq, -EBADMSG);
		return;
	}
	if (type == 'R') {
		answer(sh, seq, 0);
		restart(sh);
	}
	if (seq != last_seq) {
		with_digest = false;
		last_result = run(type, sys_get_le32(&frame[4]), &frame[HEAD_LEN], len);
		last_seq = seq;
	}
	answer(sh, seq, last_result);
}

/* Every octet of the console, in the shell's thread: a write to the modem
 * blocks it, and the PC waits for the answer. */
static void on_rx(const struct shell *sh, uint8_t *data, size_t n, void *user)
{
	int64_t now = k_uptime_get();

	ARG_UNUSED(user);
	if (have > 0 && now - last_rx > FRAME_GAP_MS) {
		have = 0;
	}
	for (size_t i = 0; i < n; i++) {
		if (have == 0 && data[i] == CTRL_C) {
			restart(sh);
		}
		if ((have == 0 && data[i] != 'M') || (have == 1 && data[i] != 'U')) {
			have = 0;
			continue;
		}
		frame[have++] = data[i];
		if (have < HEAD_LEN) {
			continue;
		}

		size_t len = sys_get_le16(&frame[8]);

		if (len > DATA_MAX) {
			have = 0;
		} else if (have == HEAD_LEN + len + CRC_LEN) {
			have = 0;
			frame_done(sh, len);
		}
	}
	last_rx = k_uptime_get();
}

/* The modem off, whatever state the start left it in: a modem without a
 * valid firmware never came up, or only half. */
static int modem_off(void)
{
	(void)onrp_node_stop(gw_mac_node());
	(void)onrp_phy_power_set(onrp_phy_nrf91(), ONRP_PHY_POWER_OFF);
	return nrf_modem_is_initialized() ? nrf_modem_lib_shutdown() : 0;
}

static int cmd_modem_update(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	int err = modem_off();

	if (err) {
		shell_error(sh, "the modem does not switch off (%d)", err);
		return err;
	}
	err = nrf_modem_lib_bootloader_init();
	if (err) {
		shell_error(sh, "the modem's bootloader does not start (%d)", err);
		return err;
	}
	have = 0;
	last_seq = -1;
	shell_set_bypass(sh, on_rx, NULL);
	shell_print(sh, "\n#mu ready %u (Ctrl-C: restart)", DATA_MAX);
	return 0;
}

SHELL_CMD_REGISTER(modem_update, NULL,
		   "Take Nordic's modem firmware over this console "
		   "(make radio-modem-update); stops the network",
		   cmd_modem_update);
