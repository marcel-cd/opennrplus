// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { MacConfig } from '@opennrplus/shared';
import type { KeyText } from './keys.js';

/** The mesh settings in plain words (doc/stack/mesh.org). */
export const MESH_TEXTS: { [F in keyof NonNullable<MacConfig['mesh']>]?: KeyText } = {
  routersPerParent: {
    label: 'Routers per parent',
    help: 'How many of its children a parent — the gateway or a router — may make routers. 0: no routers, every node is a child of the gateway. Above 0, the random access window comes every 5, 10, 15 … frames.',
  },
  routerMaxCost: {
    label: 'Router only up to cost',
    help: 'A node offers to route only while its own path to the gateway costs at most this.',
  },
  cost: {
    label: 'Path cost',
    help: 'What a path costs: the quality of its links, or its hops.',
  },
  routerIdleS: {
    label: 'Router without children stops after',
    unit: 's',
    help: 'A router that has had no child for this long becomes an ordinary node again.',
  },
  orphanHoldS: {
    label: 'Router keeps its children for',
    unit: 's',
    help: 'A router that lost its own parent keeps its children this long while it looks for a new parent, then lets them go.',
  },
  searchPauseMaxS: {
    label: 'Longest pause between searches',
    unit: 's',
    help: 'A node that finds no parent searches again after a pause that doubles each time, up to this. Shorter: back sooner after an outage; longer: less battery. 0: no pause.',
  },
  scanIntervalS: {
    label: 'Router looks for a better parent within',
    unit: 's',
    help: 'A router listens on every channel within this time for a better parent. 0: never.',
  },
  moveGain: {
    label: 'Router moves for a gain over',
    help: 'A router moves to another parent at once when its path through it costs less by more than this.',
  },
  moveAfterS: {
    label: 'Router moves for any gain after',
    unit: 's',
    help: 'A router moves when its path through another parent has cost less for this long.',
  },
  sourceRouting: {
    label: 'Paths to nodes',
    help: '1: every node registers its path with the gateway, and a message to a node goes along it. 0: a message to a node goes to every router.',
  },
  srValidityS: {
    label: 'A path registration holds',
    unit: 's',
    help: 'A node registers its path to the gateway again before this runs out.',
  },
  channelLeadS: {
    label: 'Channel change announced',
    unit: 's',
    help: 'A gateway or router announces a change of its channel this long before it changes.',
  },
};
