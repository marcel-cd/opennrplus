// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { GatewayPage } from '../pages/gateways/GatewayPage.js';

export const Route = createFileRoute('/_admin/gateways/$gatewayId')({
  component: () => {
    const { gatewayId } = Route.useParams();
    return <GatewayPage gatewayId={gatewayId} />;
  },
});
