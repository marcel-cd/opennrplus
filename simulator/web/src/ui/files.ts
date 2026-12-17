// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A scenario as a file: saved as <name>.sim, opened or dropped.

export function download(fileName: string, text: string, type = 'text/plain'): void {
  const url = URL.createObjectURL(new Blob([text], { type: `${type};charset=utf-8` }));
  const a = document.createElement('a');
  a.href = url;
  a.download = fileName;
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

/** The name a file gives a scenario: without its .sim. */
export const nameOf = (fileName: string) => fileName.replace(/\.(sim|txt)$/i, '') || 'scenario';

/** Scenarios are a few kB; anything over 1 MB is not one. */
export const FILE_MAX = 1 << 20;

export async function readScenario(f: File): Promise<string> {
  if (f.size > FILE_MAX) throw new Error(`${f.name} is larger than 1 MB: not a scenario`);
  return f.text();
}
