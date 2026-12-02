// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { NetworkPage } from '../pages/NetworkPage.js';

export const Route = createFileRoute('/_admin/network')({
  component: NetworkPage,
});
