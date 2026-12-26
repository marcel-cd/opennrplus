// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { AddGatewayInput, Gateway } from '@opennrplus/shared';

/** What can be chosen at Add and with a pairing code, as the form holds it. */
export interface AddChoice {
  name: string;
  code: string;
  /** The gateway whose new board this is; empty: a new gateway. */
  replacesId: string;
}

export const NO_CHOICE: AddChoice = { name: '', code: '', replacesId: '' };

/**
 * The API's input: empty fields are left out. A new board keeps the
 * replaced gateway's code and name, so neither is sent with it.
 */
export function addInput(c: AddChoice): AddGatewayInput {
  if (c.replacesId) return { replacesId: c.replacesId };
  const name = c.name.trim();
  const code = c.code.trim();
  return { ...(name ? { name } : {}), ...(code ? { code } : {}) };
}

/** "Barn (GW-01)", or the code alone. */
export function gatewayLabel(g: Pick<Gateway, 'code' | 'name'>): string {
  return g.name ? `${g.name} (${g.code})` : g.code;
}

/** In words, what happens when a gateway uses a pairing code made with `input`. */
export function pairingOutcome(input: AddGatewayInput, gateways: Gateway[]): string {
  if (input.replacesId) {
    const old = gateways.find((g) => g.id === input.replacesId);
    return `It replaces ${old ? gatewayLabel(old) : 'the chosen gateway'}: the old board's certificate is revoked when the code is used.`;
  }
  const code = input.code ? `the code ${input.code}` : 'the next free code';
  return input.name
    ? `It becomes the new gateway ${input.name}, with ${code}.`
    : `It becomes a new gateway, with ${code}.`;
}

/** Each gateway's certificate date, to tell later which one got a new one. */
export function certDates(gateways: Gateway[]): Map<string, string> {
  return new Map(gateways.map((g) => [g.id, String(g.enrolledAt)]));
}

/** The gateway that got its certificate since `before` was taken: a new one, or a replaced board. */
export function addedSince(before: Map<string, string>, gateways: Gateway[]): Gateway | null {
  return (
    gateways.find((g) => g.enrolledAt != null && before.get(g.id) !== String(g.enrolledAt)) ?? null
  );
}

/** An address as a browser takes it: without the prefix of an IPv4 address seen over IPv6. */
export function shownAddress(ip: string | null): string {
  return ip ? ip.replace(/^::ffff:/i, '') : 'not known';
}

/** The gateway's setup page, a link only when its address is an IP address; else null. */
export function setupPageUrl(ip: string | null): string | null {
  const a = shownAddress(ip);
  if (/^\d{1,3}(\.\d{1,3}){3}$/.test(a)) return `http://${a}/`;
  return /^[0-9a-f:]+:[0-9a-f:]*$/i.test(a) ? `http://[${a}]/` : null;
}
