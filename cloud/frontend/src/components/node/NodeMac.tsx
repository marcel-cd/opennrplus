// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { assocState, bool, macState, num, obj, sec, str, ticksUs } from '../../lib/diag.js';
import { frames, plural } from '../../lib/format.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';
import type { NodeLiveProps } from './types.js';

/** Its state in the medium access layer (5.3, 5.8, 6.4.3.3). */
export function NodeMac({ live, child, routes }: NodeLiveProps) {
  const mac = sec(live, 'mac');
  const sync = sec(live, 'sync');
  const alloc = obj(mac, 'alloc');
  const link = obj(mac, 'link');
  const always = bool(link, 'alwaysListen');
  const rep = num(alloc, 'repeat');
  return (
    <Card
      title="Connection (MAC)"
      hint="Associated means its parent — the gateway or a router — accepted it as a child and gave it airtime."
    >
      <Facts>
        <Fact k="Role">
          {routes ? (
            <>
              router <Hint>· a child of its parent, and a parent to its own children</Hint>
            </>
          ) : (
            <>
              node <Hint>· a child of its parent: the gateway or a router</Hint>
            </>
          )}
        </Fact>
        <Fact k="State">{`${macState(num(mac, 'state'))}, ${assocState(num(mac, 'assoc')).toLowerCase()}`}</Fact>
        <Fact k="Airtime profile">
          {str(child, 'profile') ?? '—'}{' '}
          <Hint>
            · it said{' '}
            {bool(mac, 'powerConst') ? 'it runs on battery (Power Const)' : 'it is on mains'}
          </Hint>
        </Fact>
        <Fact k="Its slot">
          {bool(alloc, 'valid')
            ? `up at subslot ${num(alloc, 'ulStart')}, down at ${num(alloc, 'dlStart')}, ${num(alloc, 'len')} subslots each`
            : always
              ? 'none: it sends by random access and always listens'
              : 'none yet'}
        </Fact>
        <Fact k="Repeats">
          {rep
            ? `every ${rep} frames (${frames(rep)}) from SFN ${num(alloc, 'firstSfn')}, listens every ${num(alloc, 'listenEvery')}${num(alloc, 'listenEvery') === 1 ? '' : 'th'}`
            : null}
        </Fact>
        <Fact k="Contention window">
          {num(sync, 'cw') ?? '—'} <Hint>· random access backs off up to this many subslots</Hint>
        </Fact>
        <Fact k="Waiting to send">{plural(num(sync, 'queued') ?? 0, 'message')}</Fact>
      </Facts>
      <span className="ref">
        TS 103 636-4 5.3 (random access), 5.8 (association), 6.4.3.3 (Resource Allocation IE)
      </span>
    </Card>
  );
}

/** To hit its slot the node keeps its clock within microseconds of the FT's. */
export function NodeTimeSync({ live }: NodeLiveProps) {
  const mac = sec(live, 'mac');
  const sync = sec(live, 'sync');
  const t2 = bool(mac, 't2Only') || bool(mac, 't2Valid');
  return (
    <Card
      title="Time sync"
      hint="To hit its slot the node keeps its clock within microseconds of the gateway's."
    >
      <Facts>
        <Fact k="Method">
          {t2 ? (
            <>
              by acknowledgement (T2) <Hint>· the gateway's answer carries a correction</Hint>
            </>
          ) : (
            <>
              by beacon <Hint>· it follows every cluster beacon</Hint>
            </>
          )}
        </Fact>
        <Fact k="Last correction">{ticksUs(num(sync, 't2Corr'))}</Fact>
        <Fact k="Largest correction">{ticksUs(num(sync, 't2Max'))}</Fact>
        <Fact k="Clock drift">{`${num(sync, 'driftPpb') ?? '—'} ppb`}</Fact>
      </Facts>
      <span className="ref">
        OpenNR+ time correction IE (TS 103 636-4 6.3.4 leaves it to the implementation)
      </span>
    </Card>
  );
}

/** MAC security mode 1 on its link (5.9.1). */
export function NodeSecurity({ live }: NodeLiveProps) {
  const mac = sec(live, 'mac');
  const st = sec(live, 'macStats');
  return (
    <Card title="Security" hint="Every frame on its link is signed and encrypted.">
      <Facts>
        <Fact k="Encryption">
          MAC security mode 1 <Hint>· AES-128, a 5-octet MIC on every frame</Hint>
        </Fact>
        <Fact k="Network keys">{`key index ${num(mac, 'keyIndex') ?? '—'}`}</Fact>
        <Fact k="Link counter">
          {bool(mac, 'linkHpc') ? 'in step · replays refused' : 'not set up yet'}
        </Fact>
        <Fact k="Wrong MIC">{num(st, 'secErr') ?? 0}</Fact>
        <Fact k="Replays refused">{num(st, 'replay') ?? 0}</Fact>
      </Facts>
      <span className="ref">TS 103 636-4 5.9.1 (mode 1), 6.4.3.1 (Security Info IE)</span>
    </Card>
  );
}
