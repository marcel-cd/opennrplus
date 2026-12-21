# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

# The nRF91's peripherals share addresses (flash-controller and kmu at
# 0x39000, power and clock at 0x5000): no warning for those.
list(APPEND EXTRA_DTC_FLAGS "-Wno-unique_unit_address_if_enabled")
