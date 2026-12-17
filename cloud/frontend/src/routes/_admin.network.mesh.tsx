// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { MeshTab } from '../pages/network/MeshTab.js';

export const Route = createFileRoute('/_admin/network/mesh')({ component: MeshTab });
