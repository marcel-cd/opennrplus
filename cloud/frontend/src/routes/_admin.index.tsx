// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute, redirect } from '@tanstack/react-router';

export const Route = createFileRoute('/_admin/')({
  beforeLoad: () => {
    throw redirect({ to: '/gateways' });
  },
});
