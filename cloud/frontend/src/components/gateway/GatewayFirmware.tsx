// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { Card, Fact, Facts } from '../ui/Page.js';
import { GatewayUpdateState } from '../updates/GatewayUpdateRows.js';

/** What its host and radio run, from its status, and its last update. */
export function GatewayFirmware({ g }: { g: Gateway }) {
  return (
    <Card
      title="Firmware"
      hint="One gateway image carries both: the host keeps its radio at the image it brought."
    >
      <Facts>
        <Fact k="Host">
          <span className="mono">{g.firmware ?? '—'}</span>
        </Fact>
        <Fact k="Radio">
          <span className="mono">{g.radioFirmware ?? '—'}</span>
        </Fact>
        <Fact k="Last update">
          <GatewayUpdateState g={g} />
        </Fact>
      </Facts>
      <Link to="/updates">Update it</Link>
    </Card>
  );
}
