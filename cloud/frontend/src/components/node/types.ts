// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway, NetworkConfigView } from '@opennrplus/shared';
import type { Section } from '../../lib/diag.js';
import type { NodeView } from '../../lib/nodes.js';

/** What a node's live cards read: its round, the radio's view of it. */
export interface NodeLiveProps {
  node: NodeView;
  live: DiagLive | undefined;
  /** The gateway radio's `child` section of this node. */
  child: Section | undefined;
  gateway: Gateway | undefined;
  net: NetworkConfigView | undefined;
}
