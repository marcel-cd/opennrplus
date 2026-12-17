// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Above the map: what a click on the ground does (select, or add a node of
// a kind); below it, what its marks mean.

import { useId } from 'react';

export interface AddChoice {
  id: string; // a kind's name, `sink` for the gateway
  label: string;
}

interface BarProps {
  choices: AddChoice[];
  adding: string | null;
  lastKind: string;
  setAdding: (kind: string | null) => void;
  note: string | null;
}

export function MapBar({ choices, adding, lastKind, setAdding, note }: BarProps) {
  const kindId = useId();
  const kind = adding ?? lastKind;
  return (
    <div className="map-bar">
      <fieldset className="tool" aria-label="A click on the map">
        <button
          type="button"
          aria-pressed={adding === null}
          onClick={() => setAdding(null)}
          title="Click a node to select it (Esc)"
        >
          Select
        </button>
        <button
          type="button"
          aria-pressed={adding !== null}
          onClick={() => setAdding(kind)}
          title="Click the map to add a node"
        >
          Add a node
        </button>
      </fieldset>
      <label htmlFor={kindId} className="inline-label">
        of the kind
      </label>
      <select id={kindId} value={kind} onChange={(e) => setAdding(e.target.value)}>
        {choices.map((c) => (
          <option key={c.id} value={c.id}>
            {c.label}
          </option>
        ))}
      </select>
      {note ? <span className="map-note">{note}</span> : null}
    </div>
  );
}

export function Legend({ run }: { run: boolean }) {
  return (
    <ul className="legend" aria-label="What the map shows">
      <li>
        <svg width="16" height="16" aria-hidden="true">
          <rect className="lg-sink" x="2" y="2" width="12" height="12" rx="2" />
        </svg>
        gateway
      </li>
      <li>
        <svg width="16" height="16" aria-hidden="true">
          <circle className="lg-node" cx="8" cy="8" r="5.5" />
        </svg>
        node that may route
      </li>
      <li>
        <svg width="16" height="16" aria-hidden="true">
          <circle className="lg-slot" cx="8" cy="8" r="5.5" />
        </svg>
        slot only
      </li>
      <li>
        <svg width="16" height="16" aria-hidden="true">
          <circle className="lg-sleepy" cx="8" cy="8" r="5.5" />
        </svg>
        sleeping
      </li>
      {run ? (
        <>
          <li>
            <svg width="16" height="16" aria-hidden="true">
              <circle className="lg-router" cx="8" cy="8" r="6.5" />
              <circle className="lg-node" cx="8" cy="8" r="3.5" />
            </svg>
            router
          </li>
          <li>
            <svg width="16" height="16" aria-hidden="true">
              <circle className="lg-unlinked" cx="8" cy="8" r="5.5" />
            </svg>
            no link
          </li>
          <li>
            <svg width="16" height="16" aria-hidden="true">
              <circle className="lg-off" cx="8" cy="8" r="5.5" />
            </svg>
            off
          </li>
          <li className="lg-links">
            link to its parent, signal above the noise:
            <span className="m-good">≥ 20 dB</span>
            <span className="m-fair">10–20 dB</span>
            <span className="m-weak">≤ 10 dB, the edge of reach</span>
          </li>
        </>
      ) : null}
    </ul>
  );
}
