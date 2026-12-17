// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { SecurityTab } from '../pages/network/SecurityTab.js';

export const Route = createFileRoute('/_admin/network/security')({ component: SecurityTab });
