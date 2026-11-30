// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createCipheriv, createDecipheriv, hkdfSync } from 'node:crypto';
import { encode as cborEncode } from 'cbor2';

/**
 * RFC 8613 OSCORE codec — minimal implementation against the default
 * cipher suite (AES-CCM-16-64-128, COSE algorithm value 10). Pure
 * functions, no NestJS, no I/O. Tested via round-trip + RFC 8613
 * Appendix C key-derivation KAT vectors.
 *
 * Wire format: standard CoAP-OSCORE (RFC 7252 + RFC 8613 §6.1 option
 * value), carried raw in the MQTT payload. Two roles:
 *   - server: the leaf's Join_Request (`decrypt0`) and its 2.04 response
 *     (`encrypt0`) — `proto/docs/cojp-oscore-architecture.md`;
 *   - client: cloud-initiated management requests (`encryptRequest`) and
 *     the leaf's responses (`decryptResponse`) — `proto/docs/cojp-mgmt.md`.
 *
 * ID Context = full leaf EUI-64 (8 bytes), never on the wire. Cloud
 * Sender ID = "jrc"; leaf Sender ID = low 7 bytes of the EUI-64, because
 * AES-CCM-16-64-128 caps ID_PIV at nonce_length - 6 = 7 bytes.
 */

// COSE algorithm value 10 = AES-CCM-16-64-128: 13-byte nonce, 8-byte tag, 16-byte key.
const AEAD_ALG = 10;
const NONCE_LEN = 13;
const KEY_LEN = 16;
const TAG_LEN = 8;
const OSCORE_VERSION = 1;

const EMPTY = new Uint8Array(0);

/**
 * OSCORE Master Salt (RFC 8613 §3.1; its value is the implementation's
 * choice): ASCII "onrp-cojp-v1" zero-padded to 16 bytes. The node-side
 * join code MUST use the same value.
 */
const MASTER_SALT = Uint8Array.from([
  0x6f, 0x6e, 0x72, 0x70, 0x2d, 0x63, 0x6f, 0x6a, 0x70, 0x2d, 0x76, 0x31, 0x00, 0x00, 0x00, 0x00,
]);

/**
 * Cloud-side OSCORE Sender ID (= leaf-side Recipient ID). 3 bytes
 * ASCII "jrc" — matches RFC 9031 §C.1's example identifier. Fits well
 * within the 7-byte ID_PIV ceiling of AES-CCM-16-64-128.
 */
const JRC_ID = Uint8Array.from([0x6a, 0x72, 0x63]);

export interface OscoreContext {
  /** 32-byte PSK_JRC, shared with the leaf via flash provisioning. */
  pskJrc: Uint8Array;
  /** Per-pair ID Context — leaf's full 8-byte EUI-64. */
  idContext: Uint8Array;
  /** Cloud-as-sender ID = "jrc". */
  senderId: Uint8Array;
  /** Cloud-as-recipient ID = leaf's low-7-byte EUI-64 (OSCORE nonce constraint). */
  recipientId: Uint8Array;
  /** 16-byte AES key used to encrypt cloud → leaf. */
  senderKey: Uint8Array;
  /** 16-byte AES key used to decrypt leaf → cloud. */
  recipientKey: Uint8Array;
  /** 13-byte common IV; XOR with (size‖id_piv‖piv) gives the AES-CCM nonce. */
  commonIv: Uint8Array;
  /** Cloud-side SSN; the caller reserves it from `node_registry.cloud_oscore_ssn`. */
  senderSequenceNumber: number;
}

/**
 * Anti-replay window per RFC 8613 §3.4. `highWater` is the largest
 * leaf-emitted SSN seen; `bitmap` is a 64-bit mask of the 64 SSN slots
 * immediately below `highWater`, with the LSB representing
 * `highWater - 1` and the MSB representing `highWater - 64`. A bit set
 * means "we've already accepted that SSN".
 */
export interface ReplayState {
  highWater: number;
  bitmap: bigint;
}

export const EMPTY_REPLAY: ReplayState = { highWater: 0, bitmap: 0n };

/**
 * Derive the cloud-side OSCORE context for a given leaf. RFC 8613 §3.2.1.
 * `pskJrc` is the 32-byte master secret; `leafEui64` is the leaf's
 * 8-byte address; the Master Salt is `MASTER_SALT`.
 */
export function deriveCloudContext(pskJrc: Uint8Array, leafEui64: Uint8Array): OscoreContext {
  if (pskJrc.length !== 32) {
    throw new Error(`PSK_JRC must be 32 bytes, got ${pskJrc.length}`);
  }
  if (leafEui64.length !== 8) {
    throw new Error(`EUI-64 must be 8 bytes, got ${leafEui64.length}`);
  }
  // Cloud-as-sender → leaf uses "jrc"; leaf-as-sender → cloud uses the
  // low 7 bytes of EUI-64 (high byte dropped per OSCORE nonce
  // constraint — AES-CCM-16-64-128 caps ID_PIV at nonce_len-6=7 bytes).
  const cloudSenderId = JRC_ID;
  const leafSenderId = leafEui64.slice(1);
  return {
    pskJrc,
    idContext: leafEui64,
    senderId: cloudSenderId,
    recipientId: leafSenderId,
    senderKey: deriveKeyOrIv(pskJrc, cloudSenderId, leafEui64, 'Key', KEY_LEN),
    recipientKey: deriveKeyOrIv(pskJrc, leafSenderId, leafEui64, 'Key', KEY_LEN),
    commonIv: deriveKeyOrIv(pskJrc, EMPTY, leafEui64, 'IV', NONCE_LEN),
    senderSequenceNumber: 0,
  };
}

/**
 * Carried through `decrypt0` → `encrypt0`. The response's CoAP token
 * + message-id are echoed back so the leaf can match it to the open
 * request; `requestKid` + `requestPivBytes` go into the response AAD
 * (RFC 8613 §5.3 binds the response to the request cryptographically).
 */
export interface RequestMeta {
  /** CoAP token from the request — echoed verbatim. */
  token: Uint8Array;
  /** CoAP message-id from the request — echoed for piggy-backed ACK. */
  messageId: number;
  /** Request's OSCORE kid (= leaf's sender_id). Used in response AAD. */
  kid: Uint8Array;
  /** Request's PIV bytes. Used in response AAD. */
  pivBytes: Uint8Array;
}

/**
 * Encrypt + frame a Join_Response as a CoAP-OSCORE 2.04 Changed
 * piggy-backed ACK to the leaf's POST /j. The response's CoAP token +
 * message-id echo the request; the AAD references the request's
 * kid/PIV per RFC 8613 §5.3. The response's own PIV is taken from
 * `ctx.senderSequenceNumber` (caller persists the bumped value).
 *
 * `payload` is the application-layer bytes (CBOR JoinResponse); this
 * function wraps it in the OSCORE inner-CoAP structure
 * (RFC 8613 §4.1.3.2): inner code (2.04) + 0xFF marker + payload.
 */
export function encrypt0(
  ctx: OscoreContext,
  payload: Uint8Array,
  request: RequestMeta,
): Uint8Array {
  const plaintext = encodeInnerPlaintext(codeFromClassDetail(2, 4), [], payload);
  const responsePiv = ctx.senderSequenceNumber;
  ctx.senderSequenceNumber += 1;
  const responsePivBytes = encodePiv(responsePiv);

  // Nonce uses SENDER's id + PIV (RFC 8613 §5.2) — for a cloud-side
  // response, sender is the cloud ("jrc" + cloud's PIV).
  const nonce = constructNonce(ctx.commonIv, ctx.senderId, responsePivBytes);
  // AAD uses REQUEST's kid + PIV (RFC 8613 §5.3) — even on responses.
  const aad = constructAad(request.kid, request.pivBytes);

  const cipher = createCipheriv('aes-128-ccm', ctx.senderKey, nonce, { authTagLength: TAG_LEN });
  cipher.setAAD(aad, { plaintextLength: plaintext.length });
  const body = Buffer.concat([cipher.update(plaintext), cipher.final()]);
  const tag = cipher.getAuthTag();
  const ciphertextWithTag = Buffer.concat([body, tag]);

  // OSCORE option value in a response: include both PIV and kid. The
  // kid (cloud's sender_id "jrc") is RFC 8613 §6.1 optional on the
  // response side — the spec says recipients should fall back to the
  // recipient context's recipient_id when kid is absent (§5.2). In
  // practice uOSCORE-uEDHOC (the Eclipse leaf-side stack) doesn't do
  // that fallback: it feeds an empty id_piv into the nonce
  // construction, producing a different nonce than the cloud uses,
  // and the AEAD MIC fails. Sending kid="jrc" explicitly is
  // RFC-compliant either way and costs +4 wire bytes per response.
  const oscoreOptionValue = buildOscoreOptionValue({
    pivBytes: responsePivBytes,
    kid: ctx.senderId,
  });

  return buildCoapMessage({
    // ACK (type=2) to a CON request, code 2.04 Changed (class 2, detail 4).
    type: 2,
    code: codeFromClassDetail(2, 4),
    messageId: request.messageId,
    token: request.token,
    oscoreOptionValue,
    payload: ciphertextWithTag,
  });
}

/**
 * Result of {@link peekRequestKid}. On failure, `reason` names exactly
 * which stage rejected the wire message — operators debugging a CoJP
 * join need to know whether it's a bad CoAP envelope, a missing OSCORE
 * option, a malformed option value, or a request that simply omitted
 * its kid.
 */
export type PeekKidResult = { ok: true; kid: Uint8Array } | { ok: false; reason: string };

/**
 * Pre-decrypt peek: extract the OSCORE kid from a CoAP-OSCORE wire
 * message without touching the AEAD or the replay window. Used to look
 * up the leaf's `node_registry` row by its authoritative OSCORE
 * Sender ID — the MQTT topic's EUI can be a different value when the
 * leaf has separate identity and radio addresses, so we trust the
 * OSCORE kid which is cryptographically bound to the leaf's identity.
 *
 * A well-formed Join_Request MUST carry the kid (RFC 8613 §6.1: k=1
 * with the leaf's Sender ID). k=0 is valid only on cloud-direction
 * responses — never on a request — so a request without a kid is a
 * firmware bug, surfaced here as a specific `reason`.
 */
export function peekRequestKid(message: Uint8Array): PeekKidResult {
  let coap: ParsedCoapMessage;
  try {
    coap = parseCoapMessage(message);
  } catch (err) {
    return { ok: false, reason: `not a valid CoAP message: ${(err as Error).message}` };
  }
  if (!coap.oscoreOptionValue) {
    return { ok: false, reason: 'CoAP message carries no OSCORE option (9)' };
  }
  let oscore: ParsedOscoreOptionValue;
  try {
    oscore = parseOscoreOptionValue(coap.oscoreOptionValue);
  } catch (err) {
    return { ok: false, reason: `OSCORE option malformed: ${(err as Error).message}` };
  }
  if (oscore.kid.length === 0) {
    return {
      ok: false,
      reason: 'OSCORE option has k=0 (no kid) — a Join_Request must carry the leaf Sender ID',
    };
  }
  return { ok: true, kid: new Uint8Array(oscore.kid) };
}

/**
 * Decrypt + verify a CoAP-OSCORE Join_Request from a leaf. Parses the
 * CoAP envelope, extracts the OSCORE option (RFC 8613 §6.1), AEAD-
 * verifies, and applies the replay window. Returns the plaintext +
 * request metadata (caller threads the metadata into `encrypt0` so the
 * response binds to the same request).
 */
export function decrypt0(
  ctx: OscoreContext,
  message: Uint8Array,
  replay: ReplayState,
): {
  plaintext: Uint8Array;
  newReplay: ReplayState;
  request: RequestMeta;
  inner: { code: number; options: CoapOption[] };
} {
  const coap = parseCoapMessage(message);
  if (!coap.oscoreOptionValue) {
    throw new Error('CoAP message missing OSCORE option (9)');
  }
  const oscore = parseOscoreOptionValue(coap.oscoreOptionValue);
  // The kid carried in the wire message must match the recipient_id we
  // derived for this context — otherwise the message is for a different
  // leaf (or junk). If the leaf doesn't include the kid (k=0), fall
  // back to topic-derived identity (caller's responsibility to keep
  // them consistent).
  if (oscore.kid.length > 0 && !bytesEqual(oscore.kid, ctx.recipientId)) {
    throw new Error(
      `kid in OSCORE message does not match recipient context: ` +
        `wire=${bytesToHex(oscore.kid)} expected=${bytesToHex(ctx.recipientId)}`,
    );
  }
  const effectiveKid = oscore.kid.length > 0 ? oscore.kid : ctx.recipientId;
  const piv = decodePiv(oscore.pivBytes);
  const newReplay = checkAndAdvanceReplay(replay, piv);

  const nonce = constructNonce(ctx.commonIv, effectiveKid, oscore.pivBytes);
  const aad = constructAad(effectiveKid, oscore.pivBytes);
  const body = coap.payload;
  if (body.length < TAG_LEN) {
    throw new Error(`OSCORE ciphertext shorter than AEAD tag: ${body.length} bytes`);
  }
  const tag = body.subarray(body.length - TAG_LEN);
  const ciphertext = body.subarray(0, body.length - TAG_LEN);
  const decipher = createDecipheriv('aes-128-ccm', ctx.recipientKey, nonce, {
    authTagLength: TAG_LEN,
  });
  decipher.setAuthTag(tag);
  decipher.setAAD(aad, { plaintextLength: ciphertext.length });
  let rawPlaintext: Buffer;
  try {
    rawPlaintext = Buffer.concat([decipher.update(ciphertext), decipher.final()]);
  } catch (err) {
    throw new Error(`OSCORE AEAD tag invalid: ${(err as Error).message}`);
  }
  // The inner code and class-E options (Uri-Path "j", …) don't matter
  // here — the cojp topic already says this is a join.
  const { code, options, payload } = decodeInnerPlaintext(new Uint8Array(rawPlaintext));
  return {
    plaintext: payload,
    newReplay,
    inner: { code, options },
    request: {
      token: new Uint8Array(coap.token),
      messageId: coap.messageId,
      kid: new Uint8Array(effectiveKid),
      pivBytes: new Uint8Array(oscore.pivBytes),
    },
  };
}

// ── Client role: cloud-initiated management (proto/docs/cojp-mgmt.md) ──

/** Inner CoAP option numbers used by the management channel. */
export const COAP_OPTION = { uriPath: 11, contentFormat: 12, echo: 252 } as const;
const CONTENT_FORMAT_CBOR = 60;

export interface CoapOption {
  number: number;
  value: Uint8Array;
}

export interface MgmtRequestArgs {
  /** 4-byte token, unique among the cloud's outstanding requests to this leaf. */
  token: Uint8Array;
  messageId: number;
  /** Cloud SSN reserved for this request; becomes the Partial IV. */
  piv: number;
  /** CBOR body, e.g. `{1: 1}` for UNPROVISION. */
  payload: Uint8Array;
  /** Echo value from the leaf's 4.01 challenge (RFC 8613 Appendix B.1.2). */
  echo?: Uint8Array;
}

/**
 * Encrypt a management request: CON, outer 0.02 POST, inner POST
 * `/mgmt` with Content-Format CBOR (+ Echo on the challenge retry).
 * Must stay a CoAP request — the gateway host sends a request to a joined
 * node as a `D` frame (MAC-secured link) and a response to a pledge as a
 * `P` frame (its join link).
 */
export function encryptRequest(
  ctx: OscoreContext,
  req: MgmtRequestArgs,
): { message: Uint8Array; pivBytes: Uint8Array } {
  const options: CoapOption[] = [
    { number: COAP_OPTION.uriPath, value: new TextEncoder().encode('mgmt') },
    { number: COAP_OPTION.contentFormat, value: encodeUint(CONTENT_FORMAT_CBOR) },
  ];
  if (req.echo) options.push({ number: COAP_OPTION.echo, value: req.echo });
  const plaintext = encodeInnerPlaintext(codeFromClassDetail(0, 2), options, req.payload);

  const pivBytes = encodePiv(req.piv);
  const nonce = constructNonce(ctx.commonIv, ctx.senderId, pivBytes);
  const aad = constructAad(ctx.senderId, pivBytes);
  const cipher = createCipheriv('aes-128-ccm', ctx.senderKey, nonce, { authTagLength: TAG_LEN });
  cipher.setAAD(aad, { plaintextLength: plaintext.length });
  const body = Buffer.concat([cipher.update(plaintext), cipher.final()]);

  const message = buildCoapMessage({
    type: 0, // CON
    code: codeFromClassDetail(0, 2),
    messageId: req.messageId,
    token: req.token,
    oscoreOptionValue: buildOscoreOptionValue({ pivBytes, kid: ctx.senderId }),
    payload: Buffer.concat([body, cipher.getAuthTag()]),
  });
  return { message, pivBytes };
}

export interface MgmtResponse {
  /** Inner CoAP code byte (e.g. 0x44 = 2.04). */
  code: number;
  /** Inner Echo option, present on the 4.01 resync challenge. */
  echo: Uint8Array | null;
  payload: Uint8Array;
}

/**
 * Decrypt the leaf's response to `encryptRequest`. Without a Partial IV
 * the response reuses the request nonce; the 4.01 Echo challenge brings
 * the leaf's own PIV (+ kid, kid context). The AAD always binds to the
 * request. Never touches the leaf-request replay window: the caller
 * matches responses by token and accepts one per request.
 */
export function decryptResponse(
  ctx: OscoreContext,
  message: Uint8Array,
  requestPivBytes: Uint8Array,
): MgmtResponse {
  const coap = parseCoapMessage(message);
  if (!coap.oscoreOptionValue) {
    throw new Error('response carries no OSCORE option (unprotected error)');
  }
  const oscore = parseOscoreOptionValue(coap.oscoreOptionValue);
  if (oscore.kid.length > 0 && !bytesEqual(oscore.kid, ctx.recipientId)) {
    throw new Error(`response kid ${bytesToHex(oscore.kid)} is not this leaf's Sender ID`);
  }
  if (oscore.kidContext && !bytesEqual(oscore.kidContext, ctx.idContext)) {
    throw new Error(`response kid context ${bytesToHex(oscore.kidContext)} is not this leaf`);
  }
  const nonce =
    oscore.pivBytes.length > 0
      ? constructNonce(ctx.commonIv, ctx.recipientId, oscore.pivBytes)
      : constructNonce(ctx.commonIv, ctx.senderId, requestPivBytes);
  const aad = constructAad(ctx.senderId, requestPivBytes);

  const body = coap.payload;
  if (body.length < TAG_LEN) {
    throw new Error(`OSCORE ciphertext shorter than AEAD tag: ${body.length} bytes`);
  }
  const ciphertext = body.subarray(0, body.length - TAG_LEN);
  const decipher = createDecipheriv('aes-128-ccm', ctx.recipientKey, nonce, {
    authTagLength: TAG_LEN,
  });
  decipher.setAuthTag(body.subarray(body.length - TAG_LEN));
  decipher.setAAD(aad, { plaintextLength: ciphertext.length });
  let raw: Buffer;
  try {
    raw = Buffer.concat([decipher.update(ciphertext), decipher.final()]);
  } catch (err) {
    throw new Error(`OSCORE AEAD tag invalid: ${(err as Error).message}`);
  }
  const inner = decodeInnerPlaintext(new Uint8Array(raw));
  const echo = inner.options.find((o) => o.number === COAP_OPTION.echo)?.value ?? null;
  return { code: inner.code, echo, payload: inner.payload };
}

/** Outer CoAP header, read without decrypting — dispatches cojp uplinks. */
export function peekCoapHeader(
  message: Uint8Array,
): { type: number; code: number; messageId: number; token: Uint8Array } | null {
  try {
    const { type, code, messageId, token } = parseCoapMessage(message);
    return { type, code, messageId, token: new Uint8Array(token) };
  } catch {
    return null;
  }
}

// ── OSCORE plaintext (RFC 8613 §5.3): Code | Options | [0xFF | Payload] ──

export function encodeInnerPlaintext(
  code: number,
  options: CoapOption[],
  payload: Uint8Array,
): Uint8Array {
  const opts = encodeCoapOptions(options);
  const out = new Uint8Array(1 + opts.length + (payload.length > 0 ? 1 + payload.length : 0));
  out[0] = code;
  out.set(opts, 1);
  if (payload.length > 0) {
    out[1 + opts.length] = 0xff;
    out.set(payload, 2 + opts.length);
  }
  return out;
}

export function decodeInnerPlaintext(plaintext: Uint8Array): {
  code: number;
  options: CoapOption[];
  payload: Uint8Array;
} {
  if (plaintext.length === 0) throw new Error('OSCORE plaintext is empty (no inner code)');
  const { options, payloadStart } = parseCoapOptions(plaintext, 1);
  return { code: plaintext[0] ?? 0, options, payload: plaintext.subarray(payloadStart) };
}

/** CoAP uint option value: minimal big-endian, empty for 0 (RFC 7252 §3.2). */
function encodeUint(v: number): Uint8Array {
  const bytes: number[] = [];
  for (let x = v; x > 0; x = Math.floor(x / 256)) bytes.unshift(x & 0xff);
  return Uint8Array.from(bytes);
}

// ── HKDF info per RFC 8613 §3.2.1 ──────────────────────────────────

function deriveKeyOrIv(
  psk: Uint8Array,
  id: Uint8Array,
  idContext: Uint8Array,
  type: 'Key' | 'IV',
  len: number,
): Uint8Array {
  return oscoreKdf({ psk, salt: MASTER_SALT, id, idContext, type, len });
}

/**
 * RFC 8613 §3.2.1 key/IV derivation. Exposed for KAT testing against
 * the Appendix C.1.1 vectors; production code derives via
 * `deriveCloudContext` with `MASTER_SALT`.
 */
export function oscoreKdf(args: {
  psk: Uint8Array;
  salt: Uint8Array;
  id: Uint8Array;
  idContext: Uint8Array;
  type: 'Key' | 'IV';
  len: number;
}): Uint8Array {
  // info = [ id, id_context, alg_aead, type, L ], CBOR-encoded.
  // Per RFC 8613 §3.2.1, when ID Context is not set it's encoded as
  // CBOR nil (0xf6) — not as an empty byte string. Match that so
  // Appendix C.1.1 KAT vectors verify, and to interop with leaf-side
  // OSCORE libraries that follow the spec literally.
  const idContextCbor: unknown = args.idContext.length === 0 ? null : toPlainBytes(args.idContext);
  const info = cborEncode([toPlainBytes(args.id), idContextCbor, AEAD_ALG, args.type, args.len]);
  return new Uint8Array(hkdfSync('sha256', args.psk, args.salt, info, args.len));
}

/**
 * Strip Node `Buffer`-ness so cbor2 takes the typed-array path and
 * encodes the bytes as a CBOR byte string (major type 2). Without this,
 * cbor2 walks the JSON-stringify path on `Buffer` and emits the bytes
 * as a `{type:"Buffer", data:[...]}` map — same bytes, completely
 * different CBOR — which silently breaks AEAD AAD matching when one
 * side has Buffers and the other has plain Uint8Arrays.
 */
function toPlainBytes(b: Uint8Array): Uint8Array {
  if (!(b instanceof Buffer)) return b;
  // Copy into a fresh, plain Uint8Array (not a Buffer subclass) so
  // cbor2 dispatches on the typed-array path. Cheap (the byte counts
  // we feed through here are tiny — kids, PIVs, info structs).
  const out = new Uint8Array(b.byteLength);
  out.set(b);
  return out;
}

// ── AAD per RFC 8613 §5.3 ──────────────────────────────────────────

/**
 * AAD construction. Exposed for tests + leaf-simulation helpers.
 * `requestKid` and `requestPivBytes` are ALWAYS the request's values
 * (echoed in response AAD per RFC 8613 §5.3).
 */
export function constructAad(requestKid: Uint8Array, requestPivBytes: Uint8Array): Buffer {
  // external_aad = [ oscore_version, [alg_aead], request_kid, request_piv, options ]
  // Normalise Buffer → Uint8Array so cbor2 emits major-type-2 bstr, not
  // a JSON-style Buffer map; encrypt and decrypt sides MUST produce
  // byte-identical AAD or the AEAD tag check fails.
  const externalAad = cborEncode([
    OSCORE_VERSION,
    [AEAD_ALG],
    toPlainBytes(requestKid),
    toPlainBytes(requestPivBytes),
    EMPTY, // no class-I options in our usage
  ]);
  // Enc_structure = [ "Encrypt0", protected_bstr, external_aad_bstr ]
  // protected = empty bstr (no protected attributes per RFC 8152 §3).
  const encStructure = cborEncode(['Encrypt0', new Uint8Array(0), toPlainBytes(externalAad)]);
  return Buffer.from(encStructure);
}

// ── Nonce construction per RFC 8613 §5.2 ───────────────────────────

/**
 * Construct the AES-CCM nonce per RFC 8613 §5.2. Exposed for tests +
 * leaf-simulation helpers. `idPiv` is the SENDER's id (own sender_id),
 * `pivBytes` is the SENDER's PIV.
 */
export function constructNonce(
  commonIv: Uint8Array,
  idPiv: Uint8Array,
  pivBytes: Uint8Array,
): Buffer {
  // 1. Left-pad PIV to 5 bytes.
  // 2. Left-pad ID_PIV to (nonce_length - 6) = 7 bytes.
  // 3. Concatenate: size_byte(1) | id_piv(7) | piv(5) = 13 bytes.
  // 4. XOR with common IV.
  if (idPiv.length > NONCE_LEN - 6) {
    throw new Error(`ID_PIV must be ≤ ${NONCE_LEN - 6} bytes, got ${idPiv.length}`);
  }
  if (pivBytes.length > 5) {
    throw new Error(`PIV must be ≤ 5 bytes, got ${pivBytes.length}`);
  }
  const nonce = Buffer.alloc(NONCE_LEN);
  nonce[0] = idPiv.length;
  nonce.set(idPiv, 1 + (NONCE_LEN - 6 - idPiv.length));
  nonce.set(pivBytes, NONCE_LEN - pivBytes.length);
  for (let i = 0; i < NONCE_LEN; i++) {
    nonce[i] = (nonce[i] ?? 0) ^ (commonIv[i] ?? 0);
  }
  return nonce;
}

// ── Partial-IV encoding (RFC 8613 §5.2: minimal big-endian, ≥1 byte) ──

/** Encode a Partial IV per RFC 8613 §5.2 (minimal big-endian, ≥1 byte). */
export function encodePiv(piv: number): Uint8Array {
  if (piv < 0 || piv > 0xff_ffff_ffff) {
    throw new Error(`PIV out of range (must be 0..2^40-1), got ${piv}`);
  }
  if (piv === 0) return new Uint8Array([0]);
  const bytes: number[] = [];
  let v = piv;
  while (v > 0) {
    bytes.unshift(v & 0xff);
    v = Math.floor(v / 256);
  }
  return new Uint8Array(bytes);
}

function decodePiv(bytes: Uint8Array): number {
  let v = 0;
  for (const b of bytes) v = v * 256 + b;
  return v;
}

// ── CoAP envelope (RFC 7252 §3) ────────────────────────────────────
//
// The leaf publishes a standard CoAP message inside the MQTT payload —
// uOSCORE-uEDHOC + a minimal CoAP client emit this shape directly.
// Layout:
//
//   byte 0: ver(2) | type(2) | tkl(4)
//   byte 1: code (3-bit class . 5-bit detail)
//   bytes 2-3: message-id (big-endian)
//   bytes 4..4+tkl-1: token
//   options: each `delta(4)|length(4)` + extended bytes + value
//   0xFF: payload marker
//   rest: payload (the OSCORE ciphertext+tag)
//
// OSCORE option number = 9 (RFC 8613 §2). We extract its value and
// ignore everything else.

/** CoAP option number IANA-registered for OSCORE (RFC 8613 §2). */
const OSCORE_OPTION = 9;

interface ParsedCoapMessage {
  type: number;
  code: number;
  messageId: number;
  token: Uint8Array;
  oscoreOptionValue: Uint8Array | null;
  payload: Uint8Array;
}

function parseCoapMessage(message: Uint8Array): ParsedCoapMessage {
  if (message.length < 4) throw new Error(`CoAP message too short: ${message.length} bytes`);
  const b0 = message[0] ?? 0;
  const ver = (b0 >> 6) & 0b11;
  if (ver !== 1) throw new Error(`unsupported CoAP version ${ver}`);
  const type = (b0 >> 4) & 0b11;
  const tkl = b0 & 0b1111;
  if (tkl > 8) throw new Error(`bad CoAP TKL=${tkl}`);
  const code = message[1] ?? 0;
  const messageId = ((message[2] ?? 0) << 8) | (message[3] ?? 0);
  if (message.length < 4 + tkl) throw new Error('CoAP message truncated in token');
  const token = message.subarray(4, 4 + tkl);
  const { options, payloadStart } = parseCoapOptions(message, 4 + tkl);
  const oscoreOptionValue = options.find((o) => o.number === OSCORE_OPTION)?.value ?? null;
  const payload = message.subarray(payloadStart);
  return { type, code, messageId, token, oscoreOptionValue, payload };
}

/**
 * Parse a CoAP option sequence (running deltas, RFC 7252 §3.1) from
 * `start` up to the 0xFF payload marker or the end of the buffer.
 */
function parseCoapOptions(
  buf: Uint8Array,
  start: number,
): { options: CoapOption[]; payloadStart: number } {
  const options: CoapOption[] = [];
  let p = start;
  let optionNumber = 0;
  const ext = (nib: number, what: string): number => {
    if (nib < 13) return nib;
    if (nib === 13) {
      if (p >= buf.length) throw new Error(`CoAP option ${what}-ext truncated`);
      return (buf[p++] ?? 0) + 13;
    }
    if (nib === 14) {
      if (p + 2 > buf.length) throw new Error(`CoAP option ${what}-ext truncated`);
      const v = (((buf[p] ?? 0) << 8) | (buf[p + 1] ?? 0)) + 269;
      p += 2;
      return v;
    }
    throw new Error(`CoAP option ${what} nibble 15 is reserved`);
  };
  while (p < buf.length) {
    const b = buf[p++] ?? 0;
    if (b === 0xff) return { options, payloadStart: p };
    optionNumber += ext((b >> 4) & 0b1111, 'delta');
    const len = ext(b & 0b1111, 'length');
    if (p + len > buf.length) throw new Error('CoAP option value truncated');
    options.push({ number: optionNumber, value: buf.subarray(p, p + len) });
    p += len;
  }
  return { options, payloadStart: buf.length };
}

/**
 * Build a CoAP-OSCORE message. Exposed for tests and wire-debug
 * tooling — production code only calls this indirectly through
 * `encrypt0`.
 */
export function buildCoapMessage(args: {
  type: number;
  code: number;
  messageId: number;
  token: Uint8Array;
  oscoreOptionValue: Uint8Array;
  payload: Uint8Array;
}): Uint8Array {
  const tkl = args.token.length;
  if (tkl > 8) throw new Error(`bad CoAP TKL=${tkl}`);
  const optBytes = encodeCoapOptions([{ number: OSCORE_OPTION, value: args.oscoreOptionValue }]);
  const total = 4 + tkl + optBytes.length + (args.payload.length > 0 ? 1 + args.payload.length : 0);
  const out = new Uint8Array(total);
  let p = 0;
  // ver=1, type=args.type, TKL=tkl
  out[p++] = (1 << 6) | ((args.type & 0b11) << 4) | (tkl & 0b1111);
  out[p++] = args.code & 0xff;
  out[p++] = (args.messageId >> 8) & 0xff;
  out[p++] = args.messageId & 0xff;
  out.set(args.token, p);
  p += tkl;
  out.set(optBytes, p);
  p += optBytes.length;
  if (args.payload.length > 0) {
    out[p++] = 0xff;
    out.set(args.payload, p);
  }
  return out;
}

/** Encode options in ascending number order with running deltas (RFC 7252 §3.1). */
function encodeCoapOptions(options: CoapOption[]): Uint8Array {
  const sorted = [...options].sort((a, b) => a.number - b.number);
  const nibble = (v: number): { nib: number; ext: number[] } => {
    if (v < 13) return { nib: v, ext: [] };
    if (v < 269) return { nib: 13, ext: [v - 13] };
    const x = v - 269;
    return { nib: 14, ext: [(x >> 8) & 0xff, x & 0xff] };
  };
  const out: number[] = [];
  let prev = 0;
  for (const o of sorted) {
    const d = nibble(o.number - prev);
    const l = nibble(o.value.length);
    out.push((d.nib << 4) | l.nib, ...d.ext, ...l.ext, ...o.value);
    prev = o.number;
  }
  return Uint8Array.from(out);
}

interface ParsedOscoreOptionValue {
  pivBytes: Uint8Array;
  kid: Uint8Array;
  /** kid context, when the h flag is set (the leaf's 4.01 Echo challenge). */
  kidContext: Uint8Array | null;
}

/**
 * Decode an OSCORE option value per RFC 8613 §6.1.
 *
 *   byte 0:    | 0 0 0 | h | k | n n n |
 *   bytes 1..: PIV (n bytes)
 *              [if h] s (1 byte) + kid_context (s bytes)
 *              [if k] kid (rest of option, no length prefix)
 */
function parseOscoreOptionValue(value: Uint8Array): ParsedOscoreOptionValue {
  if (value.length === 0) {
    // RFC 8613: in responses the OSCORE option value MAY be empty
    // (uses request's PIV for nonce). The caller still needs PIV for
    // AAD; we can't supply it from an empty option, so this branch
    // shouldn't fire on the request path.
    return { pivBytes: EMPTY, kid: EMPTY, kidContext: null };
  }
  const flag = value[0] ?? 0;
  const n = flag & 0b111;
  const k = (flag >> 3) & 1;
  const h = (flag >> 4) & 1;
  // RFC 8613 §6.1: bits 5-7 (high) are reserved and MUST be zero.
  if ((flag & 0b1110_0000) !== 0) {
    throw new Error(`OSCORE option reserved bits non-zero (flag=0x${flag.toString(16)})`);
  }
  let p = 1;
  if (p + n > value.length) throw new Error('OSCORE option truncated in PIV');
  const pivBytes = value.subarray(p, p + n);
  p += n;
  let kidContext: Uint8Array | null = null;
  if (h) {
    if (p >= value.length) throw new Error('OSCORE option truncated before kid_context length');
    const sLen = value[p] ?? 0;
    p += 1;
    if (p + sLen > value.length) throw new Error('OSCORE option truncated in kid_context');
    kidContext = value.subarray(p, p + sLen);
    p += sLen;
  }
  let kid: Uint8Array = EMPTY;
  if (k) {
    // RFC 8613 §6.1: kid runs from current offset to end of option
    // value. No length prefix.
    kid = value.subarray(p);
  }
  return { pivBytes, kid, kidContext };
}

/**
 * Build an OSCORE option value per RFC 8613 §6.1 (PIV + kid, no kid
 * context). Exposed for tests and wire-debug tooling.
 */
export function buildOscoreOptionValue(args: {
  pivBytes: Uint8Array;
  kid: Uint8Array;
}): Uint8Array {
  const n = args.pivBytes.length & 0b111;
  const k = args.kid.length > 0 ? 1 : 0;
  const flag = (k << 3) | n;
  const total = 1 + n + (k ? args.kid.length : 0);
  const out = new Uint8Array(total);
  let p = 0;
  out[p++] = flag;
  out.set(args.pivBytes, p);
  p += n;
  if (k) {
    out.set(args.kid, p);
  }
  return out;
}

/** Compose CoAP code byte from class.detail (e.g. 2.04 → 0x44). */
function codeFromClassDetail(cls: number, detail: number): number {
  return ((cls & 0b111) << 5) | (detail & 0b11111);
}

// ── Replay window per RFC 8613 §3.4 ────────────────────────────────
//
// `bitmap` bit i (LSB i=0) represents SSN (highWater - i). So bit 0 is
// "highWater itself has been seen"; bit 63 is "highWater - 63 has been
// seen". The initial state {highWater: 0, bitmap: 0} encodes "nothing
// has been accepted yet", including SSN=0. Once SSN=0 is accepted, the
// state becomes {0, 1}: highWater still 0, bit 0 set.
//
// This makes the EMPTY_REPLAY default DB value (high_water=0, bitmap=8
// zero bytes) work transparently for fresh leaves.

const BITMAP_WIDTH = 64;
const BITMAP_MASK = (1n << BigInt(BITMAP_WIDTH)) - 1n;

function checkAndAdvanceReplay(replay: ReplayState, piv: number): ReplayState {
  if (piv > replay.highWater) {
    const shift = piv - replay.highWater;
    if (shift >= BITMAP_WIDTH) {
      // Window jump larger than the bitmap can represent — everything
      // below the new high-water is unreachable; record only the new
      // high-water itself.
      return { highWater: piv, bitmap: 1n };
    }
    const bitmap = ((replay.bitmap << BigInt(shift)) & BITMAP_MASK) | 1n;
    return { highWater: piv, bitmap };
  }
  // piv <= highWater: in-window check.
  const offset = replay.highWater - piv;
  if (offset >= BITMAP_WIDTH) {
    throw new Error(`OSCORE replay: SSN ${piv} below window (high water ${replay.highWater})`);
  }
  const bit = 1n << BigInt(offset);
  if ((replay.bitmap & bit) !== 0n) {
    throw new Error(`OSCORE replay: SSN ${piv} already seen`);
  }
  return { highWater: replay.highWater, bitmap: replay.bitmap | bit };
}

/** Serialise the bitmap to 8 big-endian bytes for DB storage. */
export function encodeReplayBitmap(bitmap: bigint): Uint8Array {
  const out = new Uint8Array(8);
  let v = bitmap;
  for (let i = 7; i >= 0; i--) {
    out[i] = Number(v & 0xffn);
    v = v >> 8n;
  }
  return out;
}

/** Read the bitmap from 8 big-endian bytes. */
export function decodeReplayBitmap(bytes: Uint8Array): bigint {
  if (bytes.length !== 8) throw new Error(`replay bitmap must be 8 bytes, got ${bytes.length}`);
  let v = 0n;
  for (const b of bytes) v = (v << 8n) | BigInt(b);
  return v;
}

// ── Internal utilities ─────────────────────────────────────────────

function bytesEqual(a: Uint8Array, b: Uint8Array): boolean {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}

function bytesToHex(b: Uint8Array): string {
  return Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
}
