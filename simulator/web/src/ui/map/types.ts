// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A node as the map draws it: from the scenario's lines, and during and
// after a run with what the run says of it.

export interface MapNode {
  name: string;
  x: number; // m
  y: number;
  sink: boolean;
  sleepy: boolean;
  mayRoute: boolean;
  later: boolean; // added while the network runs
  run?: {
    on: boolean;
    linked: boolean;
    router: boolean;
    parent: string;
    rssi: number;
  };
}
