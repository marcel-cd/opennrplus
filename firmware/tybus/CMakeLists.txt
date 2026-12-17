# SPDX-FileCopyrightText: Copyright 2025-2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_TYBUS)
  zephyr_include_directories(include)
  zephyr_library()
  zephyr_library_sources(
    src/tybus.c
    src/scheduler_zephyr.c
  )
endif()
