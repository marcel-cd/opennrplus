// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { bool, hostReset, num, sec, str } from '../../lib/diag.js';
import { dur } from '../../lib/format.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';

/** The ESP32: join server, the link to the radio, the cloud (live). */
export function GatewayHost({ host }: { host: DiagLive | undefined }) {
  const h = sec(host, 'host');
  const kb = (k: string) => {
    const v = num(h, k);
    return v == null ? '—' : `${Math.round(v / 1024)} kB`;
  };
  return (
    <>
      <div className="row">
        <Card title="Host" hint="The ESP32 holds the join server and the connection to this cloud.">
          <Facts>
            <Fact k="Firmware">
              <span className="mono">{str(h, 'firmware') ?? '—'}</span>
            </Fact>
            <Fact k="Running for">{dur(num(h, 'uptimeS'))}</Fact>
            <Fact k="Last reset">{hostReset(num(h, 'resetReason'))}</Fact>
            <Fact k="Time">
              {bool(h, 'timeSynced') ? (
                <>
                  synced <Hint>· passed on to the radio</Hint>
                </>
              ) : (
                'not synced'
              )}
            </Fact>
            <Fact k="Memory free">
              {kb('heapFree')} <Hint>· lowest {kb('heapMin')}</Hint>
            </Fact>
          </Facts>
        </Card>
        <Card
          title="Between host and radio"
          hint="The two chips talk over a serial line (SLIP frames with a checksum); both check the link version at start."
        >
          <Facts>
            <Fact k="Link version">{num(h, 'linkVersion') ?? '—'}</Fact>
            <Fact k="State">
              {bool(h, 'linkAlive') ? (
                <>
                  alive{' '}
                  <Hint>· last heartbeat {((num(h, 'hbAgeMs') ?? 0) / 1000).toFixed(1)} s ago</Hint>
                </>
              ) : (
                'down'
              )}
            </Fact>
            <Fact k="Frames received">{num(h, 'rxFrames') ?? '—'}</Fact>
            <Fact k="Checksum errors">{num(h, 'crcErrors') ?? '—'}</Fact>
            <Fact k="Radio restarts">{num(h, 'radioResets') ?? '—'}</Fact>
            <Fact k="Radio running for">{dur(num(h, 'radioUptimeS'))}</Fact>
          </Facts>
          <span className="ref">doc/gateway/host-link.org</span>
        </Card>
      </div>
      <div className="row">
        <Card
          title="Join server"
          hint="A new node proves who it is with its own key (EDHOC); the join server then gives it the network keys and its address (CoJP)."
        >
          <Facts>
            <Fact k="Joining">
              {(num(h, 'joiningLeftS') ?? 0) > 0
                ? `open, ${dur(num(h, 'joiningLeftS'))} left`
                : 'closed'}
            </Fact>
            <Fact k="Nodes it knows">{num(h, 'nodesKnown') ?? '—'}</Fact>
          </Facts>
          <Link to="/nodes/add">Add nodes</Link>
        </Card>
        <Card
          title="Cloud connection"
          hint="MQTT over TLS, with the certificate this cloud gave it."
        >
          <Facts>
            <Fact k="Messages sent">
              {num(h, 'mqttPublishes') ?? '—'} <Hint>· {num(h, 'mqttErrors') ?? 0} errors</Hint>
            </Fact>
            <Fact k="Node messages passed up">
              {num(h, 'meshUp') ?? '—'} <Hint>· {num(h, 'meshUpErrors') ?? 0} errors</Hint>
            </Fact>
          </Facts>
        </Card>
      </div>
    </>
  );
}
