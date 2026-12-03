// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Body, Controller, Get, Inject, Post, UseGuards } from '@nestjs/common';
import { type NodeRegistryEntry, RegisterNodeInput } from '@opennrplus/shared';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { LabRegistryService } from './lab-registry.service.js';

/**
 * The operator's view of the node registry: every node registered, with
 * its claim state, before and after it joins; and the operator's own
 * registration of a node's public key (plan 6.3c, J2 Known) — what the
 * lab tool does with the registry token. Never a secret: the node made
 * its key pair itself (K1).
 */
@Controller('registered-nodes')
@UseGuards(OperatorGuard)
export class RegisteredNodesController {
  constructor(
    @Inject(LabRegistryService) private readonly svc: LabRegistryService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  @Get()
  list(): Promise<NodeRegistryEntry[]> {
    return this.svc.list();
  }

  @Post()
  async register(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(RegisterNodeInput)) input: RegisterNodeInput,
  ): Promise<NodeRegistryEntry> {
    const entry = await this.svc.register(input);
    await this.audit.record({
      gatewayId: null,
      event: 'node_registered',
      detail: { serial: input.serial, eui64: input.eui64, actorUserId: userId },
    });
    return entry;
  }
}
