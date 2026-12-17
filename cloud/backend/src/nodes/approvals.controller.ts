// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  Body,
  Controller,
  Get,
  HttpCode,
  Inject,
  NotFoundException,
  Param,
  Post,
  UseGuards,
} from '@nestjs/common';
import { Eui64Hex, type PendingClaim, RejectClaimInput } from '@opennrplus/shared';
import { OperatorGuard } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { ApprovalsService } from './approvals.service.js';
import { keyFingerprint } from './registry-code.js';

/** The operator's surface for pending joins (J2 Remote). */
@Controller()
@UseGuards(OperatorGuard)
export class ApprovalsController {
  constructor(@Inject(ApprovalsService) private readonly approvals: ApprovalsService) {}

  @Get('pending-claims')
  async pending(): Promise<PendingClaim[]> {
    const rows = await this.approvals.listPending();
    return rows.map((r) => ({
      serial: r.serial,
      eui64: Buffer.from(r.eui64).toString('hex'),
      claimState: r.claimState,
      adminApproved: r.adminApproved,
      blockedReason: r.blockedReason,
      changedAt: r.claimStateChangedAt,
      keyFingerprint: r.publicKey ? keyFingerprint(r.publicKey) : null,
      hwModel: r.hwModel,
      gatewayCode: r.gatewayCode,
    }));
  }

  @Post('devices/:eui64/approve')
  @HttpCode(202)
  async approve(@Param('eui64') eui64Hex: string) {
    const outcome = await this.approvals.approve(parseEui64(eui64Hex));
    if (!outcome.ok) {
      if (outcome.reason === 'not_found') {
        throw new NotFoundException(`no pending join for eui64=${eui64Hex}`);
      }
      throw new BadRequestException(`cannot approve: ${outcome.reason}`);
    }
    return { ok: true, eui64: eui64Hex };
  }

  @Post('devices/:eui64/reject')
  @HttpCode(202)
  async reject(
    @Param('eui64') eui64Hex: string,
    @Body(new ZodValidationPipe(RejectClaimInput)) input: RejectClaimInput,
  ) {
    const outcome = await this.approvals.reject(parseEui64(eui64Hex), input.reason);
    if (!outcome.ok) throw new NotFoundException(`no node with eui64=${eui64Hex}`);
    return { ok: true, eui64: eui64Hex };
  }
}

function parseEui64(hex: string): Uint8Array {
  const parsed = Eui64Hex.safeParse(hex);
  if (!parsed.success) {
    throw new BadRequestException(parsed.error.issues[0]?.message ?? 'invalid eui64');
  }
  return new Uint8Array(Buffer.from(parsed.data, 'hex'));
}
