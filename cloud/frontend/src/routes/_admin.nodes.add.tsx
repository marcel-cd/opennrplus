// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { AddNodesPage } from '../pages/nodes/AddNodesPage.js';

export const Route = createFileRoute('/_admin/nodes/add')({ component: AddNodesPage });
