// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { JoinNodeUplink } from '@opennrplus/shared';
import { and, eq } from 'drizzle-orm';
import { pgMessage } from '../common/pg-error.js';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type NodeRegistryRow, nodeRegistry } from '../db/schema/node-registry.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { openRecord, sealRecord } from '../secrets/join-record-secret.js';
import { SecretBox } from '../secrets/secret-box.js';
import { NeedLimiter, needRefusal, recordVerdict } from './join-record.rules.js';

/**
 * The join servers of a network share each member's join record through
 * the cloud (doc/architecture.org J3). A gateway's join server
 * sends a member changes and new keys protected with a secret from that
 * node's join; only the gateway that admitted the node has it. So the
 * gateway reports the record with its join reports, the cloud keeps the
 * newest one with the gateway that holds it, and a gateway that serves a
 * node without its record — added again, a new board, one the node moved
 * to — asks for it (`need`) and gets it on `tb/<gw>/join/cmd`.
 *
 * The record is a secret the cloud does not read: its octets go to the
 * database (encrypted, secrets/secret-box.ts) and to the asking gateway,
 * never to a log, the audit, the API or the realtime channel. Which report
 * wins: join-record.rules.ts.
 */
@Injectable()
export class JoinRecordService {
  private readonly log = new Logger('JoinRecord');
  private readonly answered = new NeedLimiter();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(SecretBox) private readonly box: SecretBox,
  ) {}

  /**
   * A report of a joined node, with its record or without: kept when the
   * report wins. `row` is the registry's row before the report; the node is
   * committed by now (the statement holds that too).
   */
  async reported(
    gatewayCode: string,
    n: JoinNodeUplink,
    row: Pick<NodeRegistryRow, 'joinRecord' | 'joinRecordGateway' | 'secretsVersion'> | undefined,
  ): Promise<void> {
    const eui64 = Buffer.from(n.eui64Hex, 'hex');
    const holder = row?.joinRecordGateway ?? null;
    // One that does not open (another key) counts as none: the report replaces it.
    const stored = row ? openRecord(this.box, eui64, row) : null;
    const verdict = recordVerdict({
      change: n.change,
      hasRecord: n.joinRecordHex !== undefined,
      reporter: gatewayCode,
      holder,
      stored: stored != null,
    });
    if (verdict === 'stale') {
      this.log.debug(
        `node ${n.eui64Hex}: join record from gateway ${gatewayCode} (${n.change}) left aside, ` +
          `${holder ?? 'a gateway that is gone'} held the one kept`,
      );
    }
    if (verdict !== 'take' || n.joinRecordHex === undefined) return;
    const record = Buffer.from(n.joinRecordHex, 'hex');
    if (holder === gatewayCode && stored?.equals(record)) {
      return; // the one the cloud has
    }
    try {
      await this.db
        .update(nodeRegistry)
        .set({
          ...sealRecord(this.box, eui64, record),
          joinRecordGateway: gatewayCode,
          joinRecordAt: new Date(),
        })
        .where(and(eq(nodeRegistry.eui64, eui64), eq(nodeRegistry.claimState, 'committed')));
    } catch (err) {
      // Not `err.message`: Drizzle's repeats the parameters, the record among them.
      this.log.error(`node ${n.eui64Hex}: its join record was not kept — ${pgMessage(err)}`);
      return;
    }
    const line = `node ${n.eui64Hex}: join record from gateway ${gatewayCode} kept (${n.change})`;
    if (holder === gatewayCode) this.log.debug(line);
    else this.log.log(line);
  }

  /**
   * A gateway serves a node and has no record of its join: the record to
   * that gateway, which holds it from now on, or word that the cloud has
   * none. Only for a node joined in this network; at most one answer per
   * gateway and node a minute. A record that goes to another gateway than
   * the one that held it is audited.
   */
  async need(
    gateway: { id: string; code: string },
    n: JoinNodeUplink,
    row: NodeRegistryRow | undefined,
  ): Promise<void> {
    if (!this.answered.allow(`${gateway.code}/${n.eui64Hex}`)) return;
    const asks = `gateway ${gateway.code} asks for the join record of node ${n.eui64Hex}`;
    const refusal = needRefusal(row, n.longRdId);
    if (!row || refusal) {
      this.log.warn(`${asks}: ${refusal} — no answer`);
      return;
    }
    // One that does not open (another key) is none either: the holder
    // reports it again after its next connect.
    const record = openRecord(this.box, row.eui64, row);
    if (!record) {
      this.publisher.publishNodeRecord(gateway.code, { eui64Hex: n.eui64Hex, none: true });
      this.log.log(`${asks}: the cloud has none`);
      return;
    }
    const from = row.joinRecordGateway;
    const moves = from !== gateway.code;
    if (moves) {
      // The holder before the answer: were the answer lost, the gateway asks
      // again; were the holder not kept, its later reports would count as stale.
      await this.db
        .update(nodeRegistry)
        .set({ joinRecordGateway: gateway.code })
        .where(eq(nodeRegistry.eui64, row.eui64));
    }
    this.publisher.publishNodeRecord(gateway.code, {
      eui64Hex: n.eui64Hex,
      joinRecord: record,
      publicKey: row.publicKey,
      longRdId: row.longRdId ?? 0,
      hwModel: row.hwModel ?? 0,
    });
    if (moves) {
      await this.audit.record({
        gatewayId: gateway.id,
        event: 'node_record_given',
        detail: { eui64: n.eui64Hex, from, to: gateway.code },
      });
    }
    this.log.log(
      `${asks}: given${moves ? `, ${from ?? 'a gateway that is gone'} held it before` : ''}`,
    );
  }
}
