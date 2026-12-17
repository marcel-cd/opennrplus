// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive, Gateway, NetworkConfigView } from '@opennrplus/shared';
import type { Section } from '../../lib/diag.js';
import type { NodeView } from '../../lib/nodes.js';
import type { Uplink } from '../../lib/uplink.js';

/** What a node's live cards read: its round, the radio's view of it. */
export interface NodeLiveProps {
  node: NodeView;
  live: DiagLive | undefined;
  /** Its parent's `child` section of this node (lib/uplink.ts). */
  child: Section | undefined;
  /** The gateway its data comes through. */
  gateway: Gateway | undefined;
  net: NetworkConfigView | undefined;
  /** Its parent and the link to it; its hops to the gateway (live). */
  up: Uplink;
  hops: number | null;
  /** A router: it reports its cell (live `cell`). */
  routes: boolean;
  /** The nodes that report it as their parent. */
  kids: { id: string; name: string }[];
}
