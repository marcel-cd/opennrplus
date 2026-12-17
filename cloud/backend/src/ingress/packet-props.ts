// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** What the ingress reads of a publish's MQTT 5 properties. */
export interface PacketProps {
  /**
   * The connection's certificate fingerprint: a broker that knows it
   * (EMQX) forwards it per message as the user property
   * `cert-fingerprint`; Mosquitto doesn't (GatewayCheckService).
   */
  certFingerprint: string | null;
  contentType: string | null;
  /** The sender's correlation data, as it came; undefined: none. */
  correlationData?: Buffer;
}

export function packetProps(packet: unknown): PacketProps {
  const props = (
    packet as {
      properties?: {
        userProperties?: Record<string, string | string[]>;
        contentType?: string;
        correlationData?: Buffer;
      };
    }
  ).properties;
  let certFingerprint: string | null = null;
  const rawFp = props?.userProperties?.['cert-fingerprint'];
  if (typeof rawFp === 'string') certFingerprint = rawFp;
  else if (Array.isArray(rawFp) && typeof rawFp[0] === 'string') certFingerprint = rawFp[0];
  return {
    certFingerprint,
    contentType: props?.contentType ?? null,
    ...(props?.correlationData?.length ? { correlationData: props.correlationData } : {}),
  };
}
