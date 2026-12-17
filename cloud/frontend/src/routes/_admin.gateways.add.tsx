// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { AddGatewayPage } from '../pages/gateways/AddGatewayPage.js';

export const Route = createFileRoute('/_admin/gateways/add')({ component: AddGatewayPage });
