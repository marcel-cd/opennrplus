// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  Body,
  Controller,
  Delete,
  Get,
  Header,
  HttpCode,
  Inject,
  Logger,
  Param,
  ParseUUIDPipe,
  Patch,
  Post,
  Req,
  Res,
  UseGuards,
} from '@nestjs/common';
import {
  ClaimGatewayInput,
  EnrolGatewayInput,
  ReorderGatewaysInput,
  UpdateGatewayInput,
} from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import type { FastifyReply, FastifyRequest } from 'fastify';
import { OperatorGuard, OperatorId } from '../common/operator.guard.js';
import { ZodValidationPipe } from '../common/zod-validation.pipe.js';
import { env } from '../config/env.js';
import { GatewayAuditService } from './audit.service.js';
import { GatewaysService } from './gateways.service.js';
import { PkiService } from './pki.service.js';

@Controller('gateways')
export class GatewaysController {
  private readonly log = new Logger('GatewaysController');

  constructor(
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
    @Inject(PkiService) private readonly pki: PkiService,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
  ) {}

  // === Gateway-facing endpoints, no session ===

  /**
   * Enrolment: the gateway POSTs serial + claim token + CSR and gets an
   * mTLS client cert. The (serial, token) pair is the credential, hence no
   * session. Protobuf (proto/cloud-enrol_001.proto), the gateway's only
   * HTTPS call; it keeps a JSON parser out of the gateway image.
   */
  @Post('enrol')
  async enrol(@Req() req: FastifyRequest, @Res() res: FastifyReply): Promise<void> {
    // Non-passthrough Res: with `passthrough` + a returned Buffer, Nest sent
    // the cert DER instead of the envelope (`30 82` on the wire).
    const body = req.body;
    if (!Buffer.isBuffer(body)) {
      throw new BadRequestException(
        'enrol expects application/x-protobuf; resend with the right Content-Type',
      );
    }

    // protobufjs defaults omitted fields, so Zod still checks the shape
    // before anything reaches the registry.
    let decoded: onrp.cloud.EnrolRequest;
    try {
      decoded = onrp.cloud.EnrolRequest.decode(body);
    } catch (err) {
      throw new BadRequestException(`malformed enrol body: ${(err as Error).message}`);
    }
    const parsed: EnrolGatewayInput = EnrolGatewayInput.parse({
      serial: decoded.serial,
      claimToken: decoded.claimToken,
      csrDer:
        decoded.csrDer instanceof Uint8Array ? decoded.csrDer : new Uint8Array(decoded.csrDer),
    });

    const result = await this.gateways.enrol(parsed);

    // Fleet stays absent without network keys: the gateway commits the
    // binding only when every field is present.
    const response = onrp.cloud.EnrolResponse.create({
      certDer: result.cert.certDer,
      chainCertsDer: result.cert.chainCertsDer,
      brokerHost: env.MQTT_HOST,
      brokerPort: env.MQTT_TLS_PORT,
      validUntilUnix: Math.floor(result.cert.validUntil.getTime() / 1000),
      // The enrol protobuf keeps its `_001` field names until the gateway
      // host takes the network parameters to the radio (plan 2.4):
      // fleet_id = Network ID, fleet_k1_key / fleet_k2_key = MAC integrity /
      // cipher key, gateway_short_addr = its Long RD ID; fleet_pan has no
      // meaning in OpenNR+ (0).
      fleet: result.network
        ? onrp.cloud.EnrolResponse.Fleet.create({
            fleetId: result.network.networkId,
            fleetPan: 0,
            fleetK1Key: result.network.macIntegrityKey,
            fleetK2Key: result.network.macCipherKey,
            gatewayShortAddr: result.network.gatewayLongRdId ?? 0,
          })
        : null,
    });
    const encoded = onrp.cloud.EnrolResponse.encode(response).finish();
    const responseBuf = Buffer.from(encoded);

    // Starts with `0a` (field 1, cert_der) when correct; visible without a tcpdump.
    this.log.debug(
      `enrol response: ${responseBuf.byteLength} B, first 16: ${responseBuf
        .subarray(0, 16)
        .toString('hex')}`,
    );

    await res
      .code(200)
      .type('application/x-protobuf')
      .header('Content-Length', responseBuf.byteLength)
      .send(responseBuf);
  }

  /**
   * PEM-encoded certificate revocation list. Brokers (Mosquitto / EMQX)
   * fetch this on a timer and refuse connections from listed serials.
   */
  @Get('crl.pem')
  @Header('Content-Type', 'application/x-pem-file')
  async crl(@Res({ passthrough: true }) res: FastifyReply) {
    const pem = await this.pki.crlPem();
    res.header('Cache-Control', 'public, max-age=60');
    return pem;
  }

  // === Operator endpoints ===

  @Get()
  @UseGuards(OperatorGuard)
  list() {
    return this.gateways.list();
  }

  // Above `:id` so the literal segment isn't parsed as a UUID.
  @Post('reorder')
  @UseGuards(OperatorGuard)
  @HttpCode(204)
  async reorder(@Body(new ZodValidationPipe(ReorderGatewaysInput)) input: ReorderGatewaysInput) {
    await this.gateways.reorder(input);
  }

  /** Operator claim with the gateway's (serial, claimToken), checked against the registry. */
  @Post('claim')
  @UseGuards(OperatorGuard)
  claim(
    @OperatorId() userId: string,
    @Body(new ZodValidationPipe(ClaimGatewayInput)) input: ClaimGatewayInput,
  ) {
    return this.gateways.claim(input, userId);
  }

  @Get(':id')
  @UseGuards(OperatorGuard)
  get(@Param('id', new ParseUUIDPipe()) id: string) {
    return this.gateways.get(id);
  }

  @Get(':id/audit')
  @UseGuards(OperatorGuard)
  async auditLog(@Param('id', new ParseUUIDPipe()) id: string) {
    await this.gateways.get(id);
    return this.audit.list(id);
  }

  @Patch(':id')
  @UseGuards(OperatorGuard)
  update(
    @Param('id', new ParseUUIDPipe()) id: string,
    @Body(new ZodValidationPipe(UpdateGatewayInput)) input: UpdateGatewayInput,
  ) {
    return this.gateways.update(id, input);
  }

  @Delete(':id')
  @UseGuards(OperatorGuard)
  @HttpCode(204)
  async remove(@OperatorId() userId: string, @Param('id', new ParseUUIDPipe()) id: string) {
    await this.gateways.remove(id, userId);
  }
}
