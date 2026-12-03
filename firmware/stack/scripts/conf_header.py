# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
"""The settings' defaults as a C header for the plain-C check (plan 4.10).

Zephyr builds get them from Kconfig; the plain-C check compiles the
portable code without Zephyr, so it includes this header instead. Both
come from Kconfig.conf alone: the defaults have one place.

    python conf_header.py <zephyr>/scripts/kconfig Kconfig.conf out.h
"""

import sys

sys.path.insert(0, sys.argv[1])
import kconfiglib  # noqa: E402

kconf = kconfiglib.Kconfig(sys.argv[2], warn_to_stderr=False)
kconf.write_autoconf(sys.argv[3])
