// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

// `hwModel` is a uint8 code (0..255) naming a physical hardware variant.
// The table is hardcoded: cloud, gateway host and tools read it, so a new
// variant is a coordinated change (it rides the roster and gw/status).
//
// Ranges (convention): 0 = unspecified, 1..63 gateways, 64..255 nodes.

export type HwKind = 'gateway' | 'node';

export interface HwModelDef {
  code: number;
  slug: string;
  description: string;
  kind: HwKind;
  /** A gateway's host chip, as a gateway image names it (gateway-image.ts). */
  chip?: string;
}

export const HW_MODELS: ReadonlyArray<HwModelDef> = [
  {
    code: 1,
    slug: 'Gateway-DK-PoE',
    description: 'nRF9151 DK radio + Olimex ESP32-POE-WROVER host',
    kind: 'gateway',
    chip: 'ESP32',
  },
  {
    code: 2,
    slug: 'Gateway-Board-A',
    description: 'OpenNR+ gateway board, rev A (ESP32-S3 host, nRF9151 radio)',
    kind: 'gateway',
    chip: 'ESP32-S3',
  },
  { code: 64, slug: 'Node-Thingy91X', description: 'Thingy:91 X (nRF9151)', kind: 'node' },
  { code: 65, slug: 'Node-nRF9151DK', description: 'nRF9151 DK as a node', kind: 'node' },
] as const;

export const HW_MODELS_BY_CODE: Readonly<Record<number, HwModelDef>> = Object.freeze(
  Object.fromEntries(HW_MODELS.map((m) => [m.code, m])),
);

export const HW_MODELS_BY_KIND: Readonly<Record<HwKind, ReadonlyArray<HwModelDef>>> = Object.freeze(
  {
    gateway: HW_MODELS.filter((m) => m.kind === 'gateway'),
    node: HW_MODELS.filter((m) => m.kind === 'node'),
  },
);

/** Wire-shape only: any uint8. Use `KnownHwModelCode` at API boundaries. */
export const HwModelCode = z.number().int().min(0).max(255);
export type HwModelCode = z.infer<typeof HwModelCode>;

/** 0 (unspecified) or a code present in `HW_MODELS`. */
export const KnownHwModelCode = HwModelCode.refine((c) => c === 0 || c in HW_MODELS_BY_CODE, {
  error: (iss) => `unknown hwModel code ${iss.input} — not in HW_MODELS`,
});
export type KnownHwModelCode = z.infer<typeof KnownHwModelCode>;

export const KnownGatewayHwModelCode = HwModelCode.refine(
  (c) => HW_MODELS_BY_CODE[c]?.kind === 'gateway',
  { error: (iss) => `hwModel code ${iss.input} is not a gateway variant` },
);
export type KnownGatewayHwModelCode = z.infer<typeof KnownGatewayHwModelCode>;

export const KnownNodeHwModelCode = HwModelCode.refine(
  (c) => HW_MODELS_BY_CODE[c]?.kind === 'node',
  { error: (iss) => `hwModel code ${iss.input} is not a node variant` },
);
export type KnownNodeHwModelCode = z.infer<typeof KnownNodeHwModelCode>;

/** `"${slug} — ${description}"`; `"unknown (NN)"` for unknown codes; `"—"` for null / 0. */
export function hwModelLabel(code: number | null | undefined): string {
  if (code == null || code === 0) return '—';
  const def = HW_MODELS_BY_CODE[code];
  if (!def) return `unknown (${code})`;
  return `${def.slug} — ${def.description}`;
}

/** Slug or numeric-string CLI argument → code; null if neither matches. */
export function hwModelFromInput(input: string): number | null {
  const trimmed = input.trim();
  if (/^\d+$/.test(trimmed)) {
    const n = Number.parseInt(trimmed, 10);
    if (n in HW_MODELS_BY_CODE) return n;
    return null;
  }
  return HW_MODELS.find((m) => m.slug === trimmed)?.code ?? null;
}

/**
 * True when a gateway's self-reported hw_model contradicts the model
 * registered for its serial (wrong firmware flashed). Reported 0 / null =
 * unset, never a mismatch; a null registered model can't be checked.
 */
export function hwModelMismatch(
  reported: number | null | undefined,
  registered: number | null | undefined,
): boolean {
  const r = reported ?? 0;
  return r !== 0 && registered != null && r !== registered;
}
