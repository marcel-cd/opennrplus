// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Fragment } from 'react';

/** A vertex's facts as label / value pairs (lib/mesh-text.ts vertexFacts). */
export function MeshFacts({ facts }: { facts: [string, string][] }) {
  return (
    <dl className="mesh-facts">
      {facts.map(([k, v]) => (
        <Fragment key={k}>
          <dt>{k}</dt>
          <dd>{v}</dd>
        </Fragment>
      ))}
    </dl>
  );
}
