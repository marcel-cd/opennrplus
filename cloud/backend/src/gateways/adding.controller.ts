// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  Body,
  Controller,
  Get,
  HttpCode,
  Inject,
  Param,
  ParseUUIDPipe,
  Post,
  Req,
  Res,
  UseGuards,
} from '@nestjs/common';
import { AddGatewayInput } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import type { FastifyReply, FastifyRequest } from 'fastify';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { env } from '../config/env.js';
import { cameDirect } from './adding.rules.js';
import { GatewayAddingService } from './adding.service.js';
import { PairingCodesService } from './pairing-codes.service.js';
import { PkiService } from './pki.service.js';

/** Adding a gateway without a factory registration (rule G1, plan 2.7). */
@Controller('gateways')
export class GatewayAddingController {
  constructor(
    @Inject(GatewayAddingService) private readonly adding: GatewayAddingService,
    @Inject(PairingCodesService) private readonly codes: PairingCodesService,
    @Inject(PkiService) private readonly pki: PkiService,
  ) {}

  /**
   * Gateway-facing, no session: a gateway without a certificate says
   * hello (protobuf, proto/cloud-enrol_001.proto) until it is answered
   * with one. Without a pairing code only from the cloud's LAN.
   */
  @Post('hello')
  async hello(@Req() req: FastifyRequest, @Res() res: FastifyReply): Promise<void> {
    if (!Buffer.isBuffer(req.body)) {
      throw new BadRequestException('hello expects application/x-protobuf');
    }
    let msg: onrp.cloud.HelloRequest;
    try {
      msg = onrp.cloud.HelloRequest.decode(req.body);
    } catch (err) {
      throw new BadRequestException(`malformed hello: ${(err as Error).message}`);
    }
    if (!msg.csrDer?.length || msg.csrDer.length > 1024) {
      throw new BadRequestException('hello without a certificate request');
    }
    const r = await this.adding.hello({
      csrDer: new Uint8Array(msg.csrDer),
      hwModel: msg.hwModel,
      firmware: (msg.firmware ?? '').slice(0, 48),
      pairingCode: msg.pairingCode ?? '',
      // Not req.ip: that is what a proxy's header says.
      remoteIp: req.socket.remoteAddress,
      direct: cameDirect(req.headers),
    });
    const State = onrp.cloud.HelloResponse.State;
    const body =
      r.state === 'added'
        ? onrp.cloud.HelloResponse.create({
            state: State.ADDED,
            gatewayCode: r.code,
            enrol: {
              certDer: r.certDer,
              chainCertsDer: this.pki.chainDer(),
              brokerHost: env.MQTT_HOST,
              brokerPort: env.MQTT_TLS_PORT,
              validUntilUnix: Math.floor(r.validUntil.getTime() / 1000),
            },
          })
        : onrp.cloud.HelloResponse.create({
            state: r.state === 'pending' ? State.PENDING : State.REFUSED,
          });
    const buf = Buffer.from(onrp.cloud.HelloResponse.encode(body).finish());
    await res
      .code(200)
      .type('application/x-protobuf')
      .header('Content-Length', buf.byteLength)
      .send(buf);
  }

  @Get('found')
  @UseGuards(OperatorGuard)
  found() {
    return this.adding.found();
  }

  @Post('found/:id/add')
  @UseGuards(OperatorGuard)
  add(
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(AddGatewayInput)) input: AddGatewayInput,
    @OperatorId() actor: string,
  ) {
    return this.adding.add(id, input, actor);
  }

  @Post('found/:id/ignore')
  @HttpCode(204)
  @UseGuards(OperatorGuard)
  async ignore(@Param('id', new ParseUUIDPipe()) id: string): Promise<void> {
    await this.adding.ignore(id);
  }

  @Post('pairing-code')
  @UseGuards(OperatorGuard)
  pairingCode(
    @Body(new ZodValidationPipe(AddGatewayInput)) input: AddGatewayInput,
    @OperatorId() actor: string,
    @Req() req: FastifyRequest,
  ) {
    return this.codes.create(input, actor, req.headers.origin);
  }
}
