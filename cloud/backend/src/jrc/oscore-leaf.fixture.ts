// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createCipheriv } from 'node:crypto';
import {
  buildCoapMessage,
  COAP_OPTION,
  constructAad,
  constructNonce,
  decrypt0,
  encodeInnerPlaintext,
  encodePiv,
  type OscoreContext,
  type ReplayState,
} from './oscore-codec.js';

// Leaf side of the OSCORE pair for specs: the server role of
// proto/docs/cojp-mgmt.md, built from the cloud context's mirror image.

export function mirrorLeafContext(cloud: OscoreContext): OscoreContext {
  return {
    pskJrc: cloud.pskJrc,
    idContext: cloud.idContext,
    senderId: cloud.recipientId,
    recipientId: cloud.senderId,
    senderKey: cloud.recipientKey,
    recipientKey: cloud.senderKey,
    commonIv: cloud.commonIv,
    senderSequenceNumber: 0,
  };
}

/** Decrypt a cloud request as the node does (its replay window included). */
export function leafReceive(leaf: OscoreContext, message: Uint8Array, replay: ReplayState) {
  return decrypt0(leaf, message, replay);
}

/**
 * The node's piggybacked ACK. Without `ownPiv` the response reuses the
 * request nonce (empty OSCORE option); with it — the 4.01 Echo challenge
 * — it carries its own PIV, kid and kid context.
 */
export function leafRespond(
  leaf: OscoreContext,
  request: { token: Uint8Array; messageId: number; pivBytes: Uint8Array },
  code: number,
  opts: { echo?: Uint8Array; ownPiv?: number } = {},
): Uint8Array {
  const plaintext = encodeInnerPlaintext(
    code,
    opts.echo ? [{ number: COAP_OPTION.echo, value: opts.echo }] : [],
    new Uint8Array(0),
  );
  let nonce: Buffer;
  let optionValue: Uint8Array;
  if (opts.ownPiv === undefined) {
    nonce = constructNonce(leaf.commonIv, leaf.recipientId, request.pivBytes);
    optionValue = new Uint8Array(0);
  } else {
    const piv = encodePiv(opts.ownPiv);
    nonce = constructNonce(leaf.commonIv, leaf.senderId, piv);
    // flag: h=1 (kid context), k=1 (kid), n = PIV length.
    const flag = (1 << 4) | (1 << 3) | piv.length;
    optionValue = Uint8Array.from([
      flag,
      ...piv,
      leaf.idContext.length,
      ...leaf.idContext,
      ...leaf.senderId,
    ]);
  }
  const cipher = createCipheriv('aes-128-ccm', leaf.senderKey, nonce, { authTagLength: 8 });
  cipher.setAAD(constructAad(leaf.recipientId, request.pivBytes), {
    plaintextLength: plaintext.length,
  });
  const body = Buffer.concat([cipher.update(plaintext), cipher.final(), cipher.getAuthTag()]);
  return buildCoapMessage({
    type: 2, // ACK
    code: 0x44, // outer 2.04, as for every OSCORE response
    messageId: request.messageId,
    token: request.token,
    oscoreOptionValue: optionValue,
    payload: body,
  });
}
