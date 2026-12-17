// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { AirtimeTab } from '../pages/network/AirtimeTab.js';

export const Route = createFileRoute('/_admin/network/airtime')({ component: AirtimeTab });
