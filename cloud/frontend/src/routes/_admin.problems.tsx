// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { ProblemsPage } from '../pages/home/ProblemsPage.js';

export const Route = createFileRoute('/_admin/problems')({ component: ProblemsPage });
