// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createRootRoute, Outlet } from '@tanstack/react-router';

export const Route = createRootRoute({ component: () => <Outlet /> });
