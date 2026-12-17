// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The results of a run, gathered from its events as they come: each
// `report` (its nodes, findings and channels, then its summary; the limits
// of the `expect` lines after it), each `state`, and the lines the engine
// refused, with the line they came from.

import type { Channel, Ev, Expect, Finding, NodeResult, NodeState, Summary } from './events';

export interface Report {
  t: number; // ms when it was written
  summary: Summary;
  nodes: NodeResult[];
  findings: Finding[];
  channels: Channel[];
  limits: Expect[];
}

export interface Snapshot {
  t: number;
  nodes: NodeState[];
}

export interface LineErr {
  line: number; // in the scenario, or in the settings file
  settings: boolean;
  s: string;
}

export interface Outcome {
  reports: Report[];
  states: Snapshot[];
  errs: LineErr[];
  limits: Expect[]; // `expect` before any report
  events: number;
}

export const emptyOutcome = (): Outcome => ({
  reports: [],
  states: [],
  errs: [],
  limits: [],
  events: 0,
});

/** Gathers the results; outcome() gives them as they stand. */
export class Gather {
  private o = emptyOutcome();
  private nodes: NodeResult[] = [];
  private findings: Finding[] = [];
  private channels: Channel[] = [];
  private state: NodeState[] = [];

  add(evs: Ev[], from: { line: number; settings: boolean }): void {
    for (const e of evs) {
      this.o.events++;
      switch (e.ev) {
        case 'result':
          this.nodes.push(e);
          break;
        case 'finding':
          this.findings.push(e);
          break;
        case 'channel':
          this.channels.push(e);
          break;
        case 'summary':
          this.o.reports.push({
            t: e.t,
            summary: e,
            nodes: this.nodes,
            findings: this.findings,
            channels: this.channels,
            limits: [],
          });
          this.nodes = [];
          this.findings = [];
          this.channels = [];
          break;
        case 'expect': {
          const last = this.o.reports[this.o.reports.length - 1];
          (last ? last.limits : this.o.limits).push(e);
          break;
        }
        case 'node':
          this.state.push(e);
          break;
        case 'net':
          this.o.states.push({ t: e.t, nodes: this.state });
          this.state = [];
          break;
        case 'err':
          this.o.errs.push({ line: from.line, settings: from.settings, s: e.s });
          break;
        default:
          break;
      }
    }
  }

  /** A copy that React can hold: new arrays where something changed. */
  outcome(): Outcome {
    return {
      ...this.o,
      reports: this.o.reports.slice(),
      states: this.o.states.slice(),
      errs: this.o.errs.slice(),
      limits: this.o.limits.slice(),
    };
  }
}

/** Did every limit hold? null: there are none. */
export function limitsHeld(o: Outcome): boolean | null {
  const all = [...o.limits, ...o.reports.flatMap((r) => r.limits)];
  return all.length === 0 ? null : all.every((l) => l.ok);
}
