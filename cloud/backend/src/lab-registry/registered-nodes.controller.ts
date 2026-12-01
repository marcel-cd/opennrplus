// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Controller, Get, Inject, UseGuards } from '@nestjs/common';
import type { NodeRegistryEntry } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { LabRegistryService } from './lab-registry.service.js';

/**
 * The operator's view of the lab registry: every node the lab tool has
 * registered, with its claim state, before and after it joins. Read
 * only, never the PSK (NodeRegistryEntry has none).
 */
@Controller('registered-nodes')
@UseGuards(OperatorGuard)
export class RegisteredNodesController {
  constructor(@Inject(LabRegistryService) private readonly svc: LabRegistryService) {}

  @Get()
  list(): Promise<NodeRegistryEntry[]> {
    return this.svc.list();
  }
}
