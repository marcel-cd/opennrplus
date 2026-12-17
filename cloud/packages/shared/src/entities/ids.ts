// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

export const UserId = z.string().uuid().brand<'UserId'>();
export type UserId = z.infer<typeof UserId>;

export const DeviceId = z.string().uuid().brand<'DeviceId'>();
export type DeviceId = z.infer<typeof DeviceId>;

export const GatewayId = z.string().uuid().brand<'GatewayId'>();
export type GatewayId = z.infer<typeof GatewayId>;

// Node serial as printed on the device and sent in the roster, e.g.
// `DNR-000123` (prefix decided 2026-11-28).
export const DeviceCode = z.string().regex(/^DNR-[A-Z0-9]{1,12}$/);

// Gateway codes as the host reports them (`tb/<code>/…`), e.g. `GW-01`.
export const GatewayCode = z.string().regex(/^GW-[0-9A-Za-z]{2,12}$/);

// EUI-64 as 16 lowercase hex chars — the `<eui64>` topic segment and the
// node registry key.
export const Eui64Hex = z.string().regex(/^[0-9a-f]{16}$/, '16 lowercase hex chars (8 bytes)');
export type Eui64Hex = z.infer<typeof Eui64Hex>;
