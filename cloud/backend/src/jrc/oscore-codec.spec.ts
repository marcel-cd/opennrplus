// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createCipheriv, randomBytes } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import {
  buildCoapMessage,
  buildOscoreOptionValue,
  COAP_OPTION,
  constructAad,
  constructNonce,
  decodeInnerPlaintext,
  decodeReplayBitmap,
  decrypt0,
  decryptResponse,
  deriveCloudContext,
  EMPTY_REPLAY,
  encodeInnerPlaintext,
  encodePiv,
  encodeReplayBitmap,
  encrypt0,
  encryptRequest,
  type OscoreContext,
  oscoreKdf,
  peekCoapHeader,
} from './oscore-codec.js';
import { leafReceive, leafRespond, mirrorLeafContext } from './oscore-leaf.fixture.js';

/**
 * Build a CoAP-OSCORE CON POST that the leaf would publish on
 * `tb/<gw>/dev/<eui>/cojp`. Mirrors the leaf-side encryption path so
 * we can test the cloud's `decrypt0` end-to-end without firmware in
 * the loop. Bumps `leafCtx.senderSequenceNumber` and returns the
 * CoAP-OSCORE wire bytes.
 */
function simulateLeafRequest(
  leafCtx: OscoreContext,
  payload: Uint8Array,
  opts: { token: Uint8Array; messageId: number } = {
    token: Uint8Array.from([0x42]),
    messageId: 1,
  },
): Uint8Array {
  // Wrap the application payload in the OSCORE inner-CoAP structure
  // (RFC 8613 §4.1.3.2): innerCode=0x02 (POST) + 0xFF marker + payload.
  // Matches what uOSCORE/CoAP-leaf libraries emit.
  const plaintext = new Uint8Array(2 + payload.length);
  plaintext[0] = 0x02; // POST
  plaintext[1] = 0xff;
  plaintext.set(payload, 2);

  const piv = leafCtx.senderSequenceNumber;
  leafCtx.senderSequenceNumber += 1;
  const pivBytes = encodePiv(piv);
  const nonce = constructNonce(leafCtx.commonIv, leafCtx.senderId, pivBytes);
  const aad = constructAad(leafCtx.senderId, pivBytes);
  const cipher = createCipheriv('aes-128-ccm', leafCtx.senderKey, nonce, { authTagLength: 8 });
  cipher.setAAD(aad, { plaintextLength: plaintext.length });
  const body = Buffer.concat([cipher.update(plaintext), cipher.final()]);
  const tag = cipher.getAuthTag();
  const optionValue = buildOscoreOptionValue({ pivBytes, kid: leafCtx.senderId });
  return buildCoapMessage({
    type: 0, // CON
    code: 0x02, // POST
    messageId: opts.messageId,
    token: opts.token,
    oscoreOptionValue: optionValue,
    payload: Buffer.concat([body, tag]),
  });
}

/**
 * Spin up a fresh PSK + EUI-64 + derive the cloud-side context. The
 * "leaf side" — for round-trip tests — is just the mirror: its
 * sender_key is the cloud's recipient_key, its common_iv is the same,
 * and its sender_id is the cloud's recipient_id. So we can simulate a
 * leaf encrypt by encrypting *with the cloud's recipientKey/commonIv
 * via the cloud's encrypt0 API* — except we'd need a context whose
 * sender_id matches the cloud's recipient_id. Build one inline.
 */
function freshContexts(): { cloud: OscoreContext; leaf: OscoreContext } {
  const psk = randomBytes(32);
  const eui64 = randomBytes(8);
  const cloud = deriveCloudContext(psk, eui64);
  // Build a fake "leaf" context that mirrors the cloud's: leaf's
  // sender_key ≡ cloud's recipient_key, leaf's recipient_key ≡ cloud's
  // sender_key. Both share the common_iv. The leaf's sender_id is what
  // the wire kid carries (= cloud's recipient_id).
  const leaf: OscoreContext = {
    pskJrc: cloud.pskJrc,
    idContext: cloud.idContext,
    senderId: cloud.recipientId,
    recipientId: cloud.senderId,
    senderKey: cloud.recipientKey,
    recipientKey: cloud.senderKey,
    commonIv: cloud.commonIv,
    senderSequenceNumber: 0,
  };
  return { cloud, leaf };
}

describe('deriveCloudContext', () => {
  it('produces 16-byte keys, 13-byte common IV, and distinct send/recv keys', () => {
    const { cloud } = freshContexts();
    expect(cloud.senderKey.length).toBe(16);
    expect(cloud.recipientKey.length).toBe(16);
    expect(cloud.commonIv.length).toBe(13);
    // The info string differs by id (sender vs recipient), so the
    // derived keys must differ — otherwise an attacker holding one
    // side's keystream could decrypt the other side.
    expect(Buffer.from(cloud.senderKey).equals(Buffer.from(cloud.recipientKey))).toBe(false);
  });

  it('uses low-7 bytes of EUI-64 as the recipient_id (OSCORE nonce constraint)', () => {
    const psk = randomBytes(32);
    const eui64 = Uint8Array.from([0xaa, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77]);
    const cloud = deriveCloudContext(psk, eui64);
    expect(cloud.recipientId.length).toBe(7);
    expect(Array.from(cloud.recipientId)).toEqual([0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77]);
    // Cloud sender_id = "jrc" per wire contract — leaf's recipient_id
    // mirrors this exactly so both sides derive matching keys.
    expect(Array.from(cloud.senderId)).toEqual([0x6a, 0x72, 0x63]);
  });

  it('rejects wrong-length PSK and EUI-64 inputs', () => {
    expect(() => deriveCloudContext(new Uint8Array(31), new Uint8Array(8))).toThrow();
    expect(() => deriveCloudContext(new Uint8Array(32), new Uint8Array(7))).toThrow();
  });
});

describe('oscoreKdf — RFC 8613 §C.1.1 known-answer vector', () => {
  // Master Secret  = 0x0102030405060708090a0b0c0d0e0f10
  // Master Salt    = 0x9e7ca92223786340
  // Sender ID      = (empty)
  // Recipient ID   = 0x01
  // ID Context     = (empty)
  // alg_aead       = AES-CCM-16-64-128 (10)
  //
  // Expected Sender Key  = 0xf0910ed7295e6ad4b54fc793154302ff
  // Expected Recipient Key = 0xffb14e093c94c9cac9471648b4f98710
  // Expected Common IV   = 0x4622d4dd6d944168eefb54987c
  const masterSecret = Buffer.from('0102030405060708090a0b0c0d0e0f10', 'hex');
  const masterSalt = Buffer.from('9e7ca92223786340', 'hex');
  const emptyId = new Uint8Array(0);
  const recipientId = Uint8Array.from([0x01]);
  const emptyIdContext = new Uint8Array(0);

  it('matches expected Sender Key', () => {
    const got = oscoreKdf({
      psk: masterSecret,
      salt: masterSalt,
      id: emptyId,
      idContext: emptyIdContext,
      type: 'Key',
      len: 16,
    });
    expect(Buffer.from(got).toString('hex')).toBe('f0910ed7295e6ad4b54fc793154302ff');
  });

  it('matches expected Recipient Key', () => {
    const got = oscoreKdf({
      psk: masterSecret,
      salt: masterSalt,
      id: recipientId,
      idContext: emptyIdContext,
      type: 'Key',
      len: 16,
    });
    expect(Buffer.from(got).toString('hex')).toBe('ffb14e093c94c9cac9471648b4f98710');
  });

  it('matches expected Common IV', () => {
    const got = oscoreKdf({
      psk: masterSecret,
      salt: masterSalt,
      id: emptyId,
      idContext: emptyIdContext,
      type: 'IV',
      len: 13,
    });
    expect(Buffer.from(got).toString('hex')).toBe('4622d4dd6d944168eefb54987c');
  });
});

describe('CoAP-OSCORE round-trip (leaf request → cloud → response)', () => {
  it('decrypts a simulated leaf POST and echoes token + msg-id', () => {
    const { cloud, leaf } = freshContexts();
    const plaintext = new TextEncoder().encode('hello cloud');
    const message = simulateLeafRequest(leaf, plaintext, {
      token: Uint8Array.from([0xaa, 0xbb]),
      messageId: 0x1234,
    });
    const { plaintext: out, request } = decrypt0(cloud, message, EMPTY_REPLAY);
    expect(Buffer.from(out).toString('utf8')).toBe('hello cloud');
    expect(Buffer.from(request.token).toString('hex')).toBe('aabb');
    expect(request.messageId).toBe(0x1234);
  });

  it('round-trips a 1.5 KB plaintext', () => {
    const { cloud, leaf } = freshContexts();
    const plaintext = randomBytes(1500);
    const message = simulateLeafRequest(leaf, plaintext);
    const { plaintext: out } = decrypt0(cloud, message, EMPTY_REPLAY);
    expect(Buffer.from(out).equals(plaintext)).toBe(true);
  });

  it('encrypt0 produces a CoAP ACK 2.04 echoing request token + msg-id', () => {
    const { cloud, leaf } = freshContexts();
    const reqBytes = simulateLeafRequest(leaf, new TextEncoder().encode('hi'), {
      token: Uint8Array.from([0xde, 0xad, 0xbe, 0xef]),
      messageId: 0x4242,
    });
    const { request } = decrypt0(cloud, reqBytes, EMPTY_REPLAY);
    const responseBytes = encrypt0(
      cloud,
      new TextEncoder().encode('{"status":"pending"}'),
      request,
    );
    // CoAP header: ver=1, type=ACK(2), TKL=4 → byte 0 = 0x64
    expect(responseBytes[0]).toBe(0x64);
    // Code = 2.04 = (2<<5)|4 = 0x44
    expect(responseBytes[1]).toBe(0x44);
    // msg-id echoes 0x4242
    expect((responseBytes[2]! << 8) | responseBytes[3]!).toBe(0x4242);
    // Token echoes 0xdeadbeef
    expect(Buffer.from(responseBytes.subarray(4, 8)).toString('hex')).toBe('deadbeef');
  });

  it('bumps cloud SSN per response and produces distinct ciphertexts', () => {
    const { cloud, leaf } = freshContexts();
    const message = simulateLeafRequest(leaf, new Uint8Array([1]));
    const { request } = decrypt0(cloud, message, EMPTY_REPLAY);
    expect(cloud.senderSequenceNumber).toBe(0);
    const a = encrypt0(cloud, new Uint8Array([1]), request);
    expect(cloud.senderSequenceNumber).toBe(1);
    const b = encrypt0(cloud, new Uint8Array([1]), request);
    expect(cloud.senderSequenceNumber).toBe(2);
    expect(Buffer.from(a).equals(Buffer.from(b))).toBe(false);
  });

  it('rejects a flipped byte in the ciphertext', () => {
    const { cloud, leaf } = freshContexts();
    const message = simulateLeafRequest(leaf, new TextEncoder().encode('integrity matters'));
    const tampered = new Uint8Array(message);
    // Flip a byte near the end (in the ciphertext + tag span).
    tampered[tampered.length - 3] = (tampered[tampered.length - 3] ?? 0) ^ 0x01;
    expect(() => decrypt0(cloud, tampered, EMPTY_REPLAY)).toThrow(/AEAD tag invalid/);
  });

  it("rejects a message whose kid doesn't match the recipient context", () => {
    const { leaf } = freshContexts();
    const message = simulateLeafRequest(leaf, new Uint8Array([0]));
    // Build another context (different EUI-64) — its recipient_id won't
    // match this message's kid.
    const otherCloud = deriveCloudContext(randomBytes(32), randomBytes(8));
    expect(() => decrypt0(otherCloud, message, EMPTY_REPLAY)).toThrow(
      /kid in OSCORE message does not match/,
    );
  });
});

describe('replay window', () => {
  it('accepts strictly-increasing SSNs and advances high-water', () => {
    const { cloud, leaf } = freshContexts();
    let replay = EMPTY_REPLAY;
    for (let i = 0; i < 5; i++) {
      const msg = simulateLeafRequest(leaf, new Uint8Array([i]));
      replay = decrypt0(cloud, msg, replay).newReplay;
    }
    expect(replay.highWater).toBe(4);
  });

  it('rejects a replayed message (same SSN twice)', () => {
    const { cloud, leaf } = freshContexts();
    const msg = simulateLeafRequest(leaf, new Uint8Array([0]));
    const { newReplay } = decrypt0(cloud, msg, EMPTY_REPLAY);
    expect(() => decrypt0(cloud, msg, newReplay)).toThrow(/replay/);
  });

  it('rejects an SSN far below the window', () => {
    const { cloud, leaf } = freshContexts();
    let replay = EMPTY_REPLAY;
    for (let i = 0; i < 100; i++) {
      const msg = simulateLeafRequest(leaf, new Uint8Array([i]));
      replay = decrypt0(cloud, msg, replay).newReplay;
    }
    // Forge an "ancient" message at SSN=5 (way below the window).
    leaf.senderSequenceNumber = 5;
    const ancient = simulateLeafRequest(leaf, new Uint8Array([0]));
    expect(() => decrypt0(cloud, ancient, replay)).toThrow(/replay/);
  });

  it('accepts an in-window SSN that was not yet seen', () => {
    const { cloud, leaf } = freshContexts();
    leaf.senderSequenceNumber = 10;
    const m10 = simulateLeafRequest(leaf, new Uint8Array([0]));
    let replay = decrypt0(cloud, m10, EMPTY_REPLAY).newReplay;
    expect(replay.highWater).toBe(10);
    // In-window SSN=7, not yet seen — must accept.
    leaf.senderSequenceNumber = 7;
    const m7 = simulateLeafRequest(leaf, new Uint8Array([0]));
    replay = decrypt0(cloud, m7, replay).newReplay;
    expect(replay.highWater).toBe(10);
    // Replaying m7 → reject.
    expect(() => decrypt0(cloud, m7, replay)).toThrow(/replay/);
  });
});

describe('replay bitmap (de)serialisation', () => {
  it('round-trips arbitrary bitmaps to 8 big-endian bytes', () => {
    const cases = [0n, 1n, 0xffn, 0x12_34_56_78_9a_bc_de_f0n, (1n << 64n) - 1n];
    for (const v of cases) {
      const bytes = encodeReplayBitmap(v);
      expect(bytes.length).toBe(8);
      expect(decodeReplayBitmap(bytes)).toBe(v);
    }
  });
});

describe('management round trip (cloud request → leaf response)', () => {
  const UNPROVISION = Uint8Array.from([0xa1, 0x01, 0x01]);
  const token = Uint8Array.from([0xde, 0xad, 0xbe, 0xef]);
  const contexts = () => {
    const cloud = deriveCloudContext(randomBytes(32), randomBytes(8));
    return { cloud, leaf: mirrorLeafContext(cloud) };
  };

  it('encrypts a CON POST /mgmt the leaf decrypts with its own context', () => {
    const { cloud, leaf } = contexts();
    const { message, pivBytes } = encryptRequest(cloud, {
      token,
      messageId: 0x1234,
      piv: 300,
      payload: UNPROVISION,
    });
    expect(peekCoapHeader(message)).toMatchObject({ type: 0, code: 0x02, messageId: 0x1234 });
    expect(Array.from(pivBytes)).toEqual([0x01, 0x2c]);

    const got = leafReceive(leaf, message, EMPTY_REPLAY);
    expect(got.plaintext).toEqual(UNPROVISION);
    expect(got.inner.code).toBe(0x02); // inner POST
    expect(got.request.kid).toEqual(Uint8Array.from([0x6a, 0x72, 0x63])); // "jrc"
    const opts = Object.fromEntries(got.inner.options.map((o) => [o.number, Array.from(o.value)]));
    expect(opts[COAP_OPTION.uriPath]).toEqual(Array.from(new TextEncoder().encode('mgmt')));
    expect(opts[COAP_OPTION.contentFormat]).toEqual([60]);
    expect(opts[COAP_OPTION.echo]).toBeUndefined();
  });

  it('decrypts a 2.04 that reuses the request nonce (no Partial IV)', () => {
    const { cloud, leaf } = contexts();
    const req = encryptRequest(cloud, { token, messageId: 7, piv: 5, payload: UNPROVISION });
    const { request } = leafReceive(leaf, req.message, EMPTY_REPLAY);
    const res = decryptResponse(cloud, leafRespond(leaf, request, 0x44), req.pivBytes);
    expect(res).toEqual({ code: 0x44, echo: null, payload: new Uint8Array(0) });
  });

  it('decrypts the 4.01 Echo challenge with the leaf PIV, kid and kid context', () => {
    const { cloud, leaf } = contexts();
    const req = encryptRequest(cloud, { token, messageId: 8, piv: 6, payload: UNPROVISION });
    const { request } = leafReceive(leaf, req.message, EMPTY_REPLAY);
    const echo = randomBytes(8);
    const res = decryptResponse(
      cloud,
      leafRespond(leaf, request, 0x81, { echo, ownPiv: 0 }),
      req.pivBytes,
    );
    expect(res.code).toBe(0x81);
    expect(res.echo).toEqual(new Uint8Array(echo));
  });

  it('carries the Echo back on the retry, under a fresh PIV the leaf accepts', () => {
    const { cloud, leaf } = contexts();
    const first = encryptRequest(cloud, { token, messageId: 9, piv: 10, payload: UNPROVISION });
    const r1 = leafReceive(leaf, first.message, EMPTY_REPLAY);
    const echo = Uint8Array.from(randomBytes(8));
    const retry = encryptRequest(cloud, {
      token: Uint8Array.from([1, 2, 3, 4]),
      messageId: 10,
      piv: 11,
      payload: UNPROVISION,
      echo,
    });
    const r2 = leafReceive(leaf, retry.message, r1.newReplay);
    const echoOpt = r2.inner.options.find((o) => o.number === COAP_OPTION.echo);
    expect(echoOpt?.value).toEqual(echo);
    // The leaf's replay window refuses the first request's PIV a second time.
    expect(() => leafReceive(leaf, first.message, r2.newReplay)).toThrow(/replay/);
  });

  it('rejects a tampered response, a foreign kid context and an unprotected error', () => {
    const { cloud, leaf } = contexts();
    const req = encryptRequest(cloud, { token, messageId: 11, piv: 12, payload: UNPROVISION });
    const { request } = leafReceive(leaf, req.message, EMPTY_REPLAY);

    const tampered = leafRespond(leaf, request, 0x44);
    tampered[tampered.length - 1] = (tampered[tampered.length - 1] ?? 0) ^ 0x01;
    expect(() => decryptResponse(cloud, tampered, req.pivBytes)).toThrow(/AEAD/);

    const otherLeaf = { ...leaf, idContext: randomBytes(8) };
    const foreign = leafRespond(otherLeaf, request, 0x81, { echo: randomBytes(8), ownPiv: 1 });
    expect(() => decryptResponse(cloud, foreign, req.pivBytes)).toThrow(/kid context/);

    const plain = buildCoapMessage({
      type: 2,
      code: 0x81,
      messageId: request.messageId,
      token: request.token,
      oscoreOptionValue: new Uint8Array(0),
      payload: new Uint8Array(0),
    }).subarray(0, 4 + token.length); // drop the OSCORE option entirely
    expect(() => decryptResponse(cloud, plain, req.pivBytes)).toThrow(/no OSCORE option/);
  });

  it('round-trips inner options with running and extended deltas', () => {
    const echo = Uint8Array.from([9, 8, 7, 6, 5, 4, 3, 2]);
    const bytes = encodeInnerPlaintext(
      0x02,
      [
        { number: COAP_OPTION.echo, value: echo },
        { number: COAP_OPTION.uriPath, value: Uint8Array.from([0x6d]) },
      ],
      Uint8Array.from([0xa0]),
    );
    // Uri-Path (delta 11), then Echo: delta 241 → nibble 13 + ext byte 228.
    expect(Array.from(bytes.subarray(0, 5))).toEqual([0x02, 0xb1, 0x6d, 0xd8, 228]);
    const back = decodeInnerPlaintext(bytes);
    expect(back.options.map((o) => o.number)).toEqual([COAP_OPTION.uriPath, COAP_OPTION.echo]);
    expect(back.options[1]?.value).toEqual(echo);
    expect(back.payload).toEqual(Uint8Array.from([0xa0]));
  });
});
