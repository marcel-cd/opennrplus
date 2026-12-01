// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { RegisteredNodesPage } from '../pages/RegisteredNodesPage.js';

export const Route = createFileRoute('/_admin/registered-nodes')({
  component: RegisteredNodesPage,
});
