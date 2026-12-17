// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { OverviewTab } from '../pages/network/OverviewTab.js';

export const Route = createFileRoute('/_admin/network/')({ component: OverviewTab });
