// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A scenario passed on as a link: its text compressed (deflate, the
// browser's CompressionStream) in base64url, after `#s=` in the address.
// Nothing goes to a server: the part after # stays in the browser.

async function through(data: Uint8Array, stream: GenericTransformStream): Promise<Uint8Array> {
  const out = new Blob([data as BlobPart]).stream().pipeThrough(stream);
  return new Uint8Array(await new Response(out).arrayBuffer());
}

function toBase64url(b: Uint8Array): string {
  let s = '';
  for (const x of b) s += String.fromCharCode(x);
  return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}

function fromBase64url(s: string): Uint8Array {
  const b = atob(s.replace(/-/g, '+').replace(/_/g, '/'));
  return Uint8Array.from(b, (c) => c.charCodeAt(0));
}

/** The part after # for this text: s=… */
export async function packText(text: string): Promise<string> {
  const z = await through(new TextEncoder().encode(text), new CompressionStream('deflate-raw'));
  return `s=${toBase64url(z)}`;
}

/** The text of an address's part after # (with or without the #), null: none. */
export async function unpackText(hash: string): Promise<string | null> {
  const m = /(?:^|[#&])s=([A-Za-z0-9_-]+)/.exec(hash);
  if (!m) return null;
  try {
    const raw = await through(fromBase64url(m[1]!), new DecompressionStream('deflate-raw'));
    return new TextDecoder().decode(raw);
  } catch {
    return null;
  }
}
