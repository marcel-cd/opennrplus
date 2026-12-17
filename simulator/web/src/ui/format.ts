// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Numbers of the results as people read them.

export const fmtLat = (ms: number) =>
  ms < 1000 ? `${ms} ms` : `${(ms / 1000).toFixed(ms < 10_000 ? 2 : 1)} s`;

export const fmtPm = (pm: number) => `${(pm / 10).toFixed(1)} %`;

export const fmtUa = (ua: number) => (ua >= 1000 ? `${(ua / 1000).toFixed(2)} mA` : `${ua} µA`);

export const fmtRadio = (ms: number) => (ms < 10_000 ? `${ms} ms` : `${(ms / 1000).toFixed(1)} s`);

export const fmtUp = (s: number) => (s < 0 ? 'not yet' : `after ${s} s`);

export const plural = (n: number, one: string, many = `${one}s`) => `${n} ${n === 1 ? one : many}`;
