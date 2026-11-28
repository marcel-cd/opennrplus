// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { z } from 'zod';
import { GatewayDetailPage } from '../pages/GatewayDetailPage.js';

// Tab is on the URL so back/forward and shared links reach the right tab.
const SearchSchema = z.object({
  tab: z.enum(['overview', 'security', 'settings']).optional(),
});

export const Route = createFileRoute('/_admin/gateways/$gatewayId')({
  validateSearch: SearchSchema,
  component: () => {
    const { gatewayId } = Route.useParams();
    return <GatewayDetailPage gatewayId={gatewayId} />;
  },
});
