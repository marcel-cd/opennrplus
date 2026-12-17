// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { NodePage } from '../pages/nodes/NodePage.js';

export const Route = createFileRoute('/_admin/nodes/$nodeId')({
  component: () => {
    const { nodeId } = Route.useParams();
    return <NodePage nodeId={nodeId} />;
  },
});
