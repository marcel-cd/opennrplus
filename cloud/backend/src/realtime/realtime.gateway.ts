// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import {
  type OnGatewayConnection,
  type OnGatewayDisconnect,
  WebSocketGateway,
  WebSocketServer,
} from '@nestjs/websockets';
import type { Device, DiagLive, Gateway, GatewayAudit } from '@opennrplus/shared';
import type { Server, Socket } from 'socket.io';
import type { AuthInstance } from '../auth/auth.instance.js';
import { AUTH } from '../auth/auth.module.js';
import { toFetchHeaders } from '../common/operator.guard.js';
import { env } from '../config/env.js';

/**
 * Operator push channel (Socket.IO on /api/realtime). A client joins after
 * presenting a valid session cookie; with one operator and one network
 * there is a single room.
 */
@Injectable()
@WebSocketGateway({
  path: '/api/realtime',
  cors: {
    credentials: true,
    origin: (origin: string | undefined, cb: (err: Error | null, allow?: boolean) => void) => {
      if (!origin || env.AUTH_TRUSTED_ORIGINS.includes(origin)) return cb(null, true);
      return cb(new Error(`cors: ${origin} not allowed`));
    },
  },
})
export class RealtimeGateway implements OnGatewayConnection, OnGatewayDisconnect {
  static readonly ROOM = 'operator';
  private readonly log = new Logger('Realtime');

  @WebSocketServer() server!: Server;

  constructor(@Inject(AUTH) private readonly auth: AuthInstance) {}

  async handleConnection(client: Socket) {
    try {
      const cookie = client.handshake.headers.cookie ?? '';
      const session = await this.auth.api.getSession({ headers: toFetchHeaders({ cookie }) });
      if (!session) {
        client.emit('error', { code: 'unauthorized' });
        client.disconnect(true);
        return;
      }
      client.join(RealtimeGateway.ROOM);
      client.data.userId = session.user.id;
      client.emit('ready', {});
    } catch (err) {
      this.log.error(`connection auth failed: ${(err as Error).message}`);
      client.disconnect(true);
    }
  }

  handleDisconnect(client: Socket) {
    this.log.debug(`client ${client.id} disconnected`);
  }

  /** A gateway row changed (heartbeat, claim, enrol, edit); full row. */
  publishGatewayUpdate(gateway: Gateway): void {
    this.emit('gateway:update', gateway);
  }

  publishGatewayRemove(gatewayId: string): void {
    this.emit('gateway:remove', { id: gatewayId });
  }

  /** A new `gateway_audit` row, so open audit lists prepend it. */
  publishGatewayAudit(audit: GatewayAudit): void {
    this.emit('gateway:audit', audit);
  }

  /** A device row changed (status report, rename, commit); full row. */
  publishDeviceUpdate(device: Device): void {
    this.emit('device:update', device);
  }

  publishDeviceRemove(deviceId: string): void {
    this.emit('device:remove', { id: deviceId });
  }

  /** A reporter's latest diagnostics round (plan 6.3b, live only). */
  publishDiagLive(entry: DiagLive): void {
    this.emit('diag:update', entry);
  }

  /**
   * "Refetch what starts with this key" — for lists that are cheaper to
   * reload than to patch (pending claims, devices after a commit).
   */
  publishCacheInvalidate(queryKey: readonly unknown[]): void {
    this.emit('cache:invalidate', { queryKey });
  }

  // Best-effort: a push failure must never break the mutation behind it.
  private emit(event: string, payload: unknown): void {
    try {
      this.server?.to(RealtimeGateway.ROOM).emit(event, payload);
    } catch (err) {
      this.log.warn(`emit ${event} failed: ${(err as Error).message}`);
    }
  }
}
