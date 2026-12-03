// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createRootRoute, Outlet } from '@tanstack/react-router';

export const Route = createRootRoute({ component: () => <Outlet /> });
