// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Eui64Hex, type PendingClaim, RejectClaimInput } from '@opennrplus/shared';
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
import { OperatorGuard } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { JrcService } from './jrc.service.js';

/**
 * Operator surface of the CoJP join. Approve / reject only flip flags on
 * the `node_registry` row; the node's next polled Join_Request reads them.
 */
@Controller()
@UseGuards(OperatorGuard)
export class JrcController {
  constructor(@Inject(JrcService) private readonly jrc: JrcService) {}

  /** Claims not committed: `pending_admin` to act on, `blocked` to look into. */
  @Get('pending-claims')
  async pending(): Promise<PendingClaim[]> {
    const rows = await this.jrc.listPending();
    return rows.map((r) => ({
      serial: r.serial,
      eui64: Buffer.from(r.eui64).toString('hex'),
      claimState: r.claimState,
      adminApproved: r.adminApproved,
      blockedReason: r.blockedReason,
      changedAt: r.claimStateChangedAt,
    }));
  }

  @Post('devices/:eui64/approve')
  @HttpCode(202)
  async approve(@Param('eui64') eui64Hex: string) {
    const outcome = await this.jrc.approveClaim(parseEui64(eui64Hex));
    if (!outcome.ok) {
      if (outcome.reason === 'not_found') {
        throw new NotFoundException(`no pending claim for eui64=${eui64Hex}`);
      }
      throw new BadRequestException(`cannot approve: ${outcome.reason}`);
    }
    return { ok: true, serial: outcome.row.serial };
  }

  @Post('devices/:eui64/reject')
  @HttpCode(202)
  async reject(
    @Param('eui64') eui64Hex: string,
    @Body(new ZodValidationPipe(RejectClaimInput)) input: RejectClaimInput,
  ) {
    const outcome = await this.jrc.rejectClaim(parseEui64(eui64Hex), input.reason);
    if (!outcome.ok) throw new NotFoundException(`no claim for eui64=${eui64Hex}`);
    return { ok: true, serial: outcome.row.serial };
  }
}

function parseEui64(hex: string): Uint8Array {
  const parsed = Eui64Hex.safeParse(hex);
  if (!parsed.success) {
    throw new BadRequestException(parsed.error.issues[0]?.message ?? 'invalid eui64');
  }
  return new Uint8Array(Buffer.from(parsed.data, 'hex'));
}
