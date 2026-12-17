// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `event` — as a short press of the button (bench: an event without
 * hands): through the events' outbox while joined (outbox.h).
 */

#include <zephyr/shell/shell.h>

#include "events.h"

static int cmd_event(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	tyBusPublish(APP_EVENT_BUTTON, NULL, 0);
	shell_print(sh, "a button press: through the events' outbox while joined");
	return 0;
}

SHELL_CMD_REGISTER(event, NULL, "as a short press of the button (bench)", cmd_event);
