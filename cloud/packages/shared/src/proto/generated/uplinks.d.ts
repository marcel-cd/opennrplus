import * as $protobuf from "protobufjs";
import Long = require("long");

/** Namespace onrp. */
export namespace onrp {

    /** Namespace mesh. */
    namespace mesh {

        /**
         * Properties of an Envelope.
         * @deprecated Use onrp.mesh.Envelope.$Properties instead.
         */
        interface IEnvelope extends onrp.mesh.Envelope.$Properties {
        }

        /** Represents an Envelope. */
        class Envelope {

            /**
             * Constructs a new Envelope.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.Envelope.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Envelope requestId. */
            requestId: number;

            /** Envelope onrpStatusReport. */
            onrpStatusReport?: (onrp.mesh.OnrpStatusReport.$Properties|null);

            /** Envelope onrpSensorReport. */
            onrpSensorReport?: (onrp.mesh.OnrpSensorReport.$Properties|null);

            /** Envelope onrpDiag. */
            onrpDiag?: (onrp.diag.Report.$Properties|null);

            /** Envelope onrpNodeInfo. */
            onrpNodeInfo?: (onrp.mesh.OnrpNodeInfo.$Properties|null);

            /** Envelope onrpEventAck. */
            onrpEventAck?: (onrp.mesh.OnrpEventAck.$Properties|null);

            /** Envelope onrpNodeEvent. */
            onrpNodeEvent?: (onrp.mesh.OnrpNodeEvent.$Properties|null);

            /** Envelope onrpLedSet. */
            onrpLedSet?: (onrp.mesh.OnrpLedSet.$Properties|null);

            /** Envelope onrpDiagCmd. */
            onrpDiagCmd?: (onrp.diag.DiagCommand.$Properties|null);

            /** Envelope payload. */
            payload?: ("onrpStatusReport"|"onrpSensorReport"|"onrpDiag"|"onrpNodeInfo"|"onrpEventAck"|"onrpNodeEvent"|"onrpLedSet"|"onrpDiagCmd");

            /**
             * Creates a new Envelope instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Envelope instance
             */
            static create(properties: onrp.mesh.Envelope.$Shape): onrp.mesh.Envelope & onrp.mesh.Envelope.$Shape;
            static create(properties?: onrp.mesh.Envelope.$Properties): onrp.mesh.Envelope;

            /**
             * Encodes the specified Envelope message. Does not implicitly {@link onrp.mesh.Envelope.verify|verify} messages.
             * @param message Envelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.Envelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Envelope message, length delimited. Does not implicitly {@link onrp.mesh.Envelope.verify|verify} messages.
             * @param message Envelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.Envelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an Envelope message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.Envelope & onrp.mesh.Envelope.$Shape} Envelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.Envelope & onrp.mesh.Envelope.$Shape;

            /**
             * Decodes an Envelope message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.Envelope & onrp.mesh.Envelope.$Shape} Envelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.Envelope & onrp.mesh.Envelope.$Shape;

            /**
             * Verifies an Envelope message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an Envelope message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Envelope
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.Envelope;

            /**
             * Creates a plain object from an Envelope message. Also converts values to other types if specified.
             * @param message Envelope
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.Envelope, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Envelope to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Envelope
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Envelope {

            /** Properties of an Envelope. */
            interface $Properties {

                /** Envelope requestId */
                requestId?: (number|null);

                /** Envelope onrpStatusReport */
                onrpStatusReport?: (onrp.mesh.OnrpStatusReport.$Properties|null);

                /** Envelope onrpSensorReport */
                onrpSensorReport?: (onrp.mesh.OnrpSensorReport.$Properties|null);

                /** Envelope onrpDiag */
                onrpDiag?: (onrp.diag.Report.$Properties|null);

                /** Envelope onrpNodeInfo */
                onrpNodeInfo?: (onrp.mesh.OnrpNodeInfo.$Properties|null);

                /** Envelope onrpEventAck */
                onrpEventAck?: (onrp.mesh.OnrpEventAck.$Properties|null);

                /** Envelope onrpNodeEvent */
                onrpNodeEvent?: (onrp.mesh.OnrpNodeEvent.$Properties|null);

                /** Envelope onrpLedSet */
                onrpLedSet?: (onrp.mesh.OnrpLedSet.$Properties|null);

                /** Envelope onrpDiagCmd */
                onrpDiagCmd?: (onrp.diag.DiagCommand.$Properties|null);

                /** Envelope payload */
                payload?: ("onrpStatusReport"|"onrpSensorReport"|"onrpDiag"|"onrpNodeInfo"|"onrpEventAck"|"onrpNodeEvent"|"onrpLedSet"|"onrpDiagCmd");

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Narrowed shape of an Envelope. */
            type $Shape = {
              requestId?: number|null;
              onrpStatusReport?: onrp.mesh.OnrpStatusReport.$Shape|null;
              onrpSensorReport?: onrp.mesh.OnrpSensorReport.$Shape|null;
              onrpDiag?: onrp.diag.Report.$Shape|null;
              onrpNodeInfo?: onrp.mesh.OnrpNodeInfo.$Shape|null;
              onrpEventAck?: onrp.mesh.OnrpEventAck.$Shape|null;
              onrpNodeEvent?: onrp.mesh.OnrpNodeEvent.$Shape|null;
              onrpLedSet?: onrp.mesh.OnrpLedSet.$Shape|null;
              onrpDiagCmd?: onrp.diag.DiagCommand.$Shape|null;
              $unknowns?: Uint8Array[];
            } & (
              ({ payload?: undefined; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpStatusReport"; onrpStatusReport: onrp.mesh.OnrpStatusReport.$Shape; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpSensorReport"; onrpStatusReport?: null; onrpSensorReport: onrp.mesh.OnrpSensorReport.$Shape; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpDiag"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag: onrp.diag.Report.$Shape; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpNodeInfo"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo: onrp.mesh.OnrpNodeInfo.$Shape; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpEventAck"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck: onrp.mesh.OnrpEventAck.$Shape; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpNodeEvent"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent: onrp.mesh.OnrpNodeEvent.$Shape; onrpLedSet?: null; onrpDiagCmd?: null }|{ payload?: "onrpLedSet"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet: onrp.mesh.OnrpLedSet.$Shape; onrpDiagCmd?: null }|{ payload?: "onrpDiagCmd"; onrpStatusReport?: null; onrpSensorReport?: null; onrpDiag?: null; onrpNodeInfo?: null; onrpEventAck?: null; onrpNodeEvent?: null; onrpLedSet?: null; onrpDiagCmd: onrp.diag.DiagCommand.$Shape })
            );
        }

        /**
         * Properties of an OnrpSensorReport.
         * @deprecated Use onrp.mesh.OnrpSensorReport.$Properties instead.
         */
        interface IOnrpSensorReport extends onrp.mesh.OnrpSensorReport.$Properties {
        }

        /** Represents an OnrpSensorReport. */
        class OnrpSensorReport {

            /**
             * Constructs a new OnrpSensorReport.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpSensorReport.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpSensorReport temperatureCc. */
            temperatureCc?: (number|null);

            /** OnrpSensorReport humidityCpct. */
            humidityCpct?: (number|null);

            /** OnrpSensorReport pressurePa. */
            pressurePa?: (number|null);

            /** OnrpSensorReport gasOhm. */
            gasOhm?: (number|null);

            /** OnrpSensorReport batteryMv. */
            batteryMv?: (number|null);

            /** OnrpSensorReport charging. */
            charging?: (boolean|null);

            /** OnrpSensorReport uptimeS. */
            uptimeS: number;

            /** OnrpSensorReport outboxPending. */
            outboxPending?: (number|null);

            /** OnrpSensorReport outboxLost. */
            outboxLost?: (number|null);

            /**
             * Creates a new OnrpSensorReport instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpSensorReport instance
             */
            static create(properties: onrp.mesh.OnrpSensorReport.$Shape): onrp.mesh.OnrpSensorReport & onrp.mesh.OnrpSensorReport.$Shape;
            static create(properties?: onrp.mesh.OnrpSensorReport.$Properties): onrp.mesh.OnrpSensorReport;

            /**
             * Encodes the specified OnrpSensorReport message. Does not implicitly {@link onrp.mesh.OnrpSensorReport.verify|verify} messages.
             * @param message OnrpSensorReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpSensorReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpSensorReport message, length delimited. Does not implicitly {@link onrp.mesh.OnrpSensorReport.verify|verify} messages.
             * @param message OnrpSensorReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpSensorReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpSensorReport message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpSensorReport & onrp.mesh.OnrpSensorReport.$Shape} OnrpSensorReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpSensorReport & onrp.mesh.OnrpSensorReport.$Shape;

            /**
             * Decodes an OnrpSensorReport message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpSensorReport & onrp.mesh.OnrpSensorReport.$Shape} OnrpSensorReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpSensorReport & onrp.mesh.OnrpSensorReport.$Shape;

            /**
             * Verifies an OnrpSensorReport message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpSensorReport message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpSensorReport
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpSensorReport;

            /**
             * Creates a plain object from an OnrpSensorReport message. Also converts values to other types if specified.
             * @param message OnrpSensorReport
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpSensorReport, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpSensorReport to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpSensorReport
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpSensorReport {

            /** Properties of an OnrpSensorReport. */
            interface $Properties {

                /** OnrpSensorReport temperatureCc */
                temperatureCc?: (number|null);

                /** OnrpSensorReport humidityCpct */
                humidityCpct?: (number|null);

                /** OnrpSensorReport pressurePa */
                pressurePa?: (number|null);

                /** OnrpSensorReport gasOhm */
                gasOhm?: (number|null);

                /** OnrpSensorReport batteryMv */
                batteryMv?: (number|null);

                /** OnrpSensorReport charging */
                charging?: (boolean|null);

                /** OnrpSensorReport uptimeS */
                uptimeS?: (number|null);

                /** OnrpSensorReport outboxPending */
                outboxPending?: (number|null);

                /** OnrpSensorReport outboxLost */
                outboxLost?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpSensorReport. */
            type $Shape = onrp.mesh.OnrpSensorReport.$Properties;
        }

        /**
         * Properties of an OnrpNodeInfo.
         * @deprecated Use onrp.mesh.OnrpNodeInfo.$Properties instead.
         */
        interface IOnrpNodeInfo extends onrp.mesh.OnrpNodeInfo.$Properties {
        }

        /** Represents an OnrpNodeInfo. */
        class OnrpNodeInfo {

            /**
             * Constructs a new OnrpNodeInfo.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpNodeInfo.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpNodeInfo hwModel. */
            hwModel: number;

            /** OnrpNodeInfo firmware. */
            firmware: string;

            /** OnrpNodeInfo build. */
            build: string;

            /**
             * Creates a new OnrpNodeInfo instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpNodeInfo instance
             */
            static create(properties: onrp.mesh.OnrpNodeInfo.$Shape): onrp.mesh.OnrpNodeInfo & onrp.mesh.OnrpNodeInfo.$Shape;
            static create(properties?: onrp.mesh.OnrpNodeInfo.$Properties): onrp.mesh.OnrpNodeInfo;

            /**
             * Encodes the specified OnrpNodeInfo message. Does not implicitly {@link onrp.mesh.OnrpNodeInfo.verify|verify} messages.
             * @param message OnrpNodeInfo message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpNodeInfo.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpNodeInfo message, length delimited. Does not implicitly {@link onrp.mesh.OnrpNodeInfo.verify|verify} messages.
             * @param message OnrpNodeInfo message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpNodeInfo.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpNodeInfo message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpNodeInfo & onrp.mesh.OnrpNodeInfo.$Shape} OnrpNodeInfo
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpNodeInfo & onrp.mesh.OnrpNodeInfo.$Shape;

            /**
             * Decodes an OnrpNodeInfo message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpNodeInfo & onrp.mesh.OnrpNodeInfo.$Shape} OnrpNodeInfo
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpNodeInfo & onrp.mesh.OnrpNodeInfo.$Shape;

            /**
             * Verifies an OnrpNodeInfo message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpNodeInfo message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpNodeInfo
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpNodeInfo;

            /**
             * Creates a plain object from an OnrpNodeInfo message. Also converts values to other types if specified.
             * @param message OnrpNodeInfo
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpNodeInfo, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpNodeInfo to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpNodeInfo
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpNodeInfo {

            /** Properties of an OnrpNodeInfo. */
            interface $Properties {

                /** OnrpNodeInfo hwModel */
                hwModel?: (number|null);

                /** OnrpNodeInfo firmware */
                firmware?: (string|null);

                /** OnrpNodeInfo build */
                build?: (string|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpNodeInfo. */
            type $Shape = onrp.mesh.OnrpNodeInfo.$Properties;
        }

        /**
         * Properties of an OnrpStatusReport.
         * @deprecated Use onrp.mesh.OnrpStatusReport.$Properties instead.
         */
        interface IOnrpStatusReport extends onrp.mesh.OnrpStatusReport.$Properties {
        }

        /** Represents an OnrpStatusReport. */
        class OnrpStatusReport {

            /**
             * Constructs a new OnrpStatusReport.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpStatusReport.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpStatusReport uptimeS. */
            uptimeS: number;

            /** OnrpStatusReport batteryMv. */
            batteryMv: number;

            /** OnrpStatusReport rssiDbm. */
            rssiDbm: number;

            /** OnrpStatusReport meshDepth. */
            meshDepth: number;

            /** OnrpStatusReport firmwareVersion. */
            firmwareVersion: string;

            /** OnrpStatusReport txPowerToParentDbm. */
            txPowerToParentDbm: number;

            /** OnrpStatusReport parentPathLossDb. */
            parentPathLossDb: number;

            /** OnrpStatusReport ackBroadcastTxPowerDbm. */
            ackBroadcastTxPowerDbm: number;

            /**
             * Creates a new OnrpStatusReport instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpStatusReport instance
             */
            static create(properties: onrp.mesh.OnrpStatusReport.$Shape): onrp.mesh.OnrpStatusReport & onrp.mesh.OnrpStatusReport.$Shape;
            static create(properties?: onrp.mesh.OnrpStatusReport.$Properties): onrp.mesh.OnrpStatusReport;

            /**
             * Encodes the specified OnrpStatusReport message. Does not implicitly {@link onrp.mesh.OnrpStatusReport.verify|verify} messages.
             * @param message OnrpStatusReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpStatusReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpStatusReport message, length delimited. Does not implicitly {@link onrp.mesh.OnrpStatusReport.verify|verify} messages.
             * @param message OnrpStatusReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpStatusReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpStatusReport message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpStatusReport & onrp.mesh.OnrpStatusReport.$Shape} OnrpStatusReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpStatusReport & onrp.mesh.OnrpStatusReport.$Shape;

            /**
             * Decodes an OnrpStatusReport message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpStatusReport & onrp.mesh.OnrpStatusReport.$Shape} OnrpStatusReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpStatusReport & onrp.mesh.OnrpStatusReport.$Shape;

            /**
             * Verifies an OnrpStatusReport message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpStatusReport message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpStatusReport
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpStatusReport;

            /**
             * Creates a plain object from an OnrpStatusReport message. Also converts values to other types if specified.
             * @param message OnrpStatusReport
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpStatusReport, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpStatusReport to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpStatusReport
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpStatusReport {

            /** Properties of an OnrpStatusReport. */
            interface $Properties {

                /** OnrpStatusReport uptimeS */
                uptimeS?: (number|null);

                /** OnrpStatusReport batteryMv */
                batteryMv?: (number|null);

                /** OnrpStatusReport rssiDbm */
                rssiDbm?: (number|null);

                /** OnrpStatusReport meshDepth */
                meshDepth?: (number|null);

                /** OnrpStatusReport firmwareVersion */
                firmwareVersion?: (string|null);

                /** OnrpStatusReport txPowerToParentDbm */
                txPowerToParentDbm?: (number|null);

                /** OnrpStatusReport parentPathLossDb */
                parentPathLossDb?: (number|null);

                /** OnrpStatusReport ackBroadcastTxPowerDbm */
                ackBroadcastTxPowerDbm?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpStatusReport. */
            type $Shape = onrp.mesh.OnrpStatusReport.$Properties;
        }

        /**
         * Properties of an OnrpNodeEvent.
         * @deprecated Use onrp.mesh.OnrpNodeEvent.$Properties instead.
         */
        interface IOnrpNodeEvent extends onrp.mesh.OnrpNodeEvent.$Properties {
        }

        /** Represents an OnrpNodeEvent. */
        class OnrpNodeEvent {

            /**
             * Constructs a new OnrpNodeEvent.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpNodeEvent.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpNodeEvent kind. */
            kind: onrp.mesh.OnrpNodeEvent.Kind;

            /** OnrpNodeEvent uptimeS. */
            uptimeS: number;

            /** OnrpNodeEvent outboxEpoch. */
            outboxEpoch: number;

            /** OnrpNodeEvent seq. */
            seq: number;

            /** OnrpNodeEvent ageS. */
            ageS?: (number|null);

            /**
             * Creates a new OnrpNodeEvent instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpNodeEvent instance
             */
            static create(properties: onrp.mesh.OnrpNodeEvent.$Shape): onrp.mesh.OnrpNodeEvent & onrp.mesh.OnrpNodeEvent.$Shape;
            static create(properties?: onrp.mesh.OnrpNodeEvent.$Properties): onrp.mesh.OnrpNodeEvent;

            /**
             * Encodes the specified OnrpNodeEvent message. Does not implicitly {@link onrp.mesh.OnrpNodeEvent.verify|verify} messages.
             * @param message OnrpNodeEvent message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpNodeEvent.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpNodeEvent message, length delimited. Does not implicitly {@link onrp.mesh.OnrpNodeEvent.verify|verify} messages.
             * @param message OnrpNodeEvent message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpNodeEvent.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpNodeEvent message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpNodeEvent & onrp.mesh.OnrpNodeEvent.$Shape} OnrpNodeEvent
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpNodeEvent & onrp.mesh.OnrpNodeEvent.$Shape;

            /**
             * Decodes an OnrpNodeEvent message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpNodeEvent & onrp.mesh.OnrpNodeEvent.$Shape} OnrpNodeEvent
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpNodeEvent & onrp.mesh.OnrpNodeEvent.$Shape;

            /**
             * Verifies an OnrpNodeEvent message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpNodeEvent message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpNodeEvent
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpNodeEvent;

            /**
             * Creates a plain object from an OnrpNodeEvent message. Also converts values to other types if specified.
             * @param message OnrpNodeEvent
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpNodeEvent, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpNodeEvent to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpNodeEvent
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpNodeEvent {

            /** Properties of an OnrpNodeEvent. */
            interface $Properties {

                /** OnrpNodeEvent kind */
                kind?: (onrp.mesh.OnrpNodeEvent.Kind|null);

                /** OnrpNodeEvent uptimeS */
                uptimeS?: (number|null);

                /** OnrpNodeEvent outboxEpoch */
                outboxEpoch?: (number|null);

                /** OnrpNodeEvent seq */
                seq?: (number|null);

                /** OnrpNodeEvent ageS */
                ageS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpNodeEvent. */
            type $Shape = onrp.mesh.OnrpNodeEvent.$Properties;

            /** Kind enum. */
            enum Kind {

                /** KIND_UNSPECIFIED value */
                KIND_UNSPECIFIED = 0,

                /** KIND_BUTTON value */
                KIND_BUTTON = 1,

                /** KIND_MOTION value */
                KIND_MOTION = 2
            }
        }

        /**
         * Properties of an OnrpEventAck.
         * @deprecated Use onrp.mesh.OnrpEventAck.$Properties instead.
         */
        interface IOnrpEventAck extends onrp.mesh.OnrpEventAck.$Properties {
        }

        /** Represents an OnrpEventAck. */
        class OnrpEventAck {

            /**
             * Constructs a new OnrpEventAck.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpEventAck.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpEventAck outboxEpoch. */
            outboxEpoch: number;

            /** OnrpEventAck seq. */
            seq: number;

            /**
             * Creates a new OnrpEventAck instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpEventAck instance
             */
            static create(properties: onrp.mesh.OnrpEventAck.$Shape): onrp.mesh.OnrpEventAck & onrp.mesh.OnrpEventAck.$Shape;
            static create(properties?: onrp.mesh.OnrpEventAck.$Properties): onrp.mesh.OnrpEventAck;

            /**
             * Encodes the specified OnrpEventAck message. Does not implicitly {@link onrp.mesh.OnrpEventAck.verify|verify} messages.
             * @param message OnrpEventAck message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpEventAck.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpEventAck message, length delimited. Does not implicitly {@link onrp.mesh.OnrpEventAck.verify|verify} messages.
             * @param message OnrpEventAck message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpEventAck.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpEventAck message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpEventAck & onrp.mesh.OnrpEventAck.$Shape} OnrpEventAck
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpEventAck & onrp.mesh.OnrpEventAck.$Shape;

            /**
             * Decodes an OnrpEventAck message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpEventAck & onrp.mesh.OnrpEventAck.$Shape} OnrpEventAck
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpEventAck & onrp.mesh.OnrpEventAck.$Shape;

            /**
             * Verifies an OnrpEventAck message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpEventAck message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpEventAck
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpEventAck;

            /**
             * Creates a plain object from an OnrpEventAck message. Also converts values to other types if specified.
             * @param message OnrpEventAck
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpEventAck, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpEventAck to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpEventAck
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpEventAck {

            /** Properties of an OnrpEventAck. */
            interface $Properties {

                /** OnrpEventAck outboxEpoch */
                outboxEpoch?: (number|null);

                /** OnrpEventAck seq */
                seq?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpEventAck. */
            type $Shape = onrp.mesh.OnrpEventAck.$Properties;
        }

        /**
         * Properties of an OnrpLedSet.
         * @deprecated Use onrp.mesh.OnrpLedSet.$Properties instead.
         */
        interface IOnrpLedSet extends onrp.mesh.OnrpLedSet.$Properties {
        }

        /** Represents an OnrpLedSet. */
        class OnrpLedSet {

            /**
             * Constructs a new OnrpLedSet.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.mesh.OnrpLedSet.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** OnrpLedSet red. */
            red: number;

            /** OnrpLedSet green. */
            green: number;

            /** OnrpLedSet blue. */
            blue: number;

            /**
             * Creates a new OnrpLedSet instance using the specified properties.
             * @param [properties] Properties to set
             * @returns OnrpLedSet instance
             */
            static create(properties: onrp.mesh.OnrpLedSet.$Shape): onrp.mesh.OnrpLedSet & onrp.mesh.OnrpLedSet.$Shape;
            static create(properties?: onrp.mesh.OnrpLedSet.$Properties): onrp.mesh.OnrpLedSet;

            /**
             * Encodes the specified OnrpLedSet message. Does not implicitly {@link onrp.mesh.OnrpLedSet.verify|verify} messages.
             * @param message OnrpLedSet message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.mesh.OnrpLedSet.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified OnrpLedSet message, length delimited. Does not implicitly {@link onrp.mesh.OnrpLedSet.verify|verify} messages.
             * @param message OnrpLedSet message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.mesh.OnrpLedSet.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an OnrpLedSet message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.mesh.OnrpLedSet & onrp.mesh.OnrpLedSet.$Shape} OnrpLedSet
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.mesh.OnrpLedSet & onrp.mesh.OnrpLedSet.$Shape;

            /**
             * Decodes an OnrpLedSet message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.mesh.OnrpLedSet & onrp.mesh.OnrpLedSet.$Shape} OnrpLedSet
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.mesh.OnrpLedSet & onrp.mesh.OnrpLedSet.$Shape;

            /**
             * Verifies an OnrpLedSet message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an OnrpLedSet message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns OnrpLedSet
             */
            static fromObject(object: { [k: string]: any }): onrp.mesh.OnrpLedSet;

            /**
             * Creates a plain object from an OnrpLedSet message. Also converts values to other types if specified.
             * @param message OnrpLedSet
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.mesh.OnrpLedSet, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this OnrpLedSet to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for OnrpLedSet
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace OnrpLedSet {

            /** Properties of an OnrpLedSet. */
            interface $Properties {

                /** OnrpLedSet red */
                red?: (number|null);

                /** OnrpLedSet green */
                green?: (number|null);

                /** OnrpLedSet blue */
                blue?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an OnrpLedSet. */
            type $Shape = onrp.mesh.OnrpLedSet.$Properties;
        }
    }

    /** Namespace diag. */
    namespace diag {

        /**
         * Properties of a DiagCommand.
         * @deprecated Use onrp.diag.DiagCommand.$Properties instead.
         */
        interface IDiagCommand extends onrp.diag.DiagCommand.$Properties {
        }

        /** Represents a DiagCommand. */
        class DiagCommand {

            /**
             * Constructs a new DiagCommand.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.DiagCommand.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DiagCommand seconds. */
            seconds: number;

            /** DiagCommand intervalS. */
            intervalS: number;

            /**
             * Creates a new DiagCommand instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DiagCommand instance
             */
            static create(properties: onrp.diag.DiagCommand.$Shape): onrp.diag.DiagCommand & onrp.diag.DiagCommand.$Shape;
            static create(properties?: onrp.diag.DiagCommand.$Properties): onrp.diag.DiagCommand;

            /**
             * Encodes the specified DiagCommand message. Does not implicitly {@link onrp.diag.DiagCommand.verify|verify} messages.
             * @param message DiagCommand message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.DiagCommand.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DiagCommand message, length delimited. Does not implicitly {@link onrp.diag.DiagCommand.verify|verify} messages.
             * @param message DiagCommand message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.DiagCommand.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DiagCommand message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.DiagCommand & onrp.diag.DiagCommand.$Shape} DiagCommand
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.DiagCommand & onrp.diag.DiagCommand.$Shape;

            /**
             * Decodes a DiagCommand message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.DiagCommand & onrp.diag.DiagCommand.$Shape} DiagCommand
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.DiagCommand & onrp.diag.DiagCommand.$Shape;

            /**
             * Verifies a DiagCommand message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DiagCommand message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DiagCommand
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.DiagCommand;

            /**
             * Creates a plain object from a DiagCommand message. Also converts values to other types if specified.
             * @param message DiagCommand
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.DiagCommand, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DiagCommand to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DiagCommand
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DiagCommand {

            /** Properties of a DiagCommand. */
            interface $Properties {

                /** DiagCommand seconds */
                seconds?: (number|null);

                /** DiagCommand intervalS */
                intervalS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DiagCommand. */
            type $Shape = onrp.diag.DiagCommand.$Properties;
        }

        /**
         * Properties of a Link.
         * @deprecated Use onrp.diag.Link.$Properties instead.
         */
        interface ILink extends onrp.diag.Link.$Properties {
        }

        /** Represents a Link. */
        class Link {

            /**
             * Constructs a new Link.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.Link.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Link repetition. */
            repetition: number;

            /** Link length. */
            length: number;

            /** Link listenEvery. */
            listenEvery: number;

            /** Link alwaysListen. */
            alwaysListen: boolean;

            /**
             * Creates a new Link instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Link instance
             */
            static create(properties: onrp.diag.Link.$Shape): onrp.diag.Link & onrp.diag.Link.$Shape;
            static create(properties?: onrp.diag.Link.$Properties): onrp.diag.Link;

            /**
             * Encodes the specified Link message. Does not implicitly {@link onrp.diag.Link.verify|verify} messages.
             * @param message Link message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.Link.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Link message, length delimited. Does not implicitly {@link onrp.diag.Link.verify|verify} messages.
             * @param message Link message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.Link.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Link message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.Link & onrp.diag.Link.$Shape} Link
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.Link & onrp.diag.Link.$Shape;

            /**
             * Decodes a Link message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.Link & onrp.diag.Link.$Shape} Link
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.Link & onrp.diag.Link.$Shape;

            /**
             * Verifies a Link message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Link message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Link
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.Link;

            /**
             * Creates a plain object from a Link message. Also converts values to other types if specified.
             * @param message Link
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.Link, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Link to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Link
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Link {

            /** Properties of a Link. */
            interface $Properties {

                /** Link repetition */
                repetition?: (number|null);

                /** Link length */
                length?: (number|null);

                /** Link listenEvery */
                listenEvery?: (number|null);

                /** Link alwaysListen */
                alwaysListen?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Link. */
            type $Shape = onrp.diag.Link.$Properties;
        }

        /**
         * Properties of an Alloc.
         * @deprecated Use onrp.diag.Alloc.$Properties instead.
         */
        interface IAlloc extends onrp.diag.Alloc.$Properties {
        }

        /** Represents an Alloc. */
        class Alloc {

            /**
             * Constructs a new Alloc.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.Alloc.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Alloc valid. */
            valid: boolean;

            /** Alloc block. */
            block: number;

            /** Alloc ulStart. */
            ulStart: number;

            /** Alloc dlStart. */
            dlStart: number;

            /** Alloc len. */
            len: number;

            /** Alloc repeat. */
            repeat: number;

            /** Alloc listenEvery. */
            listenEvery: number;

            /** Alloc firstSfn. */
            firstSfn: number;

            /** Alloc nextSfn. */
            nextSfn: number;

            /**
             * Creates a new Alloc instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Alloc instance
             */
            static create(properties: onrp.diag.Alloc.$Shape): onrp.diag.Alloc & onrp.diag.Alloc.$Shape;
            static create(properties?: onrp.diag.Alloc.$Properties): onrp.diag.Alloc;

            /**
             * Encodes the specified Alloc message. Does not implicitly {@link onrp.diag.Alloc.verify|verify} messages.
             * @param message Alloc message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.Alloc.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Alloc message, length delimited. Does not implicitly {@link onrp.diag.Alloc.verify|verify} messages.
             * @param message Alloc message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.Alloc.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an Alloc message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.Alloc & onrp.diag.Alloc.$Shape} Alloc
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.Alloc & onrp.diag.Alloc.$Shape;

            /**
             * Decodes an Alloc message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.Alloc & onrp.diag.Alloc.$Shape} Alloc
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.Alloc & onrp.diag.Alloc.$Shape;

            /**
             * Verifies an Alloc message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an Alloc message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Alloc
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.Alloc;

            /**
             * Creates a plain object from an Alloc message. Also converts values to other types if specified.
             * @param message Alloc
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.Alloc, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Alloc to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Alloc
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Alloc {

            /** Properties of an Alloc. */
            interface $Properties {

                /** Alloc valid */
                valid?: (boolean|null);

                /** Alloc block */
                block?: (number|null);

                /** Alloc ulStart */
                ulStart?: (number|null);

                /** Alloc dlStart */
                dlStart?: (number|null);

                /** Alloc len */
                len?: (number|null);

                /** Alloc repeat */
                repeat?: (number|null);

                /** Alloc listenEvery */
                listenEvery?: (number|null);

                /** Alloc firstSfn */
                firstSfn?: (number|null);

                /** Alloc nextSfn */
                nextSfn?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an Alloc. */
            type $Shape = onrp.diag.Alloc.$Properties;
        }

        /**
         * Properties of a MacState.
         * @deprecated Use onrp.diag.MacState.$Properties instead.
         */
        interface IMacState extends onrp.diag.MacState.$Properties {
        }

        /** Represents a MacState. */
        class MacState {

            /**
             * Constructs a new MacState.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.MacState.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** MacState role. */
            role: number;

            /** MacState state. */
            state: number;

            /** MacState longId. */
            longId: number;

            /** MacState shortId. */
            shortId: number;

            /** MacState carrier. */
            carrier: number;

            /** MacState frame. */
            frame: number;

            /** MacState scanValid. */
            scanValid: boolean;

            /** MacState children. */
            children: number;

            /** MacState childrenMax. */
            childrenMax: number;

            /** MacState joinLeftS. */
            joinLeftS: number;

            /** MacState ftLongId. */
            ftLongId: number;

            /** MacState ftShortId. */
            ftShortId: number;

            /** MacState driftPpb. */
            driftPpb: number;

            /** MacState driftValid. */
            driftValid: boolean;

            /** MacState rssi_2. */
            rssi_2: number;

            /** MacState routeCost. */
            routeCost: number;

            /** MacState candidates. */
            candidates: number;

            /** MacState assoc. */
            assoc: number;

            /** MacState cw. */
            cw: number;

            /** MacState holdMs. */
            holdMs: number;

            /** MacState alloc. */
            alloc?: (onrp.diag.Alloc.$Properties|null);

            /** MacState link. */
            link?: (onrp.diag.Link.$Properties|null);

            /** MacState linkHpc. */
            linkHpc: boolean;

            /** MacState t2Only. */
            t2Only: boolean;

            /** MacState t2Valid. */
            t2Valid: boolean;

            /** MacState t2Corr. */
            t2Corr: number;

            /** MacState t2Max. */
            t2Max: number;

            /** MacState t2AgeMs. */
            t2AgeMs: number;

            /** MacState queued. */
            queued: number;

            /** MacState dataMissed. */
            dataMissed: number;

            /** MacState keyIndex. */
            keyIndex: number;

            /** MacState powerConst. */
            powerConst: boolean;

            /** MacState pledge. */
            pledge: boolean;

            /** MacState mcs. */
            mcs: number;

            /** MacState txPowerDbm. */
            txPowerDbm: number;

            /**
             * Creates a new MacState instance using the specified properties.
             * @param [properties] Properties to set
             * @returns MacState instance
             */
            static create(properties: onrp.diag.MacState.$Shape): onrp.diag.MacState & onrp.diag.MacState.$Shape;
            static create(properties?: onrp.diag.MacState.$Properties): onrp.diag.MacState;

            /**
             * Encodes the specified MacState message. Does not implicitly {@link onrp.diag.MacState.verify|verify} messages.
             * @param message MacState message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.MacState.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified MacState message, length delimited. Does not implicitly {@link onrp.diag.MacState.verify|verify} messages.
             * @param message MacState message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.MacState.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a MacState message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.MacState & onrp.diag.MacState.$Shape} MacState
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.MacState & onrp.diag.MacState.$Shape;

            /**
             * Decodes a MacState message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.MacState & onrp.diag.MacState.$Shape} MacState
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.MacState & onrp.diag.MacState.$Shape;

            /**
             * Verifies a MacState message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a MacState message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns MacState
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.MacState;

            /**
             * Creates a plain object from a MacState message. Also converts values to other types if specified.
             * @param message MacState
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.MacState, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this MacState to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for MacState
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace MacState {

            /** Properties of a MacState. */
            interface $Properties {

                /** MacState role */
                role?: (number|null);

                /** MacState state */
                state?: (number|null);

                /** MacState longId */
                longId?: (number|null);

                /** MacState shortId */
                shortId?: (number|null);

                /** MacState carrier */
                carrier?: (number|null);

                /** MacState frame */
                frame?: (number|null);

                /** MacState scanValid */
                scanValid?: (boolean|null);

                /** MacState children */
                children?: (number|null);

                /** MacState childrenMax */
                childrenMax?: (number|null);

                /** MacState joinLeftS */
                joinLeftS?: (number|null);

                /** MacState ftLongId */
                ftLongId?: (number|null);

                /** MacState ftShortId */
                ftShortId?: (number|null);

                /** MacState driftPpb */
                driftPpb?: (number|null);

                /** MacState driftValid */
                driftValid?: (boolean|null);

                /** MacState rssi_2 */
                rssi_2?: (number|null);

                /** MacState routeCost */
                routeCost?: (number|null);

                /** MacState candidates */
                candidates?: (number|null);

                /** MacState assoc */
                assoc?: (number|null);

                /** MacState cw */
                cw?: (number|null);

                /** MacState holdMs */
                holdMs?: (number|null);

                /** MacState alloc */
                alloc?: (onrp.diag.Alloc.$Properties|null);

                /** MacState link */
                link?: (onrp.diag.Link.$Properties|null);

                /** MacState linkHpc */
                linkHpc?: (boolean|null);

                /** MacState t2Only */
                t2Only?: (boolean|null);

                /** MacState t2Valid */
                t2Valid?: (boolean|null);

                /** MacState t2Corr */
                t2Corr?: (number|null);

                /** MacState t2Max */
                t2Max?: (number|null);

                /** MacState t2AgeMs */
                t2AgeMs?: (number|null);

                /** MacState queued */
                queued?: (number|null);

                /** MacState dataMissed */
                dataMissed?: (number|null);

                /** MacState keyIndex */
                keyIndex?: (number|null);

                /** MacState powerConst */
                powerConst?: (boolean|null);

                /** MacState pledge */
                pledge?: (boolean|null);

                /** MacState mcs */
                mcs?: (number|null);

                /** MacState txPowerDbm */
                txPowerDbm?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a MacState. */
            type $Shape = onrp.diag.MacState.$Properties;
        }

        /**
         * Properties of a MacStats.
         * @deprecated Use onrp.diag.MacStats.$Properties instead.
         */
        interface IMacStats extends onrp.diag.MacStats.$Properties {
        }

        /** Represents a MacStats. */
        class MacStats {

            /**
             * Constructs a new MacStats.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.MacStats.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** MacStats tx. */
            tx: number;

            /** MacStats txErr. */
            txErr: number;

            /** MacStats rx. */
            rx: number;

            /** MacStats rxErr. */
            rxErr: number;

            /** MacStats rxBad. */
            rxBad: number;

            /** MacStats late. */
            late: number;

            /** MacStats scans. */
            scans: number;

            /** MacStats beacons. */
            beacons: number;

            /** MacStats missed. */
            missed: number;

            /** MacStats syncs. */
            syncs: number;

            /** MacStats lost. */
            lost: number;

            /** MacStats raTx. */
            raTx: number;

            /** MacStats raBusy. */
            raBusy: number;

            /** MacStats raNoresp. */
            raNoresp: number;

            /** MacStats assocReq. */
            assocReq: number;

            /** MacStats assocOk. */
            assocOk: number;

            /** MacStats assocRej. */
            assocRej: number;

            /** MacStats releases. */
            releases: number;

            /** MacStats secErr. */
            secErr: number;

            /** MacStats replay. */
            replay: number;

            /** MacStats respLate. */
            respLate: number;

            /** MacStats respState. */
            respState: number;

            /** MacStats respSender. */
            respSender: number;

            /**
             * Creates a new MacStats instance using the specified properties.
             * @param [properties] Properties to set
             * @returns MacStats instance
             */
            static create(properties: onrp.diag.MacStats.$Shape): onrp.diag.MacStats & onrp.diag.MacStats.$Shape;
            static create(properties?: onrp.diag.MacStats.$Properties): onrp.diag.MacStats;

            /**
             * Encodes the specified MacStats message. Does not implicitly {@link onrp.diag.MacStats.verify|verify} messages.
             * @param message MacStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.MacStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified MacStats message, length delimited. Does not implicitly {@link onrp.diag.MacStats.verify|verify} messages.
             * @param message MacStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.MacStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a MacStats message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.MacStats & onrp.diag.MacStats.$Shape} MacStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.MacStats & onrp.diag.MacStats.$Shape;

            /**
             * Decodes a MacStats message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.MacStats & onrp.diag.MacStats.$Shape} MacStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.MacStats & onrp.diag.MacStats.$Shape;

            /**
             * Verifies a MacStats message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a MacStats message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns MacStats
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.MacStats;

            /**
             * Creates a plain object from a MacStats message. Also converts values to other types if specified.
             * @param message MacStats
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.MacStats, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this MacStats to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for MacStats
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace MacStats {

            /** Properties of a MacStats. */
            interface $Properties {

                /** MacStats tx */
                tx?: (number|null);

                /** MacStats txErr */
                txErr?: (number|null);

                /** MacStats rx */
                rx?: (number|null);

                /** MacStats rxErr */
                rxErr?: (number|null);

                /** MacStats rxBad */
                rxBad?: (number|null);

                /** MacStats late */
                late?: (number|null);

                /** MacStats scans */
                scans?: (number|null);

                /** MacStats beacons */
                beacons?: (number|null);

                /** MacStats missed */
                missed?: (number|null);

                /** MacStats syncs */
                syncs?: (number|null);

                /** MacStats lost */
                lost?: (number|null);

                /** MacStats raTx */
                raTx?: (number|null);

                /** MacStats raBusy */
                raBusy?: (number|null);

                /** MacStats raNoresp */
                raNoresp?: (number|null);

                /** MacStats assocReq */
                assocReq?: (number|null);

                /** MacStats assocOk */
                assocOk?: (number|null);

                /** MacStats assocRej */
                assocRej?: (number|null);

                /** MacStats releases */
                releases?: (number|null);

                /** MacStats secErr */
                secErr?: (number|null);

                /** MacStats replay */
                replay?: (number|null);

                /** MacStats respLate */
                respLate?: (number|null);

                /** MacStats respState */
                respState?: (number|null);

                /** MacStats respSender */
                respSender?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a MacStats. */
            type $Shape = onrp.diag.MacStats.$Properties;
        }

        /**
         * Properties of a DataStats.
         * @deprecated Use onrp.diag.DataStats.$Properties instead.
         */
        interface IDataStats extends onrp.diag.DataStats.$Properties {
        }

        /** Represents a DataStats. */
        class DataStats {

            /**
             * Constructs a new DataStats.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.DataStats.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DataStats tbs. */
            tbs: number;

            /** DataStats acked. */
            acked: number;

            /** DataStats nacked. */
            nacked: number;

            /** DataStats retx. */
            retx: number;

            /** DataStats failed. */
            failed: number;

            /** DataStats rx. */
            rx: number;

            /** DataStats dup. */
            dup: number;

            /** DataStats resp. */
            resp: number;

            /** DataStats miss. */
            miss: number;

            /** DataStats keepalive. */
            keepalive: number;

            /** DataStats forgotten. */
            forgotten: number;

            /** DataStats t2. */
            t2: number;

            /** DataStats late. */
            late: number;

            /** DataStats winErr. */
            winErr: number;

            /** DataStats raTx. */
            raTx: number;

            /** DataStats raRx. */
            raRx: number;

            /**
             * Creates a new DataStats instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DataStats instance
             */
            static create(properties: onrp.diag.DataStats.$Shape): onrp.diag.DataStats & onrp.diag.DataStats.$Shape;
            static create(properties?: onrp.diag.DataStats.$Properties): onrp.diag.DataStats;

            /**
             * Encodes the specified DataStats message. Does not implicitly {@link onrp.diag.DataStats.verify|verify} messages.
             * @param message DataStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.DataStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DataStats message, length delimited. Does not implicitly {@link onrp.diag.DataStats.verify|verify} messages.
             * @param message DataStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.DataStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DataStats message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.DataStats & onrp.diag.DataStats.$Shape} DataStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.DataStats & onrp.diag.DataStats.$Shape;

            /**
             * Decodes a DataStats message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.DataStats & onrp.diag.DataStats.$Shape} DataStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.DataStats & onrp.diag.DataStats.$Shape;

            /**
             * Verifies a DataStats message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DataStats message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DataStats
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.DataStats;

            /**
             * Creates a plain object from a DataStats message. Also converts values to other types if specified.
             * @param message DataStats
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.DataStats, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DataStats to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DataStats
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DataStats {

            /** Properties of a DataStats. */
            interface $Properties {

                /** DataStats tbs */
                tbs?: (number|null);

                /** DataStats acked */
                acked?: (number|null);

                /** DataStats nacked */
                nacked?: (number|null);

                /** DataStats retx */
                retx?: (number|null);

                /** DataStats failed */
                failed?: (number|null);

                /** DataStats rx */
                rx?: (number|null);

                /** DataStats dup */
                dup?: (number|null);

                /** DataStats resp */
                resp?: (number|null);

                /** DataStats miss */
                miss?: (number|null);

                /** DataStats keepalive */
                keepalive?: (number|null);

                /** DataStats forgotten */
                forgotten?: (number|null);

                /** DataStats t2 */
                t2?: (number|null);

                /** DataStats late */
                late?: (number|null);

                /** DataStats winErr */
                winErr?: (number|null);

                /** DataStats raTx */
                raTx?: (number|null);

                /** DataStats raRx */
                raRx?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DataStats. */
            type $Shape = onrp.diag.DataStats.$Properties;
        }

        /**
         * Properties of a NetStats.
         * @deprecated Use onrp.diag.NetStats.$Properties instead.
         */
        interface INetStats extends onrp.diag.NetStats.$Properties {
        }

        /** Represents a NetStats. */
        class NetStats {

            /**
             * Constructs a new NetStats.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.NetStats.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** NetStats in. */
            in: number;

            /** NetStats out. */
            out: number;

            /** NetStats pduOut. */
            pduOut: number;

            /** NetStats retx. */
            retx: number;

            /** NetStats segIn. */
            segIn: number;

            /** NetStats unknownEp. */
            unknownEp: number;

            /** NetStats tooLong. */
            tooLong: number;

            /** NetStats badHdr. */
            badHdr: number;

            /** NetStats notOurs. */
            notOurs: number;

            /** NetStats dup. */
            dup: number;

            /** NetStats discarded. */
            discarded: number;

            /** NetStats joinOnly. */
            joinOnly: number;

            /** NetStats expired. */
            expired: number;

            /** NetStats lost. */
            lost: number;

            /**
             * Creates a new NetStats instance using the specified properties.
             * @param [properties] Properties to set
             * @returns NetStats instance
             */
            static create(properties: onrp.diag.NetStats.$Shape): onrp.diag.NetStats & onrp.diag.NetStats.$Shape;
            static create(properties?: onrp.diag.NetStats.$Properties): onrp.diag.NetStats;

            /**
             * Encodes the specified NetStats message. Does not implicitly {@link onrp.diag.NetStats.verify|verify} messages.
             * @param message NetStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.NetStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified NetStats message, length delimited. Does not implicitly {@link onrp.diag.NetStats.verify|verify} messages.
             * @param message NetStats message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.NetStats.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a NetStats message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.NetStats & onrp.diag.NetStats.$Shape} NetStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.NetStats & onrp.diag.NetStats.$Shape;

            /**
             * Decodes a NetStats message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.NetStats & onrp.diag.NetStats.$Shape} NetStats
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.NetStats & onrp.diag.NetStats.$Shape;

            /**
             * Verifies a NetStats message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a NetStats message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns NetStats
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.NetStats;

            /**
             * Creates a plain object from a NetStats message. Also converts values to other types if specified.
             * @param message NetStats
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.NetStats, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this NetStats to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for NetStats
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace NetStats {

            /** Properties of a NetStats. */
            interface $Properties {

                /** NetStats in */
                "in"?: (number|null);

                /** NetStats out */
                out?: (number|null);

                /** NetStats pduOut */
                pduOut?: (number|null);

                /** NetStats retx */
                retx?: (number|null);

                /** NetStats segIn */
                segIn?: (number|null);

                /** NetStats unknownEp */
                unknownEp?: (number|null);

                /** NetStats tooLong */
                tooLong?: (number|null);

                /** NetStats badHdr */
                badHdr?: (number|null);

                /** NetStats notOurs */
                notOurs?: (number|null);

                /** NetStats dup */
                dup?: (number|null);

                /** NetStats discarded */
                discarded?: (number|null);

                /** NetStats joinOnly */
                joinOnly?: (number|null);

                /** NetStats expired */
                expired?: (number|null);

                /** NetStats lost */
                lost?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a NetStats. */
            type $Shape = onrp.diag.NetStats.$Properties;
        }

        /**
         * Properties of a FrameMap.
         * @deprecated Use onrp.diag.FrameMap.$Properties instead.
         */
        interface IFrameMap extends onrp.diag.FrameMap.$Properties {
        }

        /** Represents a FrameMap. */
        class FrameMap {

            /**
             * Constructs a new FrameMap.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.FrameMap.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** FrameMap beaconLen. */
            beaconLen: number;

            /** FrameMap pitch. */
            pitch: number;

            /** FrameMap blocks. */
            blocks: number;

            /** FrameMap ulLen. */
            ulLen: number;

            /** FrameMap gap. */
            gap: number;

            /** FrameMap dlLen. */
            dlLen: number;

            /** FrameMap guard. */
            guard: number;

            /** FrameMap doorStart. */
            doorStart: number;

            /** FrameMap doorLen. */
            doorLen: number;

            /** FrameMap doorAnnStart. */
            doorAnnStart: number;

            /** FrameMap doorAnnLen. */
            doorAnnLen: number;

            /** FrameMap respBlock. */
            respBlock: number;

            /** FrameMap busy. */
            busy: (number|Long);

            /** FrameMap busyValid. */
            busyValid: boolean;

            /**
             * Creates a new FrameMap instance using the specified properties.
             * @param [properties] Properties to set
             * @returns FrameMap instance
             */
            static create(properties: onrp.diag.FrameMap.$Shape): onrp.diag.FrameMap & onrp.diag.FrameMap.$Shape;
            static create(properties?: onrp.diag.FrameMap.$Properties): onrp.diag.FrameMap;

            /**
             * Encodes the specified FrameMap message. Does not implicitly {@link onrp.diag.FrameMap.verify|verify} messages.
             * @param message FrameMap message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.FrameMap.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified FrameMap message, length delimited. Does not implicitly {@link onrp.diag.FrameMap.verify|verify} messages.
             * @param message FrameMap message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.FrameMap.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a FrameMap message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.FrameMap & onrp.diag.FrameMap.$Shape} FrameMap
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.FrameMap & onrp.diag.FrameMap.$Shape;

            /**
             * Decodes a FrameMap message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.FrameMap & onrp.diag.FrameMap.$Shape} FrameMap
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.FrameMap & onrp.diag.FrameMap.$Shape;

            /**
             * Verifies a FrameMap message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a FrameMap message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns FrameMap
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.FrameMap;

            /**
             * Creates a plain object from a FrameMap message. Also converts values to other types if specified.
             * @param message FrameMap
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.FrameMap, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this FrameMap to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for FrameMap
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace FrameMap {

            /** Properties of a FrameMap. */
            interface $Properties {

                /** FrameMap beaconLen */
                beaconLen?: (number|null);

                /** FrameMap pitch */
                pitch?: (number|null);

                /** FrameMap blocks */
                blocks?: (number|null);

                /** FrameMap ulLen */
                ulLen?: (number|null);

                /** FrameMap gap */
                gap?: (number|null);

                /** FrameMap dlLen */
                dlLen?: (number|null);

                /** FrameMap guard */
                guard?: (number|null);

                /** FrameMap doorStart */
                doorStart?: (number|null);

                /** FrameMap doorLen */
                doorLen?: (number|null);

                /** FrameMap doorAnnStart */
                doorAnnStart?: (number|null);

                /** FrameMap doorAnnLen */
                doorAnnLen?: (number|null);

                /** FrameMap respBlock */
                respBlock?: (number|null);

                /** FrameMap busy */
                busy?: (number|Long|null);

                /** FrameMap busyValid */
                busyValid?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a FrameMap. */
            type $Shape = onrp.diag.FrameMap.$Properties;
        }

        /**
         * Properties of a Child.
         * @deprecated Use onrp.diag.Child.$Properties instead.
         */
        interface IChild extends onrp.diag.Child.$Properties {
        }

        /** Represents a Child. */
        class Child {

            /**
             * Constructs a new Child.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.Child.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Child longId. */
            longId: number;

            /** Child shortId. */
            shortId: number;

            /** Child powerConst. */
            powerConst: boolean;

            /** Child ftMode. */
            ftMode: boolean;

            /** Child profile. */
            profile: string;

            /** Child link. */
            link?: (onrp.diag.Link.$Properties|null);

            /** Child sec. */
            sec: number;

            /** Child pledge. */
            pledge: boolean;

            /** Child releasePending. */
            releasePending: boolean;

            /** Child alloc. */
            alloc?: (onrp.diag.Alloc.$Properties|null);

            /** Child lastSeenMs. */
            lastSeenMs: number;

            /** Child rssi_2. */
            rssi_2: number;

            /** Child snr. */
            snr: number;

            /** Child t2Valid. */
            t2Valid: boolean;

            /** Child t2Corr. */
            t2Corr: number;

            /** Child queued. */
            queued: number;

            /**
             * Creates a new Child instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Child instance
             */
            static create(properties: onrp.diag.Child.$Shape): onrp.diag.Child & onrp.diag.Child.$Shape;
            static create(properties?: onrp.diag.Child.$Properties): onrp.diag.Child;

            /**
             * Encodes the specified Child message. Does not implicitly {@link onrp.diag.Child.verify|verify} messages.
             * @param message Child message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.Child.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Child message, length delimited. Does not implicitly {@link onrp.diag.Child.verify|verify} messages.
             * @param message Child message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.Child.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Child message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.Child & onrp.diag.Child.$Shape} Child
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.Child & onrp.diag.Child.$Shape;

            /**
             * Decodes a Child message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.Child & onrp.diag.Child.$Shape} Child
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.Child & onrp.diag.Child.$Shape;

            /**
             * Verifies a Child message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Child message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Child
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.Child;

            /**
             * Creates a plain object from a Child message. Also converts values to other types if specified.
             * @param message Child
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.Child, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Child to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Child
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Child {

            /** Properties of a Child. */
            interface $Properties {

                /** Child longId */
                longId?: (number|null);

                /** Child shortId */
                shortId?: (number|null);

                /** Child powerConst */
                powerConst?: (boolean|null);

                /** Child ftMode */
                ftMode?: (boolean|null);

                /** Child profile */
                profile?: (string|null);

                /** Child link */
                link?: (onrp.diag.Link.$Properties|null);

                /** Child sec */
                sec?: (number|null);

                /** Child pledge */
                pledge?: (boolean|null);

                /** Child releasePending */
                releasePending?: (boolean|null);

                /** Child alloc */
                alloc?: (onrp.diag.Alloc.$Properties|null);

                /** Child lastSeenMs */
                lastSeenMs?: (number|null);

                /** Child rssi_2 */
                rssi_2?: (number|null);

                /** Child snr */
                snr?: (number|null);

                /** Child t2Valid */
                t2Valid?: (boolean|null);

                /** Child t2Corr */
                t2Corr?: (number|null);

                /** Child queued */
                queued?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Child. */
            type $Shape = onrp.diag.Child.$Properties;
        }

        /**
         * Properties of a System.
         * @deprecated Use onrp.diag.System.$Properties instead.
         */
        interface ISystem extends onrp.diag.System.$Properties {
        }

        /** Represents a System. */
        class System {

            /**
             * Constructs a new System.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.System.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** System uptimeS. */
            uptimeS: number;

            /** System firmware. */
            firmware: string;

            /** System modemFirmware. */
            modemFirmware: string;

            /** System resetCause. */
            resetCause: number;

            /** System batteryMv. */
            batteryMv: number;

            /** System charging. */
            charging: boolean;

            /** System power. */
            power: number;

            /** System heapFree. */
            heapFree: number;

            /** System heapMin. */
            heapMin: number;

            /** System temperatureC. */
            temperatureC: number;

            /**
             * Creates a new System instance using the specified properties.
             * @param [properties] Properties to set
             * @returns System instance
             */
            static create(properties: onrp.diag.System.$Shape): onrp.diag.System & onrp.diag.System.$Shape;
            static create(properties?: onrp.diag.System.$Properties): onrp.diag.System;

            /**
             * Encodes the specified System message. Does not implicitly {@link onrp.diag.System.verify|verify} messages.
             * @param message System message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.System.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified System message, length delimited. Does not implicitly {@link onrp.diag.System.verify|verify} messages.
             * @param message System message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.System.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a System message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.System & onrp.diag.System.$Shape} System
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.System & onrp.diag.System.$Shape;

            /**
             * Decodes a System message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.System & onrp.diag.System.$Shape} System
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.System & onrp.diag.System.$Shape;

            /**
             * Verifies a System message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a System message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns System
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.System;

            /**
             * Creates a plain object from a System message. Also converts values to other types if specified.
             * @param message System
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.System, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this System to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for System
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace System {

            /** Properties of a System. */
            interface $Properties {

                /** System uptimeS */
                uptimeS?: (number|null);

                /** System firmware */
                firmware?: (string|null);

                /** System modemFirmware */
                modemFirmware?: (string|null);

                /** System resetCause */
                resetCause?: (number|null);

                /** System batteryMv */
                batteryMv?: (number|null);

                /** System charging */
                charging?: (boolean|null);

                /** System power */
                power?: (number|null);

                /** System heapFree */
                heapFree?: (number|null);

                /** System heapMin */
                heapMin?: (number|null);

                /** System temperatureC */
                temperatureC?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a System. */
            type $Shape = onrp.diag.System.$Properties;
        }

        /**
         * Properties of a HostDiag.
         * @deprecated Use onrp.diag.HostDiag.$Properties instead.
         */
        interface IHostDiag extends onrp.diag.HostDiag.$Properties {
        }

        /** Represents a HostDiag. */
        class HostDiag {

            /**
             * Constructs a new HostDiag.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.HostDiag.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** HostDiag uptimeS. */
            uptimeS: number;

            /** HostDiag firmware. */
            firmware: string;

            /** HostDiag resetReason. */
            resetReason: number;

            /** HostDiag heapFree. */
            heapFree: number;

            /** HostDiag heapMin. */
            heapMin: number;

            /** HostDiag linkAlive. */
            linkAlive: boolean;

            /** HostDiag linkVersion. */
            linkVersion: number;

            /** HostDiag hbAgeMs. */
            hbAgeMs: number;

            /** HostDiag crcErrors. */
            crcErrors: number;

            /** HostDiag rxFrames. */
            rxFrames: number;

            /** HostDiag radioResets. */
            radioResets: number;

            /** HostDiag radioUptimeS. */
            radioUptimeS: number;

            /** HostDiag radioCrcErrors. */
            radioCrcErrors: number;

            /** HostDiag radioRxFrames. */
            radioRxFrames: number;

            /** HostDiag radioTxFrames. */
            radioTxFrames: number;

            /** HostDiag timeSynced. */
            timeSynced: boolean;

            /** HostDiag mqttPublishes. */
            mqttPublishes: number;

            /** HostDiag mqttErrors. */
            mqttErrors: number;

            /** HostDiag meshUp. */
            meshUp: number;

            /** HostDiag meshUpErrors. */
            meshUpErrors: number;

            /** HostDiag joiningLeftS. */
            joiningLeftS: number;

            /** HostDiag nodesKnown. */
            nodesKnown: number;

            /**
             * Creates a new HostDiag instance using the specified properties.
             * @param [properties] Properties to set
             * @returns HostDiag instance
             */
            static create(properties: onrp.diag.HostDiag.$Shape): onrp.diag.HostDiag & onrp.diag.HostDiag.$Shape;
            static create(properties?: onrp.diag.HostDiag.$Properties): onrp.diag.HostDiag;

            /**
             * Encodes the specified HostDiag message. Does not implicitly {@link onrp.diag.HostDiag.verify|verify} messages.
             * @param message HostDiag message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.HostDiag.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified HostDiag message, length delimited. Does not implicitly {@link onrp.diag.HostDiag.verify|verify} messages.
             * @param message HostDiag message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.HostDiag.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a HostDiag message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.HostDiag & onrp.diag.HostDiag.$Shape} HostDiag
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.HostDiag & onrp.diag.HostDiag.$Shape;

            /**
             * Decodes a HostDiag message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.HostDiag & onrp.diag.HostDiag.$Shape} HostDiag
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.HostDiag & onrp.diag.HostDiag.$Shape;

            /**
             * Verifies a HostDiag message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a HostDiag message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns HostDiag
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.HostDiag;

            /**
             * Creates a plain object from a HostDiag message. Also converts values to other types if specified.
             * @param message HostDiag
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.HostDiag, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this HostDiag to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for HostDiag
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace HostDiag {

            /** Properties of a HostDiag. */
            interface $Properties {

                /** HostDiag uptimeS */
                uptimeS?: (number|null);

                /** HostDiag firmware */
                firmware?: (string|null);

                /** HostDiag resetReason */
                resetReason?: (number|null);

                /** HostDiag heapFree */
                heapFree?: (number|null);

                /** HostDiag heapMin */
                heapMin?: (number|null);

                /** HostDiag linkAlive */
                linkAlive?: (boolean|null);

                /** HostDiag linkVersion */
                linkVersion?: (number|null);

                /** HostDiag hbAgeMs */
                hbAgeMs?: (number|null);

                /** HostDiag crcErrors */
                crcErrors?: (number|null);

                /** HostDiag rxFrames */
                rxFrames?: (number|null);

                /** HostDiag radioResets */
                radioResets?: (number|null);

                /** HostDiag radioUptimeS */
                radioUptimeS?: (number|null);

                /** HostDiag radioCrcErrors */
                radioCrcErrors?: (number|null);

                /** HostDiag radioRxFrames */
                radioRxFrames?: (number|null);

                /** HostDiag radioTxFrames */
                radioTxFrames?: (number|null);

                /** HostDiag timeSynced */
                timeSynced?: (boolean|null);

                /** HostDiag mqttPublishes */
                mqttPublishes?: (number|null);

                /** HostDiag mqttErrors */
                mqttErrors?: (number|null);

                /** HostDiag meshUp */
                meshUp?: (number|null);

                /** HostDiag meshUpErrors */
                meshUpErrors?: (number|null);

                /** HostDiag joiningLeftS */
                joiningLeftS?: (number|null);

                /** HostDiag nodesKnown */
                nodesKnown?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a HostDiag. */
            type $Shape = onrp.diag.HostDiag.$Properties;
        }

        /**
         * Properties of a Sync.
         * @deprecated Use onrp.diag.Sync.$Properties instead.
         */
        interface ISync extends onrp.diag.Sync.$Properties {
        }

        /** Represents a Sync. */
        class Sync {

            /**
             * Constructs a new Sync.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.Sync.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Sync rssi_2. */
            rssi_2: number;

            /** Sync driftPpb. */
            driftPpb: number;

            /** Sync t2Corr. */
            t2Corr: number;

            /** Sync t2Max. */
            t2Max: number;

            /** Sync t2AgeMs. */
            t2AgeMs: number;

            /** Sync cw. */
            cw: number;

            /** Sync holdMs. */
            holdMs: number;

            /** Sync queued. */
            queued: number;

            /** Sync dataMissed. */
            dataMissed: number;

            /** Sync routeCost. */
            routeCost: number;

            /** Sync candidates. */
            candidates: number;

            /** Sync uptimeS. */
            uptimeS: number;

            /** Sync batteryMv. */
            batteryMv: number;

            /** Sync charging. */
            charging: boolean;

            /**
             * Creates a new Sync instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Sync instance
             */
            static create(properties: onrp.diag.Sync.$Shape): onrp.diag.Sync & onrp.diag.Sync.$Shape;
            static create(properties?: onrp.diag.Sync.$Properties): onrp.diag.Sync;

            /**
             * Encodes the specified Sync message. Does not implicitly {@link onrp.diag.Sync.verify|verify} messages.
             * @param message Sync message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.Sync.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Sync message, length delimited. Does not implicitly {@link onrp.diag.Sync.verify|verify} messages.
             * @param message Sync message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.Sync.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Sync message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.Sync & onrp.diag.Sync.$Shape} Sync
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.Sync & onrp.diag.Sync.$Shape;

            /**
             * Decodes a Sync message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.Sync & onrp.diag.Sync.$Shape} Sync
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.Sync & onrp.diag.Sync.$Shape;

            /**
             * Verifies a Sync message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Sync message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Sync
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.Sync;

            /**
             * Creates a plain object from a Sync message. Also converts values to other types if specified.
             * @param message Sync
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.Sync, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Sync to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Sync
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Sync {

            /** Properties of a Sync. */
            interface $Properties {

                /** Sync rssi_2 */
                rssi_2?: (number|null);

                /** Sync driftPpb */
                driftPpb?: (number|null);

                /** Sync t2Corr */
                t2Corr?: (number|null);

                /** Sync t2Max */
                t2Max?: (number|null);

                /** Sync t2AgeMs */
                t2AgeMs?: (number|null);

                /** Sync cw */
                cw?: (number|null);

                /** Sync holdMs */
                holdMs?: (number|null);

                /** Sync queued */
                queued?: (number|null);

                /** Sync dataMissed */
                dataMissed?: (number|null);

                /** Sync routeCost */
                routeCost?: (number|null);

                /** Sync candidates */
                candidates?: (number|null);

                /** Sync uptimeS */
                uptimeS?: (number|null);

                /** Sync batteryMv */
                batteryMv?: (number|null);

                /** Sync charging */
                charging?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Sync. */
            type $Shape = onrp.diag.Sync.$Properties;
        }

        /**
         * Properties of a Report.
         * @deprecated Use onrp.diag.Report.$Properties instead.
         */
        interface IReport extends onrp.diag.Report.$Properties {
        }

        /** Represents a Report. */
        class Report {

            /**
             * Constructs a new Report.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.diag.Report.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Report seq. */
            seq: number;

            /** Report full. */
            full: boolean;

            /** Report mac. */
            mac?: (onrp.diag.MacState.$Properties|null);

            /** Report macStats. */
            macStats?: (onrp.diag.MacStats.$Properties|null);

            /** Report data. */
            data?: (onrp.diag.DataStats.$Properties|null);

            /** Report net. */
            net?: (onrp.diag.NetStats.$Properties|null);

            /** Report system. */
            system?: (onrp.diag.System.$Properties|null);

            /** Report fmap. */
            fmap?: (onrp.diag.FrameMap.$Properties|null);

            /** Report child. */
            child?: (onrp.diag.Child.$Properties|null);

            /** Report host. */
            host?: (onrp.diag.HostDiag.$Properties|null);

            /** Report sync. */
            sync?: (onrp.diag.Sync.$Properties|null);

            /** Report cell. */
            cell?: (onrp.diag.MacState.$Properties|null);

            /**
             * Creates a new Report instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Report instance
             */
            static create(properties: onrp.diag.Report.$Shape): onrp.diag.Report & onrp.diag.Report.$Shape;
            static create(properties?: onrp.diag.Report.$Properties): onrp.diag.Report;

            /**
             * Encodes the specified Report message. Does not implicitly {@link onrp.diag.Report.verify|verify} messages.
             * @param message Report message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.diag.Report.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Report message, length delimited. Does not implicitly {@link onrp.diag.Report.verify|verify} messages.
             * @param message Report message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.diag.Report.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Report message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.diag.Report & onrp.diag.Report.$Shape} Report
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.diag.Report & onrp.diag.Report.$Shape;

            /**
             * Decodes a Report message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.diag.Report & onrp.diag.Report.$Shape} Report
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.diag.Report & onrp.diag.Report.$Shape;

            /**
             * Verifies a Report message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Report message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Report
             */
            static fromObject(object: { [k: string]: any }): onrp.diag.Report;

            /**
             * Creates a plain object from a Report message. Also converts values to other types if specified.
             * @param message Report
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.diag.Report, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Report to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Report
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Report {

            /** Properties of a Report. */
            interface $Properties {

                /** Report seq */
                seq?: (number|null);

                /** Report full */
                full?: (boolean|null);

                /** Report mac */
                mac?: (onrp.diag.MacState.$Properties|null);

                /** Report macStats */
                macStats?: (onrp.diag.MacStats.$Properties|null);

                /** Report data */
                data?: (onrp.diag.DataStats.$Properties|null);

                /** Report net */
                net?: (onrp.diag.NetStats.$Properties|null);

                /** Report system */
                system?: (onrp.diag.System.$Properties|null);

                /** Report fmap */
                fmap?: (onrp.diag.FrameMap.$Properties|null);

                /** Report child */
                child?: (onrp.diag.Child.$Properties|null);

                /** Report host */
                host?: (onrp.diag.HostDiag.$Properties|null);

                /** Report sync */
                sync?: (onrp.diag.Sync.$Properties|null);

                /** Report cell */
                cell?: (onrp.diag.MacState.$Properties|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Report. */
            type $Shape = onrp.diag.Report.$Properties;
        }
    }

    /** Namespace cloud. */
    namespace cloud {

        /**
         * Properties of an UplinkEnvelope.
         * @deprecated Use onrp.cloud.UplinkEnvelope.$Properties instead.
         */
        interface IUplinkEnvelope extends onrp.cloud.UplinkEnvelope.$Properties {
        }

        /** Represents an UplinkEnvelope. */
        class UplinkEnvelope {

            /**
             * Constructs a new UplinkEnvelope.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.UplinkEnvelope.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** UplinkEnvelope ts. */
            ts?: (google.protobuf.Timestamp.$Properties|null);

            /** UplinkEnvelope gatewayCode. */
            gatewayCode: string;

            /** UplinkEnvelope deviceFrame. */
            deviceFrame?: (onrp.cloud.GatewayDeviceFrame.$Properties|null);

            /** UplinkEnvelope peerMessage. */
            peerMessage?: (onrp.peer.PeerMessage.$Properties|null);

            /** UplinkEnvelope peerWord. */
            peerWord?: (onrp.peer.PeerWord.$Properties|null);

            /** UplinkEnvelope gatewayStatus. */
            gatewayStatus?: (onrp.cloud.GatewayStatus.$Properties|null);

            /** UplinkEnvelope gatewayEvent. */
            gatewayEvent?: (onrp.cloud.GatewayEvent.$Properties|null);

            /** UplinkEnvelope joinNode. */
            joinNode?: (onrp.cloud.JoinNode.$Properties|null);

            /** UplinkEnvelope joinLog. */
            joinLog?: (onrp.cloud.JoinLogEntry.$Properties|null);

            /** UplinkEnvelope gatewayDiag. */
            gatewayDiag?: (onrp.cloud.GatewayDiag.$Properties|null);

            /** UplinkEnvelope gatewaySettings. */
            gatewaySettings?: (onrp.settings.Settings.$Properties|null);

            /** UplinkEnvelope nodeUpdate. */
            nodeUpdate?: (onrp.cloud.NodeUpdateReport.$Properties|null);

            /** UplinkEnvelope commandResult. */
            commandResult?: (onrp.cloud.DeviceCommandResult.$Properties|null);

            /** UplinkEnvelope networkState. */
            networkState?: (onrp.cloud.NetworkState.$Properties|null);

            /** UplinkEnvelope payload. */
            payload?: ("deviceFrame"|"peerMessage"|"peerWord"|"gatewayStatus"|"gatewayEvent"|"joinNode"|"joinLog"|"gatewayDiag"|"gatewaySettings"|"nodeUpdate"|"commandResult"|"networkState");

            /**
             * Creates a new UplinkEnvelope instance using the specified properties.
             * @param [properties] Properties to set
             * @returns UplinkEnvelope instance
             */
            static create(properties: onrp.cloud.UplinkEnvelope.$Shape): onrp.cloud.UplinkEnvelope & onrp.cloud.UplinkEnvelope.$Shape;
            static create(properties?: onrp.cloud.UplinkEnvelope.$Properties): onrp.cloud.UplinkEnvelope;

            /**
             * Encodes the specified UplinkEnvelope message. Does not implicitly {@link onrp.cloud.UplinkEnvelope.verify|verify} messages.
             * @param message UplinkEnvelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.UplinkEnvelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified UplinkEnvelope message, length delimited. Does not implicitly {@link onrp.cloud.UplinkEnvelope.verify|verify} messages.
             * @param message UplinkEnvelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.UplinkEnvelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an UplinkEnvelope message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.UplinkEnvelope & onrp.cloud.UplinkEnvelope.$Shape} UplinkEnvelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.UplinkEnvelope & onrp.cloud.UplinkEnvelope.$Shape;

            /**
             * Decodes an UplinkEnvelope message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.UplinkEnvelope & onrp.cloud.UplinkEnvelope.$Shape} UplinkEnvelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.UplinkEnvelope & onrp.cloud.UplinkEnvelope.$Shape;

            /**
             * Verifies an UplinkEnvelope message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an UplinkEnvelope message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns UplinkEnvelope
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.UplinkEnvelope;

            /**
             * Creates a plain object from an UplinkEnvelope message. Also converts values to other types if specified.
             * @param message UplinkEnvelope
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.UplinkEnvelope, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this UplinkEnvelope to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for UplinkEnvelope
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace UplinkEnvelope {

            /** Properties of an UplinkEnvelope. */
            interface $Properties {

                /** UplinkEnvelope ts */
                ts?: (google.protobuf.Timestamp.$Properties|null);

                /** UplinkEnvelope gatewayCode */
                gatewayCode?: (string|null);

                /** UplinkEnvelope deviceFrame */
                deviceFrame?: (onrp.cloud.GatewayDeviceFrame.$Properties|null);

                /** UplinkEnvelope peerMessage */
                peerMessage?: (onrp.peer.PeerMessage.$Properties|null);

                /** UplinkEnvelope peerWord */
                peerWord?: (onrp.peer.PeerWord.$Properties|null);

                /** UplinkEnvelope gatewayStatus */
                gatewayStatus?: (onrp.cloud.GatewayStatus.$Properties|null);

                /** UplinkEnvelope gatewayEvent */
                gatewayEvent?: (onrp.cloud.GatewayEvent.$Properties|null);

                /** UplinkEnvelope joinNode */
                joinNode?: (onrp.cloud.JoinNode.$Properties|null);

                /** UplinkEnvelope joinLog */
                joinLog?: (onrp.cloud.JoinLogEntry.$Properties|null);

                /** UplinkEnvelope gatewayDiag */
                gatewayDiag?: (onrp.cloud.GatewayDiag.$Properties|null);

                /** UplinkEnvelope gatewaySettings */
                gatewaySettings?: (onrp.settings.Settings.$Properties|null);

                /** UplinkEnvelope nodeUpdate */
                nodeUpdate?: (onrp.cloud.NodeUpdateReport.$Properties|null);

                /** UplinkEnvelope commandResult */
                commandResult?: (onrp.cloud.DeviceCommandResult.$Properties|null);

                /** UplinkEnvelope networkState */
                networkState?: (onrp.cloud.NetworkState.$Properties|null);

                /** UplinkEnvelope payload */
                payload?: ("deviceFrame"|"peerMessage"|"peerWord"|"gatewayStatus"|"gatewayEvent"|"joinNode"|"joinLog"|"gatewayDiag"|"gatewaySettings"|"nodeUpdate"|"commandResult"|"networkState");

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Narrowed shape of an UplinkEnvelope. */
            type $Shape = {
              ts?: google.protobuf.Timestamp.$Shape|null;
              gatewayCode?: string|null;
              deviceFrame?: onrp.cloud.GatewayDeviceFrame.$Shape|null;
              peerMessage?: onrp.peer.PeerMessage.$Shape|null;
              peerWord?: onrp.peer.PeerWord.$Shape|null;
              gatewayStatus?: onrp.cloud.GatewayStatus.$Shape|null;
              gatewayEvent?: onrp.cloud.GatewayEvent.$Shape|null;
              joinNode?: onrp.cloud.JoinNode.$Shape|null;
              joinLog?: onrp.cloud.JoinLogEntry.$Shape|null;
              gatewayDiag?: onrp.cloud.GatewayDiag.$Shape|null;
              gatewaySettings?: onrp.settings.Settings.$Shape|null;
              nodeUpdate?: onrp.cloud.NodeUpdateReport.$Shape|null;
              commandResult?: onrp.cloud.DeviceCommandResult.$Shape|null;
              networkState?: onrp.cloud.NetworkState.$Shape|null;
              $unknowns?: Uint8Array[];
            } & (
              ({ payload?: undefined; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "deviceFrame"; deviceFrame: onrp.cloud.GatewayDeviceFrame.$Shape; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "peerMessage"; deviceFrame?: null; peerMessage: onrp.peer.PeerMessage.$Shape; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "peerWord"; deviceFrame?: null; peerMessage?: null; peerWord: onrp.peer.PeerWord.$Shape; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "gatewayStatus"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus: onrp.cloud.GatewayStatus.$Shape; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "gatewayEvent"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent: onrp.cloud.GatewayEvent.$Shape; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "joinNode"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode: onrp.cloud.JoinNode.$Shape; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "joinLog"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog: onrp.cloud.JoinLogEntry.$Shape; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "gatewayDiag"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag: onrp.cloud.GatewayDiag.$Shape; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "gatewaySettings"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings: onrp.settings.Settings.$Shape; nodeUpdate?: null; commandResult?: null; networkState?: null }|{ payload?: "nodeUpdate"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate: onrp.cloud.NodeUpdateReport.$Shape; commandResult?: null; networkState?: null }|{ payload?: "commandResult"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult: onrp.cloud.DeviceCommandResult.$Shape; networkState?: null }|{ payload?: "networkState"; deviceFrame?: null; peerMessage?: null; peerWord?: null; gatewayStatus?: null; gatewayEvent?: null; joinNode?: null; joinLog?: null; gatewayDiag?: null; gatewaySettings?: null; nodeUpdate?: null; commandResult?: null; networkState: onrp.cloud.NetworkState.$Shape })
            );
        }

        /**
         * Properties of a GatewayDeviceFrame.
         * @deprecated Use onrp.cloud.GatewayDeviceFrame.$Properties instead.
         */
        interface IGatewayDeviceFrame extends onrp.cloud.GatewayDeviceFrame.$Properties {
        }

        /** Represents a GatewayDeviceFrame. */
        class GatewayDeviceFrame {

            /**
             * Constructs a new GatewayDeviceFrame.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.GatewayDeviceFrame.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** GatewayDeviceFrame meshEnvelope. */
            meshEnvelope: Uint8Array;

            /** GatewayDeviceFrame deviceCode. */
            deviceCode: string;

            /** GatewayDeviceFrame receivedAt. */
            receivedAt?: (google.protobuf.Timestamp.$Properties|null);

            /** GatewayDeviceFrame meshRssiDbm. */
            meshRssiDbm?: (number|null);

            /** GatewayDeviceFrame meshLqi. */
            meshLqi?: (number|null);

            /** GatewayDeviceFrame hopCount. */
            hopCount?: (number|null);

            /** GatewayDeviceFrame upstreamNeighborEui64. */
            upstreamNeighborEui64?: (Uint8Array|null);

            /** GatewayDeviceFrame appMessage. */
            appMessage: Uint8Array;

            /** GatewayDeviceFrame meshDelayMs. */
            meshDelayMs?: (number|null);

            /**
             * Creates a new GatewayDeviceFrame instance using the specified properties.
             * @param [properties] Properties to set
             * @returns GatewayDeviceFrame instance
             */
            static create(properties: onrp.cloud.GatewayDeviceFrame.$Shape): onrp.cloud.GatewayDeviceFrame & onrp.cloud.GatewayDeviceFrame.$Shape;
            static create(properties?: onrp.cloud.GatewayDeviceFrame.$Properties): onrp.cloud.GatewayDeviceFrame;

            /**
             * Encodes the specified GatewayDeviceFrame message. Does not implicitly {@link onrp.cloud.GatewayDeviceFrame.verify|verify} messages.
             * @param message GatewayDeviceFrame message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.GatewayDeviceFrame.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified GatewayDeviceFrame message, length delimited. Does not implicitly {@link onrp.cloud.GatewayDeviceFrame.verify|verify} messages.
             * @param message GatewayDeviceFrame message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.GatewayDeviceFrame.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a GatewayDeviceFrame message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.GatewayDeviceFrame & onrp.cloud.GatewayDeviceFrame.$Shape} GatewayDeviceFrame
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.GatewayDeviceFrame & onrp.cloud.GatewayDeviceFrame.$Shape;

            /**
             * Decodes a GatewayDeviceFrame message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.GatewayDeviceFrame & onrp.cloud.GatewayDeviceFrame.$Shape} GatewayDeviceFrame
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.GatewayDeviceFrame & onrp.cloud.GatewayDeviceFrame.$Shape;

            /**
             * Verifies a GatewayDeviceFrame message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a GatewayDeviceFrame message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns GatewayDeviceFrame
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.GatewayDeviceFrame;

            /**
             * Creates a plain object from a GatewayDeviceFrame message. Also converts values to other types if specified.
             * @param message GatewayDeviceFrame
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.GatewayDeviceFrame, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this GatewayDeviceFrame to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for GatewayDeviceFrame
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace GatewayDeviceFrame {

            /** Properties of a GatewayDeviceFrame. */
            interface $Properties {

                /** GatewayDeviceFrame meshEnvelope */
                meshEnvelope?: (Uint8Array|null);

                /** GatewayDeviceFrame deviceCode */
                deviceCode?: (string|null);

                /** GatewayDeviceFrame receivedAt */
                receivedAt?: (google.protobuf.Timestamp.$Properties|null);

                /** GatewayDeviceFrame meshRssiDbm */
                meshRssiDbm?: (number|null);

                /** GatewayDeviceFrame meshLqi */
                meshLqi?: (number|null);

                /** GatewayDeviceFrame hopCount */
                hopCount?: (number|null);

                /** GatewayDeviceFrame upstreamNeighborEui64 */
                upstreamNeighborEui64?: (Uint8Array|null);

                /** GatewayDeviceFrame appMessage */
                appMessage?: (Uint8Array|null);

                /** GatewayDeviceFrame meshDelayMs */
                meshDelayMs?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a GatewayDeviceFrame. */
            type $Shape = onrp.cloud.GatewayDeviceFrame.$Properties;
        }

        /**
         * Properties of a DeviceCommandResult.
         * @deprecated Use onrp.cloud.DeviceCommandResult.$Properties instead.
         */
        interface IDeviceCommandResult extends onrp.cloud.DeviceCommandResult.$Properties {
        }

        /** Represents a DeviceCommandResult. */
        class DeviceCommandResult {

            /**
             * Constructs a new DeviceCommandResult.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.DeviceCommandResult.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DeviceCommandResult ref. */
            ref: number;

            /** DeviceCommandResult delivered. */
            delivered: boolean;

            /**
             * Creates a new DeviceCommandResult instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DeviceCommandResult instance
             */
            static create(properties: onrp.cloud.DeviceCommandResult.$Shape): onrp.cloud.DeviceCommandResult & onrp.cloud.DeviceCommandResult.$Shape;
            static create(properties?: onrp.cloud.DeviceCommandResult.$Properties): onrp.cloud.DeviceCommandResult;

            /**
             * Encodes the specified DeviceCommandResult message. Does not implicitly {@link onrp.cloud.DeviceCommandResult.verify|verify} messages.
             * @param message DeviceCommandResult message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.DeviceCommandResult.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DeviceCommandResult message, length delimited. Does not implicitly {@link onrp.cloud.DeviceCommandResult.verify|verify} messages.
             * @param message DeviceCommandResult message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.DeviceCommandResult.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DeviceCommandResult message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.DeviceCommandResult & onrp.cloud.DeviceCommandResult.$Shape} DeviceCommandResult
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.DeviceCommandResult & onrp.cloud.DeviceCommandResult.$Shape;

            /**
             * Decodes a DeviceCommandResult message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.DeviceCommandResult & onrp.cloud.DeviceCommandResult.$Shape} DeviceCommandResult
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.DeviceCommandResult & onrp.cloud.DeviceCommandResult.$Shape;

            /**
             * Verifies a DeviceCommandResult message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DeviceCommandResult message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DeviceCommandResult
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.DeviceCommandResult;

            /**
             * Creates a plain object from a DeviceCommandResult message. Also converts values to other types if specified.
             * @param message DeviceCommandResult
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.DeviceCommandResult, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DeviceCommandResult to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DeviceCommandResult
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DeviceCommandResult {

            /** Properties of a DeviceCommandResult. */
            interface $Properties {

                /** DeviceCommandResult ref */
                ref?: (number|null);

                /** DeviceCommandResult delivered */
                delivered?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DeviceCommandResult. */
            type $Shape = onrp.cloud.DeviceCommandResult.$Properties;
        }

        /**
         * Properties of a GatewayStatus.
         * @deprecated Use onrp.cloud.GatewayStatus.$Properties instead.
         */
        interface IGatewayStatus extends onrp.cloud.GatewayStatus.$Properties {
        }

        /** Represents a GatewayStatus. */
        class GatewayStatus {

            /**
             * Constructs a new GatewayStatus.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.GatewayStatus.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** GatewayStatus firmware. */
            firmware: string;

            /** GatewayStatus uptimeSec. */
            uptimeSec: number;

            /** GatewayStatus nodeCount. */
            nodeCount: number;

            /** GatewayStatus meshDepth. */
            meshDepth: number;

            /** GatewayStatus region. */
            region?: (string|null);

            /** GatewayStatus radioFirmware. */
            radioFirmware: string;

            /** GatewayStatus hwModel. */
            hwModel: number;

            /** GatewayStatus joiningLeftS. */
            joiningLeftS: number;

            /** GatewayStatus joiningHow. */
            joiningHow: onrp.cloud.JoinNode.How;

            /** GatewayStatus airtime. */
            airtime?: (onrp.cloud.AirtimeProfiles.$Properties|null);

            /**
             * Creates a new GatewayStatus instance using the specified properties.
             * @param [properties] Properties to set
             * @returns GatewayStatus instance
             */
            static create(properties: onrp.cloud.GatewayStatus.$Shape): onrp.cloud.GatewayStatus & onrp.cloud.GatewayStatus.$Shape;
            static create(properties?: onrp.cloud.GatewayStatus.$Properties): onrp.cloud.GatewayStatus;

            /**
             * Encodes the specified GatewayStatus message. Does not implicitly {@link onrp.cloud.GatewayStatus.verify|verify} messages.
             * @param message GatewayStatus message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.GatewayStatus.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified GatewayStatus message, length delimited. Does not implicitly {@link onrp.cloud.GatewayStatus.verify|verify} messages.
             * @param message GatewayStatus message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.GatewayStatus.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a GatewayStatus message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.GatewayStatus & onrp.cloud.GatewayStatus.$Shape} GatewayStatus
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.GatewayStatus & onrp.cloud.GatewayStatus.$Shape;

            /**
             * Decodes a GatewayStatus message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.GatewayStatus & onrp.cloud.GatewayStatus.$Shape} GatewayStatus
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.GatewayStatus & onrp.cloud.GatewayStatus.$Shape;

            /**
             * Verifies a GatewayStatus message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a GatewayStatus message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns GatewayStatus
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.GatewayStatus;

            /**
             * Creates a plain object from a GatewayStatus message. Also converts values to other types if specified.
             * @param message GatewayStatus
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.GatewayStatus, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this GatewayStatus to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for GatewayStatus
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace GatewayStatus {

            /** Properties of a GatewayStatus. */
            interface $Properties {

                /** GatewayStatus firmware */
                firmware?: (string|null);

                /** GatewayStatus uptimeSec */
                uptimeSec?: (number|null);

                /** GatewayStatus nodeCount */
                nodeCount?: (number|null);

                /** GatewayStatus meshDepth */
                meshDepth?: (number|null);

                /** GatewayStatus region */
                region?: (string|null);

                /** GatewayStatus radioFirmware */
                radioFirmware?: (string|null);

                /** GatewayStatus hwModel */
                hwModel?: (number|null);

                /** GatewayStatus joiningLeftS */
                joiningLeftS?: (number|null);

                /** GatewayStatus joiningHow */
                joiningHow?: (onrp.cloud.JoinNode.How|null);

                /** GatewayStatus airtime */
                airtime?: (onrp.cloud.AirtimeProfiles.$Properties|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a GatewayStatus. */
            type $Shape = onrp.cloud.GatewayStatus.$Properties;
        }

        /**
         * Properties of an AirtimeProfile.
         * @deprecated Use onrp.cloud.AirtimeProfile.$Properties instead.
         */
        interface IAirtimeProfile extends onrp.cloud.AirtimeProfile.$Properties {
        }

        /** Represents an AirtimeProfile. */
        class AirtimeProfile {

            /**
             * Constructs a new AirtimeProfile.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.AirtimeProfile.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** AirtimeProfile name. */
            name: string;

            /** AirtimeProfile label. */
            label: string;

            /** AirtimeProfile tunable. */
            tunable: number;

            /** AirtimeProfile repetition. */
            repetition: number;

            /** AirtimeProfile length. */
            length: number;

            /** AirtimeProfile listenEvery. */
            listenEvery: number;

            /** AirtimeProfile alwaysListen. */
            alwaysListen: boolean;

            /** AirtimeProfile id. */
            id: number;

            /**
             * Creates a new AirtimeProfile instance using the specified properties.
             * @param [properties] Properties to set
             * @returns AirtimeProfile instance
             */
            static create(properties: onrp.cloud.AirtimeProfile.$Shape): onrp.cloud.AirtimeProfile & onrp.cloud.AirtimeProfile.$Shape;
            static create(properties?: onrp.cloud.AirtimeProfile.$Properties): onrp.cloud.AirtimeProfile;

            /**
             * Encodes the specified AirtimeProfile message. Does not implicitly {@link onrp.cloud.AirtimeProfile.verify|verify} messages.
             * @param message AirtimeProfile message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.AirtimeProfile.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified AirtimeProfile message, length delimited. Does not implicitly {@link onrp.cloud.AirtimeProfile.verify|verify} messages.
             * @param message AirtimeProfile message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.AirtimeProfile.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an AirtimeProfile message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.AirtimeProfile & onrp.cloud.AirtimeProfile.$Shape} AirtimeProfile
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.AirtimeProfile & onrp.cloud.AirtimeProfile.$Shape;

            /**
             * Decodes an AirtimeProfile message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.AirtimeProfile & onrp.cloud.AirtimeProfile.$Shape} AirtimeProfile
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.AirtimeProfile & onrp.cloud.AirtimeProfile.$Shape;

            /**
             * Verifies an AirtimeProfile message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an AirtimeProfile message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns AirtimeProfile
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.AirtimeProfile;

            /**
             * Creates a plain object from an AirtimeProfile message. Also converts values to other types if specified.
             * @param message AirtimeProfile
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.AirtimeProfile, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this AirtimeProfile to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for AirtimeProfile
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace AirtimeProfile {

            /** Properties of an AirtimeProfile. */
            interface $Properties {

                /** AirtimeProfile name */
                name?: (string|null);

                /** AirtimeProfile label */
                label?: (string|null);

                /** AirtimeProfile tunable */
                tunable?: (number|null);

                /** AirtimeProfile repetition */
                repetition?: (number|null);

                /** AirtimeProfile length */
                length?: (number|null);

                /** AirtimeProfile listenEvery */
                listenEvery?: (number|null);

                /** AirtimeProfile alwaysListen */
                alwaysListen?: (boolean|null);

                /** AirtimeProfile id */
                id?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an AirtimeProfile. */
            type $Shape = onrp.cloud.AirtimeProfile.$Properties;
        }

        /**
         * Properties of a GatewayDiag.
         * @deprecated Use onrp.cloud.GatewayDiag.$Properties instead.
         */
        interface IGatewayDiag extends onrp.cloud.GatewayDiag.$Properties {
        }

        /** Represents a GatewayDiag. */
        class GatewayDiag {

            /**
             * Constructs a new GatewayDiag.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.GatewayDiag.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** GatewayDiag source. */
            source: onrp.cloud.GatewayDiag.Source;

            /** GatewayDiag report. */
            report?: (onrp.diag.Report.$Properties|null);

            /**
             * Creates a new GatewayDiag instance using the specified properties.
             * @param [properties] Properties to set
             * @returns GatewayDiag instance
             */
            static create(properties: onrp.cloud.GatewayDiag.$Shape): onrp.cloud.GatewayDiag & onrp.cloud.GatewayDiag.$Shape;
            static create(properties?: onrp.cloud.GatewayDiag.$Properties): onrp.cloud.GatewayDiag;

            /**
             * Encodes the specified GatewayDiag message. Does not implicitly {@link onrp.cloud.GatewayDiag.verify|verify} messages.
             * @param message GatewayDiag message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.GatewayDiag.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified GatewayDiag message, length delimited. Does not implicitly {@link onrp.cloud.GatewayDiag.verify|verify} messages.
             * @param message GatewayDiag message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.GatewayDiag.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a GatewayDiag message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.GatewayDiag & onrp.cloud.GatewayDiag.$Shape} GatewayDiag
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.GatewayDiag & onrp.cloud.GatewayDiag.$Shape;

            /**
             * Decodes a GatewayDiag message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.GatewayDiag & onrp.cloud.GatewayDiag.$Shape} GatewayDiag
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.GatewayDiag & onrp.cloud.GatewayDiag.$Shape;

            /**
             * Verifies a GatewayDiag message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a GatewayDiag message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns GatewayDiag
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.GatewayDiag;

            /**
             * Creates a plain object from a GatewayDiag message. Also converts values to other types if specified.
             * @param message GatewayDiag
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.GatewayDiag, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this GatewayDiag to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for GatewayDiag
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace GatewayDiag {

            /** Properties of a GatewayDiag. */
            interface $Properties {

                /** GatewayDiag source */
                source?: (onrp.cloud.GatewayDiag.Source|null);

                /** GatewayDiag report */
                report?: (onrp.diag.Report.$Properties|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a GatewayDiag. */
            type $Shape = onrp.cloud.GatewayDiag.$Properties;

            /** Source enum. */
            enum Source {

                /** SOURCE_UNSPECIFIED value */
                SOURCE_UNSPECIFIED = 0,

                /** SOURCE_RADIO value */
                SOURCE_RADIO = 1,

                /** SOURCE_HOST value */
                SOURCE_HOST = 2
            }
        }

        /**
         * Properties of an AirtimeProfiles.
         * @deprecated Use onrp.cloud.AirtimeProfiles.$Properties instead.
         */
        interface IAirtimeProfiles extends onrp.cloud.AirtimeProfiles.$Properties {
        }

        /** Represents an AirtimeProfiles. */
        class AirtimeProfiles {

            /**
             * Constructs a new AirtimeProfiles.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.AirtimeProfiles.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** AirtimeProfiles profiles. */
            profiles: onrp.cloud.AirtimeProfile.$Properties[];

            /**
             * Creates a new AirtimeProfiles instance using the specified properties.
             * @param [properties] Properties to set
             * @returns AirtimeProfiles instance
             */
            static create(properties: onrp.cloud.AirtimeProfiles.$Shape): onrp.cloud.AirtimeProfiles & onrp.cloud.AirtimeProfiles.$Shape;
            static create(properties?: onrp.cloud.AirtimeProfiles.$Properties): onrp.cloud.AirtimeProfiles;

            /**
             * Encodes the specified AirtimeProfiles message. Does not implicitly {@link onrp.cloud.AirtimeProfiles.verify|verify} messages.
             * @param message AirtimeProfiles message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.AirtimeProfiles.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified AirtimeProfiles message, length delimited. Does not implicitly {@link onrp.cloud.AirtimeProfiles.verify|verify} messages.
             * @param message AirtimeProfiles message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.AirtimeProfiles.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an AirtimeProfiles message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.AirtimeProfiles & onrp.cloud.AirtimeProfiles.$Shape} AirtimeProfiles
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.AirtimeProfiles & onrp.cloud.AirtimeProfiles.$Shape;

            /**
             * Decodes an AirtimeProfiles message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.AirtimeProfiles & onrp.cloud.AirtimeProfiles.$Shape} AirtimeProfiles
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.AirtimeProfiles & onrp.cloud.AirtimeProfiles.$Shape;

            /**
             * Verifies an AirtimeProfiles message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an AirtimeProfiles message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns AirtimeProfiles
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.AirtimeProfiles;

            /**
             * Creates a plain object from an AirtimeProfiles message. Also converts values to other types if specified.
             * @param message AirtimeProfiles
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.AirtimeProfiles, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this AirtimeProfiles to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for AirtimeProfiles
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace AirtimeProfiles {

            /** Properties of an AirtimeProfiles. */
            interface $Properties {

                /** AirtimeProfiles profiles */
                profiles?: (onrp.cloud.AirtimeProfile.$Properties[]|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an AirtimeProfiles. */
            type $Shape = onrp.cloud.AirtimeProfiles.$Properties;
        }

        /**
         * Properties of a GatewayEvent.
         * @deprecated Use onrp.cloud.GatewayEvent.$Properties instead.
         */
        interface IGatewayEvent extends onrp.cloud.GatewayEvent.$Properties {
        }

        /** Represents a GatewayEvent. */
        class GatewayEvent {

            /**
             * Constructs a new GatewayEvent.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.GatewayEvent.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** GatewayEvent type. */
            type: onrp.cloud.GatewayEvent.Type;

            /** GatewayEvent payload. */
            payload: Uint8Array;

            /**
             * Creates a new GatewayEvent instance using the specified properties.
             * @param [properties] Properties to set
             * @returns GatewayEvent instance
             */
            static create(properties: onrp.cloud.GatewayEvent.$Shape): onrp.cloud.GatewayEvent & onrp.cloud.GatewayEvent.$Shape;
            static create(properties?: onrp.cloud.GatewayEvent.$Properties): onrp.cloud.GatewayEvent;

            /**
             * Encodes the specified GatewayEvent message. Does not implicitly {@link onrp.cloud.GatewayEvent.verify|verify} messages.
             * @param message GatewayEvent message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.GatewayEvent.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified GatewayEvent message, length delimited. Does not implicitly {@link onrp.cloud.GatewayEvent.verify|verify} messages.
             * @param message GatewayEvent message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.GatewayEvent.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a GatewayEvent message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.GatewayEvent & onrp.cloud.GatewayEvent.$Shape} GatewayEvent
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.GatewayEvent & onrp.cloud.GatewayEvent.$Shape;

            /**
             * Decodes a GatewayEvent message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.GatewayEvent & onrp.cloud.GatewayEvent.$Shape} GatewayEvent
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.GatewayEvent & onrp.cloud.GatewayEvent.$Shape;

            /**
             * Verifies a GatewayEvent message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a GatewayEvent message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns GatewayEvent
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.GatewayEvent;

            /**
             * Creates a plain object from a GatewayEvent message. Also converts values to other types if specified.
             * @param message GatewayEvent
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.GatewayEvent, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this GatewayEvent to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for GatewayEvent
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace GatewayEvent {

            /** Properties of a GatewayEvent. */
            interface $Properties {

                /** GatewayEvent type */
                type?: (onrp.cloud.GatewayEvent.Type|null);

                /** GatewayEvent payload */
                payload?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a GatewayEvent. */
            type $Shape = onrp.cloud.GatewayEvent.$Properties;

            /** Type enum. */
            enum Type {

                /** TYPE_UNSPECIFIED value */
                TYPE_UNSPECIFIED = 0,

                /** TYPE_BOOT value */
                TYPE_BOOT = 1,

                /** TYPE_OTA_PROGRESS value */
                TYPE_OTA_PROGRESS = 2,

                /** TYPE_ERROR value */
                TYPE_ERROR = 3,

                /** TYPE_UPDATE_FILE value */
                TYPE_UPDATE_FILE = 4
            }
        }

        /**
         * Properties of a JoinNode.
         * @deprecated Use onrp.cloud.JoinNode.$Properties instead.
         */
        interface IJoinNode extends onrp.cloud.JoinNode.$Properties {
        }

        /** Represents a JoinNode. */
        class JoinNode {

            /**
             * Constructs a new JoinNode.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.JoinNode.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** JoinNode change. */
            change: onrp.cloud.JoinNode.Change;

            /** JoinNode eui64. */
            eui64: Uint8Array;

            /** JoinNode publicKey. */
            publicKey: Uint8Array;

            /** JoinNode longRdId. */
            longRdId: number;

            /** JoinNode hwModel. */
            hwModel: number;

            /** JoinNode how. */
            how: onrp.cloud.JoinNode.How;

            /** JoinNode keyIndex. */
            keyIndex: number;

            /** JoinNode joinRecord. */
            joinRecord: Uint8Array;

            /**
             * Creates a new JoinNode instance using the specified properties.
             * @param [properties] Properties to set
             * @returns JoinNode instance
             */
            static create(properties: onrp.cloud.JoinNode.$Shape): onrp.cloud.JoinNode & onrp.cloud.JoinNode.$Shape;
            static create(properties?: onrp.cloud.JoinNode.$Properties): onrp.cloud.JoinNode;

            /**
             * Encodes the specified JoinNode message. Does not implicitly {@link onrp.cloud.JoinNode.verify|verify} messages.
             * @param message JoinNode message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.JoinNode.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified JoinNode message, length delimited. Does not implicitly {@link onrp.cloud.JoinNode.verify|verify} messages.
             * @param message JoinNode message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.JoinNode.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a JoinNode message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.JoinNode & onrp.cloud.JoinNode.$Shape} JoinNode
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.JoinNode & onrp.cloud.JoinNode.$Shape;

            /**
             * Decodes a JoinNode message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.JoinNode & onrp.cloud.JoinNode.$Shape} JoinNode
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.JoinNode & onrp.cloud.JoinNode.$Shape;

            /**
             * Verifies a JoinNode message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a JoinNode message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns JoinNode
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.JoinNode;

            /**
             * Creates a plain object from a JoinNode message. Also converts values to other types if specified.
             * @param message JoinNode
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.JoinNode, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this JoinNode to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for JoinNode
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace JoinNode {

            /** Properties of a JoinNode. */
            interface $Properties {

                /** JoinNode change */
                change?: (onrp.cloud.JoinNode.Change|null);

                /** JoinNode eui64 */
                eui64?: (Uint8Array|null);

                /** JoinNode publicKey */
                publicKey?: (Uint8Array|null);

                /** JoinNode longRdId */
                longRdId?: (number|null);

                /** JoinNode hwModel */
                hwModel?: (number|null);

                /** JoinNode how */
                how?: (onrp.cloud.JoinNode.How|null);

                /** JoinNode keyIndex */
                keyIndex?: (number|null);

                /** JoinNode joinRecord */
                joinRecord?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a JoinNode. */
            type $Shape = onrp.cloud.JoinNode.$Properties;

            /** Change enum. */
            enum Change {

                /** CHANGE_UNSPECIFIED value */
                CHANGE_UNSPECIFIED = 0,

                /** CHANGE_ADMITTED value */
                CHANGE_ADMITTED = 1,

                /** CHANGE_REJOINED value */
                CHANGE_REJOINED = 2,

                /** CHANGE_REMOVED value */
                CHANGE_REMOVED = 3,

                /** CHANGE_SYNC value */
                CHANGE_SYNC = 4,

                /** CHANGE_PENDING value */
                CHANGE_PENDING = 5,

                /** CHANGE_KEYS value */
                CHANGE_KEYS = 6,

                /** CHANGE_RECORD value */
                CHANGE_RECORD = 7,

                /** CHANGE_NEED value */
                CHANGE_NEED = 8
            }

            /** How enum. */
            enum How {

                /** HOW_UNSPECIFIED value */
                HOW_UNSPECIFIED = 0,

                /** HOW_LOCAL value */
                HOW_LOCAL = 1,

                /** HOW_REMOTE value */
                HOW_REMOTE = 2,

                /** HOW_KNOWN value */
                HOW_KNOWN = 3
            }
        }

        /**
         * Properties of a JoinLogEntry.
         * @deprecated Use onrp.cloud.JoinLogEntry.$Properties instead.
         */
        interface IJoinLogEntry extends onrp.cloud.JoinLogEntry.$Properties {
        }

        /** Represents a JoinLogEntry. */
        class JoinLogEntry {

            /**
             * Constructs a new JoinLogEntry.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.JoinLogEntry.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** JoinLogEntry seq. */
            seq: number;

            /** JoinLogEntry t. */
            t: number;

            /** JoinLogEntry event. */
            event: onrp.cloud.JoinLogEntry.Event;

            /** JoinLogEntry eui64. */
            eui64: Uint8Array;

            /** JoinLogEntry detail. */
            detail: number;

            /** JoinLogEntry reason. */
            reason: string;

            /** JoinLogEntry how. */
            how: onrp.cloud.JoinNode.How;

            /**
             * Creates a new JoinLogEntry instance using the specified properties.
             * @param [properties] Properties to set
             * @returns JoinLogEntry instance
             */
            static create(properties: onrp.cloud.JoinLogEntry.$Shape): onrp.cloud.JoinLogEntry & onrp.cloud.JoinLogEntry.$Shape;
            static create(properties?: onrp.cloud.JoinLogEntry.$Properties): onrp.cloud.JoinLogEntry;

            /**
             * Encodes the specified JoinLogEntry message. Does not implicitly {@link onrp.cloud.JoinLogEntry.verify|verify} messages.
             * @param message JoinLogEntry message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.JoinLogEntry.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified JoinLogEntry message, length delimited. Does not implicitly {@link onrp.cloud.JoinLogEntry.verify|verify} messages.
             * @param message JoinLogEntry message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.JoinLogEntry.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a JoinLogEntry message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.JoinLogEntry & onrp.cloud.JoinLogEntry.$Shape} JoinLogEntry
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.JoinLogEntry & onrp.cloud.JoinLogEntry.$Shape;

            /**
             * Decodes a JoinLogEntry message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.JoinLogEntry & onrp.cloud.JoinLogEntry.$Shape} JoinLogEntry
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.JoinLogEntry & onrp.cloud.JoinLogEntry.$Shape;

            /**
             * Verifies a JoinLogEntry message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a JoinLogEntry message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns JoinLogEntry
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.JoinLogEntry;

            /**
             * Creates a plain object from a JoinLogEntry message. Also converts values to other types if specified.
             * @param message JoinLogEntry
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.JoinLogEntry, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this JoinLogEntry to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for JoinLogEntry
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace JoinLogEntry {

            /** Properties of a JoinLogEntry. */
            interface $Properties {

                /** JoinLogEntry seq */
                seq?: (number|null);

                /** JoinLogEntry t */
                t?: (number|null);

                /** JoinLogEntry event */
                event?: (onrp.cloud.JoinLogEntry.Event|null);

                /** JoinLogEntry eui64 */
                eui64?: (Uint8Array|null);

                /** JoinLogEntry detail */
                detail?: (number|null);

                /** JoinLogEntry reason */
                reason?: (string|null);

                /** JoinLogEntry how */
                how?: (onrp.cloud.JoinNode.How|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a JoinLogEntry. */
            type $Shape = onrp.cloud.JoinLogEntry.$Properties;

            /** Event enum. */
            enum Event {

                /** EVENT_UNSPECIFIED value */
                EVENT_UNSPECIFIED = 0,

                /** EVENT_ADMITTED value */
                EVENT_ADMITTED = 1,

                /** EVENT_REJOINED value */
                EVENT_REJOINED = 2,

                /** EVENT_PENDING value */
                EVENT_PENDING = 3,

                /** EVENT_REFUSED value */
                EVENT_REFUSED = 4,

                /** EVENT_EDHOC_FAILED value */
                EVENT_EDHOC_FAILED = 5,

                /** EVENT_REMOVED value */
                EVENT_REMOVED = 6,

                /** EVENT_WINDOW_OPEN value */
                EVENT_WINDOW_OPEN = 7,

                /** EVENT_WINDOW_CLOSED value */
                EVENT_WINDOW_CLOSED = 8
            }
        }

        /**
         * Properties of a NodeUpdateReport.
         * @deprecated Use onrp.cloud.NodeUpdateReport.$Properties instead.
         */
        interface INodeUpdateReport extends onrp.cloud.NodeUpdateReport.$Properties {
        }

        /** Represents a NodeUpdateReport. */
        class NodeUpdateReport {

            /**
             * Constructs a new NodeUpdateReport.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.NodeUpdateReport.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** NodeUpdateReport processId. */
            processId: number;

            /** NodeUpdateReport imageId. */
            imageId: number;

            /** NodeUpdateReport state. */
            state: onrp.cloud.NodeUpdateReport.State;

            /** NodeUpdateReport percent. */
            percent: number;

            /** NodeUpdateReport forThisNode. */
            forThisNode: boolean;

            /** NodeUpdateReport reason. */
            reason: onrp.cloud.NodeUpdateReport.Reason;

            /** NodeUpdateReport headerRead. */
            headerRead: boolean;

            /**
             * Creates a new NodeUpdateReport instance using the specified properties.
             * @param [properties] Properties to set
             * @returns NodeUpdateReport instance
             */
            static create(properties: onrp.cloud.NodeUpdateReport.$Shape): onrp.cloud.NodeUpdateReport & onrp.cloud.NodeUpdateReport.$Shape;
            static create(properties?: onrp.cloud.NodeUpdateReport.$Properties): onrp.cloud.NodeUpdateReport;

            /**
             * Encodes the specified NodeUpdateReport message. Does not implicitly {@link onrp.cloud.NodeUpdateReport.verify|verify} messages.
             * @param message NodeUpdateReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.NodeUpdateReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified NodeUpdateReport message, length delimited. Does not implicitly {@link onrp.cloud.NodeUpdateReport.verify|verify} messages.
             * @param message NodeUpdateReport message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.NodeUpdateReport.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a NodeUpdateReport message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.NodeUpdateReport & onrp.cloud.NodeUpdateReport.$Shape} NodeUpdateReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.NodeUpdateReport & onrp.cloud.NodeUpdateReport.$Shape;

            /**
             * Decodes a NodeUpdateReport message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.NodeUpdateReport & onrp.cloud.NodeUpdateReport.$Shape} NodeUpdateReport
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.NodeUpdateReport & onrp.cloud.NodeUpdateReport.$Shape;

            /**
             * Verifies a NodeUpdateReport message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a NodeUpdateReport message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns NodeUpdateReport
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.NodeUpdateReport;

            /**
             * Creates a plain object from a NodeUpdateReport message. Also converts values to other types if specified.
             * @param message NodeUpdateReport
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.NodeUpdateReport, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this NodeUpdateReport to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for NodeUpdateReport
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace NodeUpdateReport {

            /** Properties of a NodeUpdateReport. */
            interface $Properties {

                /** NodeUpdateReport processId */
                processId?: (number|null);

                /** NodeUpdateReport imageId */
                imageId?: (number|null);

                /** NodeUpdateReport state */
                state?: (onrp.cloud.NodeUpdateReport.State|null);

                /** NodeUpdateReport percent */
                percent?: (number|null);

                /** NodeUpdateReport forThisNode */
                forThisNode?: (boolean|null);

                /** NodeUpdateReport reason */
                reason?: (onrp.cloud.NodeUpdateReport.Reason|null);

                /** NodeUpdateReport headerRead */
                headerRead?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a NodeUpdateReport. */
            type $Shape = onrp.cloud.NodeUpdateReport.$Properties;

            /** State enum. */
            enum State {

                /** STATE_UNSPECIFIED value */
                STATE_UNSPECIFIED = 0,

                /** RECEIVING value */
                RECEIVING = 1,

                /** WAITING value */
                WAITING = 2,

                /** HAS_FILE value */
                HAS_FILE = 3,

                /** INSTALLING value */
                INSTALLING = 4,

                /** FAILED value */
                FAILED = 5,

                /** NOT_IN_IT value */
                NOT_IN_IT = 6
            }

            /** Reason enum. */
            enum Reason {

                /** REASON_UNSPECIFIED value */
                REASON_UNSPECIFIED = 0,

                /** NO_KEY value */
                NO_KEY = 1,

                /** WRONG_KEY value */
                WRONG_KEY = 2,

                /** BAD_IMAGE value */
                BAD_IMAGE = 3,

                /** NO_ROOM value */
                NO_ROOM = 4,

                /** FLASH_ERROR value */
                FLASH_ERROR = 5,

                /** NOT_STARTED value */
                NOT_STARTED = 6
            }
        }

        /**
         * Properties of a NetworkState.
         * @deprecated Use onrp.cloud.NetworkState.$Properties instead.
         */
        interface INetworkState extends onrp.cloud.NetworkState.$Properties {
        }

        /** Represents a NetworkState. */
        class NetworkState {

            /**
             * Constructs a new NetworkState.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.NetworkState.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** NetworkState networkId. */
            networkId: number;

            /** NetworkState sinkLongRdId. */
            sinkLongRdId: number;

            /** NetworkState keyIndex. */
            keyIndex: number;

            /** NetworkState macIntegrityKey. */
            macIntegrityKey: Uint8Array;

            /** NetworkState macCipherKey. */
            macCipherKey: Uint8Array;

            /** NetworkState otherIndex. */
            otherIndex: number;

            /** NetworkState otherIntegrityKey. */
            otherIntegrityKey: Uint8Array;

            /** NetworkState otherCipherKey. */
            otherCipherKey: Uint8Array;

            /** NetworkState phase. */
            phase: onrp.cloud.NetworkState.Phase;

            /** NetworkState phaseS. */
            phaseS: number;

            /** NetworkState reason. */
            reason: string;

            /** NetworkState joinKey. */
            joinKey: Uint8Array;

            /** NetworkState longRdFirst. */
            longRdFirst: number;

            /** NetworkState longRdLast. */
            longRdLast: number;

            /** NetworkState settingsVersion. */
            settingsVersion: number;

            /** NetworkState rekeyRequests. */
            rekeyRequests: number;

            /** NetworkState nodes. */
            nodes: number;

            /** NetworkState channel. */
            channel: number;

            /**
             * Creates a new NetworkState instance using the specified properties.
             * @param [properties] Properties to set
             * @returns NetworkState instance
             */
            static create(properties: onrp.cloud.NetworkState.$Shape): onrp.cloud.NetworkState & onrp.cloud.NetworkState.$Shape;
            static create(properties?: onrp.cloud.NetworkState.$Properties): onrp.cloud.NetworkState;

            /**
             * Encodes the specified NetworkState message. Does not implicitly {@link onrp.cloud.NetworkState.verify|verify} messages.
             * @param message NetworkState message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.NetworkState.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified NetworkState message, length delimited. Does not implicitly {@link onrp.cloud.NetworkState.verify|verify} messages.
             * @param message NetworkState message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.NetworkState.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a NetworkState message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.NetworkState & onrp.cloud.NetworkState.$Shape} NetworkState
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.NetworkState & onrp.cloud.NetworkState.$Shape;

            /**
             * Decodes a NetworkState message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.NetworkState & onrp.cloud.NetworkState.$Shape} NetworkState
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.NetworkState & onrp.cloud.NetworkState.$Shape;

            /**
             * Verifies a NetworkState message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a NetworkState message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns NetworkState
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.NetworkState;

            /**
             * Creates a plain object from a NetworkState message. Also converts values to other types if specified.
             * @param message NetworkState
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.NetworkState, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this NetworkState to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for NetworkState
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace NetworkState {

            /** Properties of a NetworkState. */
            interface $Properties {

                /** NetworkState networkId */
                networkId?: (number|null);

                /** NetworkState sinkLongRdId */
                sinkLongRdId?: (number|null);

                /** NetworkState keyIndex */
                keyIndex?: (number|null);

                /** NetworkState macIntegrityKey */
                macIntegrityKey?: (Uint8Array|null);

                /** NetworkState macCipherKey */
                macCipherKey?: (Uint8Array|null);

                /** NetworkState otherIndex */
                otherIndex?: (number|null);

                /** NetworkState otherIntegrityKey */
                otherIntegrityKey?: (Uint8Array|null);

                /** NetworkState otherCipherKey */
                otherCipherKey?: (Uint8Array|null);

                /** NetworkState phase */
                phase?: (onrp.cloud.NetworkState.Phase|null);

                /** NetworkState phaseS */
                phaseS?: (number|null);

                /** NetworkState reason */
                reason?: (string|null);

                /** NetworkState joinKey */
                joinKey?: (Uint8Array|null);

                /** NetworkState longRdFirst */
                longRdFirst?: (number|null);

                /** NetworkState longRdLast */
                longRdLast?: (number|null);

                /** NetworkState settingsVersion */
                settingsVersion?: (number|null);

                /** NetworkState rekeyRequests */
                rekeyRequests?: (number|null);

                /** NetworkState nodes */
                nodes?: (number|null);

                /** NetworkState channel */
                channel?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a NetworkState. */
            type $Shape = onrp.cloud.NetworkState.$Properties;

            /** Phase enum. */
            enum Phase {

                /** NONE value */
                NONE = 0,

                /** HANDING_OUT value */
                HANDING_OUT = 1,

                /** GRACE value */
                GRACE = 2
            }
        }

        /**
         * Properties of a DownlinkEnvelope.
         * @deprecated Use onrp.cloud.DownlinkEnvelope.$Properties instead.
         */
        interface IDownlinkEnvelope extends onrp.cloud.DownlinkEnvelope.$Properties {
        }

        /** Represents a DownlinkEnvelope. */
        class DownlinkEnvelope {

            /**
             * Constructs a new DownlinkEnvelope.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.DownlinkEnvelope.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DownlinkEnvelope ts. */
            ts?: (google.protobuf.Timestamp.$Properties|null);

            /** DownlinkEnvelope gatewayCode. */
            gatewayCode: string;

            /** DownlinkEnvelope deviceCommand. */
            deviceCommand?: (onrp.cloud.DeviceCommandFrame.$Properties|null);

            /** DownlinkEnvelope devicesRoster. */
            devicesRoster?: (onrp.cloud.DevicesRoster.$Properties|null);

            /** DownlinkEnvelope networkConfig. */
            networkConfig?: (onrp.cloud.NetworkConfig.$Properties|null);

            /** DownlinkEnvelope joinCommand. */
            joinCommand?: (onrp.cloud.JoinCommand.$Properties|null);

            /** DownlinkEnvelope diagCommand. */
            diagCommand?: (onrp.diag.DiagCommand.$Properties|null);

            /** DownlinkEnvelope updateControl. */
            updateControl?: (onrp.cloud.UpdateControl.$Properties|null);

            /** DownlinkEnvelope peerMessage. */
            peerMessage?: (onrp.peer.PeerMessage.$Properties|null);

            /** DownlinkEnvelope peerWord. */
            peerWord?: (onrp.peer.PeerWord.$Properties|null);

            /** DownlinkEnvelope payload. */
            payload?: ("deviceCommand"|"devicesRoster"|"networkConfig"|"joinCommand"|"diagCommand"|"updateControl"|"peerMessage"|"peerWord");

            /**
             * Creates a new DownlinkEnvelope instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DownlinkEnvelope instance
             */
            static create(properties: onrp.cloud.DownlinkEnvelope.$Shape): onrp.cloud.DownlinkEnvelope & onrp.cloud.DownlinkEnvelope.$Shape;
            static create(properties?: onrp.cloud.DownlinkEnvelope.$Properties): onrp.cloud.DownlinkEnvelope;

            /**
             * Encodes the specified DownlinkEnvelope message. Does not implicitly {@link onrp.cloud.DownlinkEnvelope.verify|verify} messages.
             * @param message DownlinkEnvelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.DownlinkEnvelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DownlinkEnvelope message, length delimited. Does not implicitly {@link onrp.cloud.DownlinkEnvelope.verify|verify} messages.
             * @param message DownlinkEnvelope message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.DownlinkEnvelope.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DownlinkEnvelope message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.DownlinkEnvelope & onrp.cloud.DownlinkEnvelope.$Shape} DownlinkEnvelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.DownlinkEnvelope & onrp.cloud.DownlinkEnvelope.$Shape;

            /**
             * Decodes a DownlinkEnvelope message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.DownlinkEnvelope & onrp.cloud.DownlinkEnvelope.$Shape} DownlinkEnvelope
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.DownlinkEnvelope & onrp.cloud.DownlinkEnvelope.$Shape;

            /**
             * Verifies a DownlinkEnvelope message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DownlinkEnvelope message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DownlinkEnvelope
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.DownlinkEnvelope;

            /**
             * Creates a plain object from a DownlinkEnvelope message. Also converts values to other types if specified.
             * @param message DownlinkEnvelope
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.DownlinkEnvelope, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DownlinkEnvelope to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DownlinkEnvelope
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DownlinkEnvelope {

            /** Properties of a DownlinkEnvelope. */
            interface $Properties {

                /** DownlinkEnvelope ts */
                ts?: (google.protobuf.Timestamp.$Properties|null);

                /** DownlinkEnvelope gatewayCode */
                gatewayCode?: (string|null);

                /** DownlinkEnvelope deviceCommand */
                deviceCommand?: (onrp.cloud.DeviceCommandFrame.$Properties|null);

                /** DownlinkEnvelope devicesRoster */
                devicesRoster?: (onrp.cloud.DevicesRoster.$Properties|null);

                /** DownlinkEnvelope networkConfig */
                networkConfig?: (onrp.cloud.NetworkConfig.$Properties|null);

                /** DownlinkEnvelope joinCommand */
                joinCommand?: (onrp.cloud.JoinCommand.$Properties|null);

                /** DownlinkEnvelope diagCommand */
                diagCommand?: (onrp.diag.DiagCommand.$Properties|null);

                /** DownlinkEnvelope updateControl */
                updateControl?: (onrp.cloud.UpdateControl.$Properties|null);

                /** DownlinkEnvelope peerMessage */
                peerMessage?: (onrp.peer.PeerMessage.$Properties|null);

                /** DownlinkEnvelope peerWord */
                peerWord?: (onrp.peer.PeerWord.$Properties|null);

                /** DownlinkEnvelope payload */
                payload?: ("deviceCommand"|"devicesRoster"|"networkConfig"|"joinCommand"|"diagCommand"|"updateControl"|"peerMessage"|"peerWord");

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Narrowed shape of a DownlinkEnvelope. */
            type $Shape = {
              ts?: google.protobuf.Timestamp.$Shape|null;
              gatewayCode?: string|null;
              deviceCommand?: onrp.cloud.DeviceCommandFrame.$Shape|null;
              devicesRoster?: onrp.cloud.DevicesRoster.$Shape|null;
              networkConfig?: onrp.cloud.NetworkConfig.$Shape|null;
              joinCommand?: onrp.cloud.JoinCommand.$Shape|null;
              diagCommand?: onrp.diag.DiagCommand.$Shape|null;
              updateControl?: onrp.cloud.UpdateControl.$Shape|null;
              peerMessage?: onrp.peer.PeerMessage.$Shape|null;
              peerWord?: onrp.peer.PeerWord.$Shape|null;
              $unknowns?: Uint8Array[];
            } & (
              ({ payload?: undefined; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "deviceCommand"; deviceCommand: onrp.cloud.DeviceCommandFrame.$Shape; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "devicesRoster"; deviceCommand?: null; devicesRoster: onrp.cloud.DevicesRoster.$Shape; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "networkConfig"; deviceCommand?: null; devicesRoster?: null; networkConfig: onrp.cloud.NetworkConfig.$Shape; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "joinCommand"; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand: onrp.cloud.JoinCommand.$Shape; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "diagCommand"; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand: onrp.diag.DiagCommand.$Shape; updateControl?: null; peerMessage?: null; peerWord?: null }|{ payload?: "updateControl"; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl: onrp.cloud.UpdateControl.$Shape; peerMessage?: null; peerWord?: null }|{ payload?: "peerMessage"; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage: onrp.peer.PeerMessage.$Shape; peerWord?: null }|{ payload?: "peerWord"; deviceCommand?: null; devicesRoster?: null; networkConfig?: null; joinCommand?: null; diagCommand?: null; updateControl?: null; peerMessage?: null; peerWord: onrp.peer.PeerWord.$Shape })
            );
        }

        /**
         * Properties of a NetworkConfig.
         * @deprecated Use onrp.cloud.NetworkConfig.$Properties instead.
         */
        interface INetworkConfig extends onrp.cloud.NetworkConfig.$Properties {
        }

        /** Represents a NetworkConfig. */
        class NetworkConfig {

            /**
             * Constructs a new NetworkConfig.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.NetworkConfig.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** NetworkConfig version. */
            version: number;

            /** NetworkConfig networkId. */
            networkId: number;

            /** NetworkConfig macIntegrityKey. */
            macIntegrityKey: Uint8Array;

            /** NetworkConfig macCipherKey. */
            macCipherKey: Uint8Array;

            /** NetworkConfig sinkLongRdId. */
            sinkLongRdId: number;

            /** NetworkConfig channel. */
            channel?: (number|null);

            /** NetworkConfig generatedAt. */
            generatedAt?: (google.protobuf.Timestamp.$Properties|null);

            /** NetworkConfig joinKey. */
            joinKey: Uint8Array;

            /** NetworkConfig longRdFirst. */
            longRdFirst: number;

            /** NetworkConfig longRdLast. */
            longRdLast: number;

            /** NetworkConfig reportIntervalS. */
            reportIntervalS: number;

            /** NetworkConfig keyIndex. */
            keyIndex: number;

            /** NetworkConfig otherKey. */
            otherKey?: (onrp.cloud.MacKeyPair.$Properties|null);

            /** NetworkConfig macConfig. */
            macConfig?: (onrp.cfg.MacConfig.$Properties|null);

            /** NetworkConfig role. */
            role: onrp.cloud.NetworkConfig.Role;

            /** NetworkConfig rekeyRequests. */
            rekeyRequests: number;

            /** NetworkConfig followers. */
            followers: number;

            /** NetworkConfig followersAway. */
            followersAway: number;

            /**
             * Creates a new NetworkConfig instance using the specified properties.
             * @param [properties] Properties to set
             * @returns NetworkConfig instance
             */
            static create(properties: onrp.cloud.NetworkConfig.$Shape): onrp.cloud.NetworkConfig & onrp.cloud.NetworkConfig.$Shape;
            static create(properties?: onrp.cloud.NetworkConfig.$Properties): onrp.cloud.NetworkConfig;

            /**
             * Encodes the specified NetworkConfig message. Does not implicitly {@link onrp.cloud.NetworkConfig.verify|verify} messages.
             * @param message NetworkConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.NetworkConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified NetworkConfig message, length delimited. Does not implicitly {@link onrp.cloud.NetworkConfig.verify|verify} messages.
             * @param message NetworkConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.NetworkConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a NetworkConfig message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.NetworkConfig & onrp.cloud.NetworkConfig.$Shape} NetworkConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.NetworkConfig & onrp.cloud.NetworkConfig.$Shape;

            /**
             * Decodes a NetworkConfig message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.NetworkConfig & onrp.cloud.NetworkConfig.$Shape} NetworkConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.NetworkConfig & onrp.cloud.NetworkConfig.$Shape;

            /**
             * Verifies a NetworkConfig message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a NetworkConfig message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns NetworkConfig
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.NetworkConfig;

            /**
             * Creates a plain object from a NetworkConfig message. Also converts values to other types if specified.
             * @param message NetworkConfig
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.NetworkConfig, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this NetworkConfig to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for NetworkConfig
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace NetworkConfig {

            /** Properties of a NetworkConfig. */
            interface $Properties {

                /** NetworkConfig version */
                version?: (number|null);

                /** NetworkConfig networkId */
                networkId?: (number|null);

                /** NetworkConfig macIntegrityKey */
                macIntegrityKey?: (Uint8Array|null);

                /** NetworkConfig macCipherKey */
                macCipherKey?: (Uint8Array|null);

                /** NetworkConfig sinkLongRdId */
                sinkLongRdId?: (number|null);

                /** NetworkConfig channel */
                channel?: (number|null);

                /** NetworkConfig generatedAt */
                generatedAt?: (google.protobuf.Timestamp.$Properties|null);

                /** NetworkConfig joinKey */
                joinKey?: (Uint8Array|null);

                /** NetworkConfig longRdFirst */
                longRdFirst?: (number|null);

                /** NetworkConfig longRdLast */
                longRdLast?: (number|null);

                /** NetworkConfig reportIntervalS */
                reportIntervalS?: (number|null);

                /** NetworkConfig keyIndex */
                keyIndex?: (number|null);

                /** NetworkConfig otherKey */
                otherKey?: (onrp.cloud.MacKeyPair.$Properties|null);

                /** NetworkConfig macConfig */
                macConfig?: (onrp.cfg.MacConfig.$Properties|null);

                /** NetworkConfig role */
                role?: (onrp.cloud.NetworkConfig.Role|null);

                /** NetworkConfig rekeyRequests */
                rekeyRequests?: (number|null);

                /** NetworkConfig followers */
                followers?: (number|null);

                /** NetworkConfig followersAway */
                followersAway?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a NetworkConfig. */
            type $Shape = onrp.cloud.NetworkConfig.$Properties;

            /** Role enum. */
            enum Role {

                /** OWNER value */
                OWNER = 0,

                /** FOLLOWER value */
                FOLLOWER = 1,

                /** RESTORE value */
                RESTORE = 2
            }
        }

        /**
         * Properties of a MacKeyPair.
         * @deprecated Use onrp.cloud.MacKeyPair.$Properties instead.
         */
        interface IMacKeyPair extends onrp.cloud.MacKeyPair.$Properties {
        }

        /** Represents a MacKeyPair. */
        class MacKeyPair {

            /**
             * Constructs a new MacKeyPair.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.MacKeyPair.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** MacKeyPair index. */
            index: number;

            /** MacKeyPair integrityKey. */
            integrityKey: Uint8Array;

            /** MacKeyPair cipherKey. */
            cipherKey: Uint8Array;

            /**
             * Creates a new MacKeyPair instance using the specified properties.
             * @param [properties] Properties to set
             * @returns MacKeyPair instance
             */
            static create(properties: onrp.cloud.MacKeyPair.$Shape): onrp.cloud.MacKeyPair & onrp.cloud.MacKeyPair.$Shape;
            static create(properties?: onrp.cloud.MacKeyPair.$Properties): onrp.cloud.MacKeyPair;

            /**
             * Encodes the specified MacKeyPair message. Does not implicitly {@link onrp.cloud.MacKeyPair.verify|verify} messages.
             * @param message MacKeyPair message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.MacKeyPair.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified MacKeyPair message, length delimited. Does not implicitly {@link onrp.cloud.MacKeyPair.verify|verify} messages.
             * @param message MacKeyPair message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.MacKeyPair.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a MacKeyPair message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.MacKeyPair & onrp.cloud.MacKeyPair.$Shape} MacKeyPair
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.MacKeyPair & onrp.cloud.MacKeyPair.$Shape;

            /**
             * Decodes a MacKeyPair message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.MacKeyPair & onrp.cloud.MacKeyPair.$Shape} MacKeyPair
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.MacKeyPair & onrp.cloud.MacKeyPair.$Shape;

            /**
             * Verifies a MacKeyPair message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a MacKeyPair message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns MacKeyPair
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.MacKeyPair;

            /**
             * Creates a plain object from a MacKeyPair message. Also converts values to other types if specified.
             * @param message MacKeyPair
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.MacKeyPair, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this MacKeyPair to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for MacKeyPair
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace MacKeyPair {

            /** Properties of a MacKeyPair. */
            interface $Properties {

                /** MacKeyPair index */
                index?: (number|null);

                /** MacKeyPair integrityKey */
                integrityKey?: (Uint8Array|null);

                /** MacKeyPair cipherKey */
                cipherKey?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a MacKeyPair. */
            type $Shape = onrp.cloud.MacKeyPair.$Properties;
        }

        /**
         * Properties of a JoinCommand.
         * @deprecated Use onrp.cloud.JoinCommand.$Properties instead.
         */
        interface IJoinCommand extends onrp.cloud.JoinCommand.$Properties {
        }

        /** Represents a JoinCommand. */
        class JoinCommand {

            /**
             * Constructs a new JoinCommand.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.JoinCommand.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** JoinCommand openS. */
            openS: number;

            /** JoinCommand record. */
            record?: (onrp.cloud.NodeRecord.$Properties|null);

            /**
             * Creates a new JoinCommand instance using the specified properties.
             * @param [properties] Properties to set
             * @returns JoinCommand instance
             */
            static create(properties: onrp.cloud.JoinCommand.$Shape): onrp.cloud.JoinCommand & onrp.cloud.JoinCommand.$Shape;
            static create(properties?: onrp.cloud.JoinCommand.$Properties): onrp.cloud.JoinCommand;

            /**
             * Encodes the specified JoinCommand message. Does not implicitly {@link onrp.cloud.JoinCommand.verify|verify} messages.
             * @param message JoinCommand message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.JoinCommand.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified JoinCommand message, length delimited. Does not implicitly {@link onrp.cloud.JoinCommand.verify|verify} messages.
             * @param message JoinCommand message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.JoinCommand.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a JoinCommand message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.JoinCommand & onrp.cloud.JoinCommand.$Shape} JoinCommand
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.JoinCommand & onrp.cloud.JoinCommand.$Shape;

            /**
             * Decodes a JoinCommand message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.JoinCommand & onrp.cloud.JoinCommand.$Shape} JoinCommand
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.JoinCommand & onrp.cloud.JoinCommand.$Shape;

            /**
             * Verifies a JoinCommand message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a JoinCommand message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns JoinCommand
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.JoinCommand;

            /**
             * Creates a plain object from a JoinCommand message. Also converts values to other types if specified.
             * @param message JoinCommand
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.JoinCommand, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this JoinCommand to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for JoinCommand
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace JoinCommand {

            /** Properties of a JoinCommand. */
            interface $Properties {

                /** JoinCommand openS */
                openS?: (number|null);

                /** JoinCommand record */
                record?: (onrp.cloud.NodeRecord.$Properties|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a JoinCommand. */
            type $Shape = onrp.cloud.JoinCommand.$Properties;
        }

        /**
         * Properties of a NodeRecord.
         * @deprecated Use onrp.cloud.NodeRecord.$Properties instead.
         */
        interface INodeRecord extends onrp.cloud.NodeRecord.$Properties {
        }

        /** Represents a NodeRecord. */
        class NodeRecord {

            /**
             * Constructs a new NodeRecord.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.NodeRecord.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** NodeRecord eui64. */
            eui64: Uint8Array;

            /** NodeRecord joinRecord. */
            joinRecord: Uint8Array;

            /** NodeRecord publicKey. */
            publicKey: Uint8Array;

            /** NodeRecord longRdId. */
            longRdId: number;

            /** NodeRecord hwModel. */
            hwModel: number;

            /** NodeRecord none. */
            none: boolean;

            /**
             * Creates a new NodeRecord instance using the specified properties.
             * @param [properties] Properties to set
             * @returns NodeRecord instance
             */
            static create(properties: onrp.cloud.NodeRecord.$Shape): onrp.cloud.NodeRecord & onrp.cloud.NodeRecord.$Shape;
            static create(properties?: onrp.cloud.NodeRecord.$Properties): onrp.cloud.NodeRecord;

            /**
             * Encodes the specified NodeRecord message. Does not implicitly {@link onrp.cloud.NodeRecord.verify|verify} messages.
             * @param message NodeRecord message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.NodeRecord.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified NodeRecord message, length delimited. Does not implicitly {@link onrp.cloud.NodeRecord.verify|verify} messages.
             * @param message NodeRecord message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.NodeRecord.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a NodeRecord message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.NodeRecord & onrp.cloud.NodeRecord.$Shape} NodeRecord
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.NodeRecord & onrp.cloud.NodeRecord.$Shape;

            /**
             * Decodes a NodeRecord message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.NodeRecord & onrp.cloud.NodeRecord.$Shape} NodeRecord
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.NodeRecord & onrp.cloud.NodeRecord.$Shape;

            /**
             * Verifies a NodeRecord message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a NodeRecord message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns NodeRecord
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.NodeRecord;

            /**
             * Creates a plain object from a NodeRecord message. Also converts values to other types if specified.
             * @param message NodeRecord
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.NodeRecord, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this NodeRecord to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for NodeRecord
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace NodeRecord {

            /** Properties of a NodeRecord. */
            interface $Properties {

                /** NodeRecord eui64 */
                eui64?: (Uint8Array|null);

                /** NodeRecord joinRecord */
                joinRecord?: (Uint8Array|null);

                /** NodeRecord publicKey */
                publicKey?: (Uint8Array|null);

                /** NodeRecord longRdId */
                longRdId?: (number|null);

                /** NodeRecord hwModel */
                hwModel?: (number|null);

                /** NodeRecord none */
                none?: (boolean|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a NodeRecord. */
            type $Shape = onrp.cloud.NodeRecord.$Properties;
        }

        /**
         * Properties of a DeviceCommandFrame.
         * @deprecated Use onrp.cloud.DeviceCommandFrame.$Properties instead.
         */
        interface IDeviceCommandFrame extends onrp.cloud.DeviceCommandFrame.$Properties {
        }

        /** Represents a DeviceCommandFrame. */
        class DeviceCommandFrame {

            /**
             * Constructs a new DeviceCommandFrame.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.DeviceCommandFrame.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DeviceCommandFrame targetEui64. */
            targetEui64: Uint8Array;

            /** DeviceCommandFrame meshEnvelope. */
            meshEnvelope: Uint8Array;

            /** DeviceCommandFrame qos. */
            qos: number;

            /** DeviceCommandFrame appMessage. */
            appMessage: Uint8Array;

            /** DeviceCommandFrame ref. */
            ref: number;

            /**
             * Creates a new DeviceCommandFrame instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DeviceCommandFrame instance
             */
            static create(properties: onrp.cloud.DeviceCommandFrame.$Shape): onrp.cloud.DeviceCommandFrame & onrp.cloud.DeviceCommandFrame.$Shape;
            static create(properties?: onrp.cloud.DeviceCommandFrame.$Properties): onrp.cloud.DeviceCommandFrame;

            /**
             * Encodes the specified DeviceCommandFrame message. Does not implicitly {@link onrp.cloud.DeviceCommandFrame.verify|verify} messages.
             * @param message DeviceCommandFrame message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.DeviceCommandFrame.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DeviceCommandFrame message, length delimited. Does not implicitly {@link onrp.cloud.DeviceCommandFrame.verify|verify} messages.
             * @param message DeviceCommandFrame message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.DeviceCommandFrame.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DeviceCommandFrame message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.DeviceCommandFrame & onrp.cloud.DeviceCommandFrame.$Shape} DeviceCommandFrame
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.DeviceCommandFrame & onrp.cloud.DeviceCommandFrame.$Shape;

            /**
             * Decodes a DeviceCommandFrame message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.DeviceCommandFrame & onrp.cloud.DeviceCommandFrame.$Shape} DeviceCommandFrame
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.DeviceCommandFrame & onrp.cloud.DeviceCommandFrame.$Shape;

            /**
             * Verifies a DeviceCommandFrame message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DeviceCommandFrame message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DeviceCommandFrame
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.DeviceCommandFrame;

            /**
             * Creates a plain object from a DeviceCommandFrame message. Also converts values to other types if specified.
             * @param message DeviceCommandFrame
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.DeviceCommandFrame, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DeviceCommandFrame to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DeviceCommandFrame
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DeviceCommandFrame {

            /** Properties of a DeviceCommandFrame. */
            interface $Properties {

                /** DeviceCommandFrame targetEui64 */
                targetEui64?: (Uint8Array|null);

                /** DeviceCommandFrame meshEnvelope */
                meshEnvelope?: (Uint8Array|null);

                /** DeviceCommandFrame qos */
                qos?: (number|null);

                /** DeviceCommandFrame appMessage */
                appMessage?: (Uint8Array|null);

                /** DeviceCommandFrame ref */
                ref?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DeviceCommandFrame. */
            type $Shape = onrp.cloud.DeviceCommandFrame.$Properties;
        }

        /**
         * Properties of a DeviceRosterEntry.
         * @deprecated Use onrp.cloud.DeviceRosterEntry.$Properties instead.
         */
        interface IDeviceRosterEntry extends onrp.cloud.DeviceRosterEntry.$Properties {
        }

        /** Represents a DeviceRosterEntry. */
        class DeviceRosterEntry {

            /**
             * Constructs a new DeviceRosterEntry.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.DeviceRosterEntry.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DeviceRosterEntry eui64. */
            eui64: Uint8Array;

            /** DeviceRosterEntry serial. */
            serial: string;

            /** DeviceRosterEntry hwModel. */
            hwModel: number;

            /** DeviceRosterEntry longRdId. */
            longRdId: number;

            /** DeviceRosterEntry state. */
            state: onrp.cloud.DeviceRosterEntry.State;

            /** DeviceRosterEntry keyFp. */
            keyFp: Uint8Array;

            /**
             * Creates a new DeviceRosterEntry instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DeviceRosterEntry instance
             */
            static create(properties: onrp.cloud.DeviceRosterEntry.$Shape): onrp.cloud.DeviceRosterEntry & onrp.cloud.DeviceRosterEntry.$Shape;
            static create(properties?: onrp.cloud.DeviceRosterEntry.$Properties): onrp.cloud.DeviceRosterEntry;

            /**
             * Encodes the specified DeviceRosterEntry message. Does not implicitly {@link onrp.cloud.DeviceRosterEntry.verify|verify} messages.
             * @param message DeviceRosterEntry message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.DeviceRosterEntry.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DeviceRosterEntry message, length delimited. Does not implicitly {@link onrp.cloud.DeviceRosterEntry.verify|verify} messages.
             * @param message DeviceRosterEntry message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.DeviceRosterEntry.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DeviceRosterEntry message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.DeviceRosterEntry & onrp.cloud.DeviceRosterEntry.$Shape} DeviceRosterEntry
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.DeviceRosterEntry & onrp.cloud.DeviceRosterEntry.$Shape;

            /**
             * Decodes a DeviceRosterEntry message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.DeviceRosterEntry & onrp.cloud.DeviceRosterEntry.$Shape} DeviceRosterEntry
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.DeviceRosterEntry & onrp.cloud.DeviceRosterEntry.$Shape;

            /**
             * Verifies a DeviceRosterEntry message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DeviceRosterEntry message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DeviceRosterEntry
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.DeviceRosterEntry;

            /**
             * Creates a plain object from a DeviceRosterEntry message. Also converts values to other types if specified.
             * @param message DeviceRosterEntry
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.DeviceRosterEntry, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DeviceRosterEntry to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DeviceRosterEntry
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DeviceRosterEntry {

            /** Properties of a DeviceRosterEntry. */
            interface $Properties {

                /** DeviceRosterEntry eui64 */
                eui64?: (Uint8Array|null);

                /** DeviceRosterEntry serial */
                serial?: (string|null);

                /** DeviceRosterEntry hwModel */
                hwModel?: (number|null);

                /** DeviceRosterEntry longRdId */
                longRdId?: (number|null);

                /** DeviceRosterEntry state */
                state?: (onrp.cloud.DeviceRosterEntry.State|null);

                /** DeviceRosterEntry keyFp */
                keyFp?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DeviceRosterEntry. */
            type $Shape = onrp.cloud.DeviceRosterEntry.$Properties;

            /** State enum. */
            enum State {

                /** STATE_JOINED value */
                STATE_JOINED = 0,

                /** STATE_KNOWN value */
                STATE_KNOWN = 1,

                /** STATE_APPROVED value */
                STATE_APPROVED = 2,

                /** STATE_BLOCKED value */
                STATE_BLOCKED = 3
            }
        }

        /**
         * Properties of a DevicesRoster.
         * @deprecated Use onrp.cloud.DevicesRoster.$Properties instead.
         */
        interface IDevicesRoster extends onrp.cloud.DevicesRoster.$Properties {
        }

        /** Represents a DevicesRoster. */
        class DevicesRoster {

            /**
             * Constructs a new DevicesRoster.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.DevicesRoster.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** DevicesRoster networkUuid. */
            networkUuid: string;

            /** DevicesRoster devices. */
            devices: onrp.cloud.DeviceRosterEntry.$Properties[];

            /** DevicesRoster generatedAt. */
            generatedAt?: (google.protobuf.Timestamp.$Properties|null);

            /**
             * Creates a new DevicesRoster instance using the specified properties.
             * @param [properties] Properties to set
             * @returns DevicesRoster instance
             */
            static create(properties: onrp.cloud.DevicesRoster.$Shape): onrp.cloud.DevicesRoster & onrp.cloud.DevicesRoster.$Shape;
            static create(properties?: onrp.cloud.DevicesRoster.$Properties): onrp.cloud.DevicesRoster;

            /**
             * Encodes the specified DevicesRoster message. Does not implicitly {@link onrp.cloud.DevicesRoster.verify|verify} messages.
             * @param message DevicesRoster message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.DevicesRoster.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified DevicesRoster message, length delimited. Does not implicitly {@link onrp.cloud.DevicesRoster.verify|verify} messages.
             * @param message DevicesRoster message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.DevicesRoster.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a DevicesRoster message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.DevicesRoster & onrp.cloud.DevicesRoster.$Shape} DevicesRoster
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.DevicesRoster & onrp.cloud.DevicesRoster.$Shape;

            /**
             * Decodes a DevicesRoster message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.DevicesRoster & onrp.cloud.DevicesRoster.$Shape} DevicesRoster
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.DevicesRoster & onrp.cloud.DevicesRoster.$Shape;

            /**
             * Verifies a DevicesRoster message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a DevicesRoster message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns DevicesRoster
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.DevicesRoster;

            /**
             * Creates a plain object from a DevicesRoster message. Also converts values to other types if specified.
             * @param message DevicesRoster
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.DevicesRoster, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this DevicesRoster to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for DevicesRoster
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace DevicesRoster {

            /** Properties of a DevicesRoster. */
            interface $Properties {

                /** DevicesRoster networkUuid */
                networkUuid?: (string|null);

                /** DevicesRoster devices */
                devices?: (onrp.cloud.DeviceRosterEntry.$Properties[]|null);

                /** DevicesRoster generatedAt */
                generatedAt?: (google.protobuf.Timestamp.$Properties|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a DevicesRoster. */
            type $Shape = onrp.cloud.DevicesRoster.$Properties;
        }

        /**
         * Properties of an UpdateControl.
         * @deprecated Use onrp.cloud.UpdateControl.$Properties instead.
         */
        interface IUpdateControl extends onrp.cloud.UpdateControl.$Properties {
        }

        /** Represents an UpdateControl. */
        class UpdateControl {

            /**
             * Constructs a new UpdateControl.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.UpdateControl.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** UpdateControl processId. */
            processId: number;

            /** UpdateControl imageId. */
            imageId: number;

            /** UpdateControl length. */
            length: number;

            /** UpdateControl action. */
            action: number;

            /**
             * Creates a new UpdateControl instance using the specified properties.
             * @param [properties] Properties to set
             * @returns UpdateControl instance
             */
            static create(properties: onrp.cloud.UpdateControl.$Shape): onrp.cloud.UpdateControl & onrp.cloud.UpdateControl.$Shape;
            static create(properties?: onrp.cloud.UpdateControl.$Properties): onrp.cloud.UpdateControl;

            /**
             * Encodes the specified UpdateControl message. Does not implicitly {@link onrp.cloud.UpdateControl.verify|verify} messages.
             * @param message UpdateControl message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.UpdateControl.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified UpdateControl message, length delimited. Does not implicitly {@link onrp.cloud.UpdateControl.verify|verify} messages.
             * @param message UpdateControl message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.UpdateControl.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an UpdateControl message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.UpdateControl & onrp.cloud.UpdateControl.$Shape} UpdateControl
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.UpdateControl & onrp.cloud.UpdateControl.$Shape;

            /**
             * Decodes an UpdateControl message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.UpdateControl & onrp.cloud.UpdateControl.$Shape} UpdateControl
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.UpdateControl & onrp.cloud.UpdateControl.$Shape;

            /**
             * Verifies an UpdateControl message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an UpdateControl message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns UpdateControl
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.UpdateControl;

            /**
             * Creates a plain object from an UpdateControl message. Also converts values to other types if specified.
             * @param message UpdateControl
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.UpdateControl, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this UpdateControl to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for UpdateControl
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace UpdateControl {

            /** Properties of an UpdateControl. */
            interface $Properties {

                /** UpdateControl processId */
                processId?: (number|null);

                /** UpdateControl imageId */
                imageId?: (number|null);

                /** UpdateControl length */
                length?: (number|null);

                /** UpdateControl action */
                action?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an UpdateControl. */
            type $Shape = onrp.cloud.UpdateControl.$Properties;
        }

        /**
         * Properties of an EnrolRequest.
         * @deprecated Use onrp.cloud.EnrolRequest.$Properties instead.
         */
        interface IEnrolRequest extends onrp.cloud.EnrolRequest.$Properties {
        }

        /** Represents an EnrolRequest. */
        class EnrolRequest {

            /**
             * Constructs a new EnrolRequest.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.EnrolRequest.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** EnrolRequest serial. */
            serial: string;

            /** EnrolRequest claimToken. */
            claimToken: string;

            /** EnrolRequest csrDer. */
            csrDer: Uint8Array;

            /**
             * Creates a new EnrolRequest instance using the specified properties.
             * @param [properties] Properties to set
             * @returns EnrolRequest instance
             */
            static create(properties: onrp.cloud.EnrolRequest.$Shape): onrp.cloud.EnrolRequest & onrp.cloud.EnrolRequest.$Shape;
            static create(properties?: onrp.cloud.EnrolRequest.$Properties): onrp.cloud.EnrolRequest;

            /**
             * Encodes the specified EnrolRequest message. Does not implicitly {@link onrp.cloud.EnrolRequest.verify|verify} messages.
             * @param message EnrolRequest message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.EnrolRequest.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified EnrolRequest message, length delimited. Does not implicitly {@link onrp.cloud.EnrolRequest.verify|verify} messages.
             * @param message EnrolRequest message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.EnrolRequest.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an EnrolRequest message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.EnrolRequest & onrp.cloud.EnrolRequest.$Shape} EnrolRequest
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.EnrolRequest & onrp.cloud.EnrolRequest.$Shape;

            /**
             * Decodes an EnrolRequest message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.EnrolRequest & onrp.cloud.EnrolRequest.$Shape} EnrolRequest
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.EnrolRequest & onrp.cloud.EnrolRequest.$Shape;

            /**
             * Verifies an EnrolRequest message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an EnrolRequest message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns EnrolRequest
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.EnrolRequest;

            /**
             * Creates a plain object from an EnrolRequest message. Also converts values to other types if specified.
             * @param message EnrolRequest
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.EnrolRequest, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this EnrolRequest to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for EnrolRequest
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace EnrolRequest {

            /** Properties of an EnrolRequest. */
            interface $Properties {

                /** EnrolRequest serial */
                serial?: (string|null);

                /** EnrolRequest claimToken */
                claimToken?: (string|null);

                /** EnrolRequest csrDer */
                csrDer?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an EnrolRequest. */
            type $Shape = onrp.cloud.EnrolRequest.$Properties;
        }

        /**
         * Properties of an EnrolResponse.
         * @deprecated Use onrp.cloud.EnrolResponse.$Properties instead.
         */
        interface IEnrolResponse extends onrp.cloud.EnrolResponse.$Properties {
        }

        /** Represents an EnrolResponse. */
        class EnrolResponse {

            /**
             * Constructs a new EnrolResponse.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.EnrolResponse.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** EnrolResponse certDer. */
            certDer: Uint8Array;

            /** EnrolResponse chainCertsDer. */
            chainCertsDer: Uint8Array[];

            /** EnrolResponse brokerHost. */
            brokerHost: string;

            /** EnrolResponse brokerPort. */
            brokerPort: number;

            /** EnrolResponse validUntilUnix. */
            validUntilUnix: (number|Long);

            /**
             * Creates a new EnrolResponse instance using the specified properties.
             * @param [properties] Properties to set
             * @returns EnrolResponse instance
             */
            static create(properties: onrp.cloud.EnrolResponse.$Shape): onrp.cloud.EnrolResponse & onrp.cloud.EnrolResponse.$Shape;
            static create(properties?: onrp.cloud.EnrolResponse.$Properties): onrp.cloud.EnrolResponse;

            /**
             * Encodes the specified EnrolResponse message. Does not implicitly {@link onrp.cloud.EnrolResponse.verify|verify} messages.
             * @param message EnrolResponse message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.EnrolResponse.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified EnrolResponse message, length delimited. Does not implicitly {@link onrp.cloud.EnrolResponse.verify|verify} messages.
             * @param message EnrolResponse message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.EnrolResponse.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an EnrolResponse message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.EnrolResponse & onrp.cloud.EnrolResponse.$Shape} EnrolResponse
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.EnrolResponse & onrp.cloud.EnrolResponse.$Shape;

            /**
             * Decodes an EnrolResponse message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.EnrolResponse & onrp.cloud.EnrolResponse.$Shape} EnrolResponse
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.EnrolResponse & onrp.cloud.EnrolResponse.$Shape;

            /**
             * Verifies an EnrolResponse message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an EnrolResponse message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns EnrolResponse
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.EnrolResponse;

            /**
             * Creates a plain object from an EnrolResponse message. Also converts values to other types if specified.
             * @param message EnrolResponse
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.EnrolResponse, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this EnrolResponse to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for EnrolResponse
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace EnrolResponse {

            /** Properties of an EnrolResponse. */
            interface $Properties {

                /** EnrolResponse certDer */
                certDer?: (Uint8Array|null);

                /** EnrolResponse chainCertsDer */
                chainCertsDer?: (Uint8Array[]|null);

                /** EnrolResponse brokerHost */
                brokerHost?: (string|null);

                /** EnrolResponse brokerPort */
                brokerPort?: (number|null);

                /** EnrolResponse validUntilUnix */
                validUntilUnix?: (number|Long|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an EnrolResponse. */
            type $Shape = onrp.cloud.EnrolResponse.$Properties;
        }

        /**
         * Properties of a HelloRequest.
         * @deprecated Use onrp.cloud.HelloRequest.$Properties instead.
         */
        interface IHelloRequest extends onrp.cloud.HelloRequest.$Properties {
        }

        /** Represents a HelloRequest. */
        class HelloRequest {

            /**
             * Constructs a new HelloRequest.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.HelloRequest.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** HelloRequest csrDer. */
            csrDer: Uint8Array;

            /** HelloRequest hwModel. */
            hwModel: number;

            /** HelloRequest firmware. */
            firmware: string;

            /** HelloRequest pairingCode. */
            pairingCode: string;

            /** HelloRequest networkId. */
            networkId: number;

            /** HelloRequest networkNodes. */
            networkNodes: number;

            /** HelloRequest nonce. */
            nonce: Uint8Array;

            /**
             * Creates a new HelloRequest instance using the specified properties.
             * @param [properties] Properties to set
             * @returns HelloRequest instance
             */
            static create(properties: onrp.cloud.HelloRequest.$Shape): onrp.cloud.HelloRequest & onrp.cloud.HelloRequest.$Shape;
            static create(properties?: onrp.cloud.HelloRequest.$Properties): onrp.cloud.HelloRequest;

            /**
             * Encodes the specified HelloRequest message. Does not implicitly {@link onrp.cloud.HelloRequest.verify|verify} messages.
             * @param message HelloRequest message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.HelloRequest.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified HelloRequest message, length delimited. Does not implicitly {@link onrp.cloud.HelloRequest.verify|verify} messages.
             * @param message HelloRequest message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.HelloRequest.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a HelloRequest message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.HelloRequest & onrp.cloud.HelloRequest.$Shape} HelloRequest
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.HelloRequest & onrp.cloud.HelloRequest.$Shape;

            /**
             * Decodes a HelloRequest message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.HelloRequest & onrp.cloud.HelloRequest.$Shape} HelloRequest
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.HelloRequest & onrp.cloud.HelloRequest.$Shape;

            /**
             * Verifies a HelloRequest message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a HelloRequest message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns HelloRequest
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.HelloRequest;

            /**
             * Creates a plain object from a HelloRequest message. Also converts values to other types if specified.
             * @param message HelloRequest
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.HelloRequest, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this HelloRequest to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for HelloRequest
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace HelloRequest {

            /** Properties of a HelloRequest. */
            interface $Properties {

                /** HelloRequest csrDer */
                csrDer?: (Uint8Array|null);

                /** HelloRequest hwModel */
                hwModel?: (number|null);

                /** HelloRequest firmware */
                firmware?: (string|null);

                /** HelloRequest pairingCode */
                pairingCode?: (string|null);

                /** HelloRequest networkId */
                networkId?: (number|null);

                /** HelloRequest networkNodes */
                networkNodes?: (number|null);

                /** HelloRequest nonce */
                nonce?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a HelloRequest. */
            type $Shape = onrp.cloud.HelloRequest.$Properties;
        }

        /**
         * Properties of a HelloResponse.
         * @deprecated Use onrp.cloud.HelloResponse.$Properties instead.
         */
        interface IHelloResponse extends onrp.cloud.HelloResponse.$Properties {
        }

        /** Represents a HelloResponse. */
        class HelloResponse {

            /**
             * Constructs a new HelloResponse.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cloud.HelloResponse.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** HelloResponse state. */
            state: onrp.cloud.HelloResponse.State;

            /** HelloResponse gatewayCode. */
            gatewayCode: string;

            /** HelloResponse enrol. */
            enrol?: (onrp.cloud.EnrolResponse.$Properties|null);

            /** HelloResponse replacedProof. */
            replacedProof: Uint8Array;

            /**
             * Creates a new HelloResponse instance using the specified properties.
             * @param [properties] Properties to set
             * @returns HelloResponse instance
             */
            static create(properties: onrp.cloud.HelloResponse.$Shape): onrp.cloud.HelloResponse & onrp.cloud.HelloResponse.$Shape;
            static create(properties?: onrp.cloud.HelloResponse.$Properties): onrp.cloud.HelloResponse;

            /**
             * Encodes the specified HelloResponse message. Does not implicitly {@link onrp.cloud.HelloResponse.verify|verify} messages.
             * @param message HelloResponse message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cloud.HelloResponse.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified HelloResponse message, length delimited. Does not implicitly {@link onrp.cloud.HelloResponse.verify|verify} messages.
             * @param message HelloResponse message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cloud.HelloResponse.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a HelloResponse message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cloud.HelloResponse & onrp.cloud.HelloResponse.$Shape} HelloResponse
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cloud.HelloResponse & onrp.cloud.HelloResponse.$Shape;

            /**
             * Decodes a HelloResponse message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cloud.HelloResponse & onrp.cloud.HelloResponse.$Shape} HelloResponse
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cloud.HelloResponse & onrp.cloud.HelloResponse.$Shape;

            /**
             * Verifies a HelloResponse message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a HelloResponse message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns HelloResponse
             */
            static fromObject(object: { [k: string]: any }): onrp.cloud.HelloResponse;

            /**
             * Creates a plain object from a HelloResponse message. Also converts values to other types if specified.
             * @param message HelloResponse
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cloud.HelloResponse, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this HelloResponse to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for HelloResponse
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace HelloResponse {

            /** Properties of a HelloResponse. */
            interface $Properties {

                /** HelloResponse state */
                state?: (onrp.cloud.HelloResponse.State|null);

                /** HelloResponse gatewayCode */
                gatewayCode?: (string|null);

                /** HelloResponse enrol */
                enrol?: (onrp.cloud.EnrolResponse.$Properties|null);

                /** HelloResponse replacedProof */
                replacedProof?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a HelloResponse. */
            type $Shape = onrp.cloud.HelloResponse.$Properties;

            /** State enum. */
            enum State {

                /** PENDING value */
                PENDING = 0,

                /** ADDED value */
                ADDED = 1,

                /** REFUSED value */
                REFUSED = 2,

                /** REPLACED value */
                REPLACED = 3
            }
        }
    }

    /** Namespace settings. */
    namespace settings {

        /**
         * Properties of a Fixed.
         * @deprecated Use onrp.settings.Fixed.$Properties instead.
         */
        interface IFixed extends onrp.settings.Fixed.$Properties {
        }

        /** Represents a Fixed. */
        class Fixed {

            /**
             * Constructs a new Fixed.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.settings.Fixed.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Fixed mcs. */
            mcs: number;

            /** Fixed partLen. */
            partLen: number;

            /** Fixed door. */
            door: number;

            /** Fixed security. */
            security: number;

            /** Fixed rxMaxLen. */
            rxMaxLen: number;

            /** Fixed sduMax. */
            sduMax: number;

            /** Fixed txBufs. */
            txBufs: number;

            /** Fixed rxBufs. */
            rxBufs: number;

            /**
             * Creates a new Fixed instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Fixed instance
             */
            static create(properties: onrp.settings.Fixed.$Shape): onrp.settings.Fixed & onrp.settings.Fixed.$Shape;
            static create(properties?: onrp.settings.Fixed.$Properties): onrp.settings.Fixed;

            /**
             * Encodes the specified Fixed message. Does not implicitly {@link onrp.settings.Fixed.verify|verify} messages.
             * @param message Fixed message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.settings.Fixed.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Fixed message, length delimited. Does not implicitly {@link onrp.settings.Fixed.verify|verify} messages.
             * @param message Fixed message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.settings.Fixed.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Fixed message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.settings.Fixed & onrp.settings.Fixed.$Shape} Fixed
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.settings.Fixed & onrp.settings.Fixed.$Shape;

            /**
             * Decodes a Fixed message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.settings.Fixed & onrp.settings.Fixed.$Shape} Fixed
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.settings.Fixed & onrp.settings.Fixed.$Shape;

            /**
             * Verifies a Fixed message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Fixed message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Fixed
             */
            static fromObject(object: { [k: string]: any }): onrp.settings.Fixed;

            /**
             * Creates a plain object from a Fixed message. Also converts values to other types if specified.
             * @param message Fixed
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.settings.Fixed, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Fixed to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Fixed
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Fixed {

            /** Properties of a Fixed. */
            interface $Properties {

                /** Fixed mcs */
                mcs?: (number|null);

                /** Fixed partLen */
                partLen?: (number|null);

                /** Fixed door */
                door?: (number|null);

                /** Fixed security */
                security?: (number|null);

                /** Fixed rxMaxLen */
                rxMaxLen?: (number|null);

                /** Fixed sduMax */
                sduMax?: (number|null);

                /** Fixed txBufs */
                txBufs?: (number|null);

                /** Fixed rxBufs */
                rxBufs?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Fixed. */
            type $Shape = onrp.settings.Fixed.$Properties;
        }

        /**
         * Properties of an AppConfig.
         * @deprecated Use onrp.settings.AppConfig.$Properties instead.
         */
        interface IAppConfig extends onrp.settings.AppConfig.$Properties {
        }

        /** Represents an AppConfig. */
        class AppConfig {

            /**
             * Constructs a new AppConfig.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.settings.AppConfig.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** AppConfig reportIntervalS. */
            reportIntervalS?: (number|null);

            /** AppConfig diagIntervalS. */
            diagIntervalS?: (number|null);

            /**
             * Creates a new AppConfig instance using the specified properties.
             * @param [properties] Properties to set
             * @returns AppConfig instance
             */
            static create(properties: onrp.settings.AppConfig.$Shape): onrp.settings.AppConfig & onrp.settings.AppConfig.$Shape;
            static create(properties?: onrp.settings.AppConfig.$Properties): onrp.settings.AppConfig;

            /**
             * Encodes the specified AppConfig message. Does not implicitly {@link onrp.settings.AppConfig.verify|verify} messages.
             * @param message AppConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.settings.AppConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified AppConfig message, length delimited. Does not implicitly {@link onrp.settings.AppConfig.verify|verify} messages.
             * @param message AppConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.settings.AppConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an AppConfig message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.settings.AppConfig & onrp.settings.AppConfig.$Shape} AppConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.settings.AppConfig & onrp.settings.AppConfig.$Shape;

            /**
             * Decodes an AppConfig message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.settings.AppConfig & onrp.settings.AppConfig.$Shape} AppConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.settings.AppConfig & onrp.settings.AppConfig.$Shape;

            /**
             * Verifies an AppConfig message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an AppConfig message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns AppConfig
             */
            static fromObject(object: { [k: string]: any }): onrp.settings.AppConfig;

            /**
             * Creates a plain object from an AppConfig message. Also converts values to other types if specified.
             * @param message AppConfig
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.settings.AppConfig, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this AppConfig to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for AppConfig
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace AppConfig {

            /** Properties of an AppConfig. */
            interface $Properties {

                /** AppConfig reportIntervalS */
                reportIntervalS?: (number|null);

                /** AppConfig diagIntervalS */
                diagIntervalS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an AppConfig. */
            type $Shape = onrp.settings.AppConfig.$Properties;
        }

        /**
         * Properties of a Settings.
         * @deprecated Use onrp.settings.Settings.$Properties instead.
         */
        interface ISettings extends onrp.settings.Settings.$Properties {
        }

        /** Represents a Settings. */
        class Settings {

            /**
             * Constructs a new Settings.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.settings.Settings.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Settings confName. */
            confName: string;

            /** Settings fixed. */
            fixed?: (onrp.settings.Fixed.$Properties|null);

            /** Settings hostConfName. */
            hostConfName: string;

            /** Settings macInitial. */
            macInitial?: (onrp.cfg.MacConfig.$Properties|null);

            /** Settings macValue. */
            macValue?: (onrp.cfg.MacConfig.$Properties|null);

            /** Settings macMin. */
            macMin?: (onrp.cfg.MacConfig.$Properties|null);

            /** Settings macMax. */
            macMax?: (onrp.cfg.MacConfig.$Properties|null);

            /** Settings macCoded. */
            macCoded: onrp.cfg.Coded.$Properties[];

            /** Settings appInitial. */
            appInitial?: (onrp.settings.AppConfig.$Properties|null);

            /** Settings appValue. */
            appValue?: (onrp.settings.AppConfig.$Properties|null);

            /** Settings appMin. */
            appMin?: (onrp.settings.AppConfig.$Properties|null);

            /** Settings appMax. */
            appMax?: (onrp.settings.AppConfig.$Properties|null);

            /** Settings nodeMacConfigMax. */
            nodeMacConfigMax: number;

            /**
             * Creates a new Settings instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Settings instance
             */
            static create(properties: onrp.settings.Settings.$Shape): onrp.settings.Settings & onrp.settings.Settings.$Shape;
            static create(properties?: onrp.settings.Settings.$Properties): onrp.settings.Settings;

            /**
             * Encodes the specified Settings message. Does not implicitly {@link onrp.settings.Settings.verify|verify} messages.
             * @param message Settings message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.settings.Settings.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Settings message, length delimited. Does not implicitly {@link onrp.settings.Settings.verify|verify} messages.
             * @param message Settings message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.settings.Settings.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Settings message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.settings.Settings & onrp.settings.Settings.$Shape} Settings
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.settings.Settings & onrp.settings.Settings.$Shape;

            /**
             * Decodes a Settings message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.settings.Settings & onrp.settings.Settings.$Shape} Settings
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.settings.Settings & onrp.settings.Settings.$Shape;

            /**
             * Verifies a Settings message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Settings message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Settings
             */
            static fromObject(object: { [k: string]: any }): onrp.settings.Settings;

            /**
             * Creates a plain object from a Settings message. Also converts values to other types if specified.
             * @param message Settings
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.settings.Settings, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Settings to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Settings
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Settings {

            /** Properties of a Settings. */
            interface $Properties {

                /** Settings confName */
                confName?: (string|null);

                /** Settings fixed */
                fixed?: (onrp.settings.Fixed.$Properties|null);

                /** Settings hostConfName */
                hostConfName?: (string|null);

                /** Settings macInitial */
                macInitial?: (onrp.cfg.MacConfig.$Properties|null);

                /** Settings macValue */
                macValue?: (onrp.cfg.MacConfig.$Properties|null);

                /** Settings macMin */
                macMin?: (onrp.cfg.MacConfig.$Properties|null);

                /** Settings macMax */
                macMax?: (onrp.cfg.MacConfig.$Properties|null);

                /** Settings macCoded */
                macCoded?: (onrp.cfg.Coded.$Properties[]|null);

                /** Settings appInitial */
                appInitial?: (onrp.settings.AppConfig.$Properties|null);

                /** Settings appValue */
                appValue?: (onrp.settings.AppConfig.$Properties|null);

                /** Settings appMin */
                appMin?: (onrp.settings.AppConfig.$Properties|null);

                /** Settings appMax */
                appMax?: (onrp.settings.AppConfig.$Properties|null);

                /** Settings nodeMacConfigMax */
                nodeMacConfigMax?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Settings. */
            type $Shape = onrp.settings.Settings.$Properties;
        }
    }

    /** Namespace cfg. */
    namespace cfg {

        /** Cost enum. */
        enum Cost {

            /** COST_QUALITY value */
            COST_QUALITY = 0,

            /** COST_HOPS value */
            COST_HOPS = 1
        }

        /** AirtimeField enum. */
        enum AirtimeField {

            /** AIRTIME_NONE value */
            AIRTIME_NONE = 0,

            /** AIRTIME_REPETITION value */
            AIRTIME_REPETITION = 1,

            /** AIRTIME_LISTEN_EVERY value */
            AIRTIME_LISTEN_EVERY = 2,

            /** AIRTIME_ALWAYS_LISTEN value */
            AIRTIME_ALWAYS_LISTEN = 3
        }

        /**
         * Properties of a Beacon.
         * @deprecated Use onrp.cfg.Beacon.$Properties instead.
         */
        interface IBeacon extends onrp.cfg.Beacon.$Properties {
        }

        /** Represents a Beacon. */
        class Beacon {

            /**
             * Constructs a new Beacon.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Beacon.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Beacon clusterPeriodMs. */
            clusterPeriodMs?: (number|null);

            /** Beacon networkPeriodMs. */
            networkPeriodMs?: (number|null);

            /** Beacon countToTrigger. */
            countToTrigger?: (number|null);

            /** Beacon relQualityDb. */
            relQualityDb?: (number|null);

            /** Beacon minQualityDb. */
            minQualityDb?: (number|null);

            /** Beacon networkChannel. */
            networkChannel?: (number|null);

            /**
             * Creates a new Beacon instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Beacon instance
             */
            static create(properties: onrp.cfg.Beacon.$Shape): onrp.cfg.Beacon & onrp.cfg.Beacon.$Shape;
            static create(properties?: onrp.cfg.Beacon.$Properties): onrp.cfg.Beacon;

            /**
             * Encodes the specified Beacon message. Does not implicitly {@link onrp.cfg.Beacon.verify|verify} messages.
             * @param message Beacon message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Beacon.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Beacon message, length delimited. Does not implicitly {@link onrp.cfg.Beacon.verify|verify} messages.
             * @param message Beacon message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Beacon.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Beacon message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Beacon & onrp.cfg.Beacon.$Shape} Beacon
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Beacon & onrp.cfg.Beacon.$Shape;

            /**
             * Decodes a Beacon message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Beacon & onrp.cfg.Beacon.$Shape} Beacon
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Beacon & onrp.cfg.Beacon.$Shape;

            /**
             * Verifies a Beacon message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Beacon message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Beacon
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Beacon;

            /**
             * Creates a plain object from a Beacon message. Also converts values to other types if specified.
             * @param message Beacon
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Beacon, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Beacon to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Beacon
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Beacon {

            /** Properties of a Beacon. */
            interface $Properties {

                /** Beacon clusterPeriodMs */
                clusterPeriodMs?: (number|null);

                /** Beacon networkPeriodMs */
                networkPeriodMs?: (number|null);

                /** Beacon countToTrigger */
                countToTrigger?: (number|null);

                /** Beacon relQualityDb */
                relQualityDb?: (number|null);

                /** Beacon minQualityDb */
                minQualityDb?: (number|null);

                /** Beacon networkChannel */
                networkChannel?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Beacon. */
            type $Shape = onrp.cfg.Beacon.$Properties;
        }

        /**
         * Properties of a Rach.
         * @deprecated Use onrp.cfg.Rach.$Properties instead.
         */
        interface IRach extends onrp.cfg.Rach.$Properties {
        }

        /** Represents a Rach. */
        class Rach {

            /**
             * Constructs a new Rach.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Rach.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Rach everyFrames. */
            everyFrames?: (number|null);

            /** Rach cwMinSig. */
            cwMinSig?: (number|null);

            /** Rach cwMaxSig. */
            cwMaxSig?: (number|null);

            /**
             * Creates a new Rach instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Rach instance
             */
            static create(properties: onrp.cfg.Rach.$Shape): onrp.cfg.Rach & onrp.cfg.Rach.$Shape;
            static create(properties?: onrp.cfg.Rach.$Properties): onrp.cfg.Rach;

            /**
             * Encodes the specified Rach message. Does not implicitly {@link onrp.cfg.Rach.verify|verify} messages.
             * @param message Rach message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Rach.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Rach message, length delimited. Does not implicitly {@link onrp.cfg.Rach.verify|verify} messages.
             * @param message Rach message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Rach.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Rach message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Rach & onrp.cfg.Rach.$Shape} Rach
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Rach & onrp.cfg.Rach.$Shape;

            /**
             * Decodes a Rach message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Rach & onrp.cfg.Rach.$Shape} Rach
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Rach & onrp.cfg.Rach.$Shape;

            /**
             * Verifies a Rach message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Rach message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Rach
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Rach;

            /**
             * Creates a plain object from a Rach message. Also converts values to other types if specified.
             * @param message Rach
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Rach, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Rach to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Rach
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Rach {

            /** Properties of a Rach. */
            interface $Properties {

                /** Rach everyFrames */
                everyFrames?: (number|null);

                /** Rach cwMinSig */
                cwMinSig?: (number|null);

                /** Rach cwMaxSig */
                cwMaxSig?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Rach. */
            type $Shape = onrp.cfg.Rach.$Properties;
        }

        /**
         * Properties of an Assoc.
         * @deprecated Use onrp.cfg.Assoc.$Properties instead.
         */
        interface IAssoc extends onrp.cfg.Assoc.$Properties {
        }

        /** Represents an Assoc. */
        class Assoc {

            /**
             * Constructs a new Assoc.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Assoc.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Assoc maxChildren. */
            maxChildren?: (number|null);

            /** Assoc rejectTimeS. */
            rejectTimeS?: (number|null);

            /**
             * Creates a new Assoc instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Assoc instance
             */
            static create(properties: onrp.cfg.Assoc.$Shape): onrp.cfg.Assoc & onrp.cfg.Assoc.$Shape;
            static create(properties?: onrp.cfg.Assoc.$Properties): onrp.cfg.Assoc;

            /**
             * Encodes the specified Assoc message. Does not implicitly {@link onrp.cfg.Assoc.verify|verify} messages.
             * @param message Assoc message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Assoc.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Assoc message, length delimited. Does not implicitly {@link onrp.cfg.Assoc.verify|verify} messages.
             * @param message Assoc message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Assoc.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an Assoc message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Assoc & onrp.cfg.Assoc.$Shape} Assoc
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Assoc & onrp.cfg.Assoc.$Shape;

            /**
             * Decodes an Assoc message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Assoc & onrp.cfg.Assoc.$Shape} Assoc
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Assoc & onrp.cfg.Assoc.$Shape;

            /**
             * Verifies an Assoc message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an Assoc message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Assoc
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Assoc;

            /**
             * Creates a plain object from an Assoc message. Also converts values to other types if specified.
             * @param message Assoc
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Assoc, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Assoc to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Assoc
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Assoc {

            /** Properties of an Assoc. */
            interface $Properties {

                /** Assoc maxChildren */
                maxChildren?: (number|null);

                /** Assoc rejectTimeS */
                rejectTimeS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an Assoc. */
            type $Shape = onrp.cfg.Assoc.$Properties;
        }

        /**
         * Properties of a Mesh.
         * @deprecated Use onrp.cfg.Mesh.$Properties instead.
         */
        interface IMesh extends onrp.cfg.Mesh.$Properties {
        }

        /** Represents a Mesh. */
        class Mesh {

            /**
             * Constructs a new Mesh.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Mesh.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Mesh routersPerParent. */
            routersPerParent?: (number|null);

            /** Mesh routerMaxCost. */
            routerMaxCost?: (number|null);

            /** Mesh cost. */
            cost?: (onrp.cfg.Cost|null);

            /** Mesh routerIdleS. */
            routerIdleS?: (number|null);

            /** Mesh orphanHoldS. */
            orphanHoldS?: (number|null);

            /** Mesh searchPauseMaxS. */
            searchPauseMaxS?: (number|null);

            /** Mesh scanIntervalS. */
            scanIntervalS?: (number|null);

            /** Mesh moveGain. */
            moveGain?: (number|null);

            /** Mesh moveAfterS. */
            moveAfterS?: (number|null);

            /** Mesh sourceRouting. */
            sourceRouting?: (number|null);

            /** Mesh srValidityS. */
            srValidityS?: (number|null);

            /** Mesh channelLeadS. */
            channelLeadS?: (number|null);

            /**
             * Creates a new Mesh instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Mesh instance
             */
            static create(properties: onrp.cfg.Mesh.$Shape): onrp.cfg.Mesh & onrp.cfg.Mesh.$Shape;
            static create(properties?: onrp.cfg.Mesh.$Properties): onrp.cfg.Mesh;

            /**
             * Encodes the specified Mesh message. Does not implicitly {@link onrp.cfg.Mesh.verify|verify} messages.
             * @param message Mesh message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Mesh.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Mesh message, length delimited. Does not implicitly {@link onrp.cfg.Mesh.verify|verify} messages.
             * @param message Mesh message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Mesh.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Mesh message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Mesh & onrp.cfg.Mesh.$Shape} Mesh
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Mesh & onrp.cfg.Mesh.$Shape;

            /**
             * Decodes a Mesh message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Mesh & onrp.cfg.Mesh.$Shape} Mesh
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Mesh & onrp.cfg.Mesh.$Shape;

            /**
             * Verifies a Mesh message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Mesh message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Mesh
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Mesh;

            /**
             * Creates a plain object from a Mesh message. Also converts values to other types if specified.
             * @param message Mesh
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Mesh, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Mesh to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Mesh
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Mesh {

            /** Properties of a Mesh. */
            interface $Properties {

                /** Mesh routersPerParent */
                routersPerParent?: (number|null);

                /** Mesh routerMaxCost */
                routerMaxCost?: (number|null);

                /** Mesh cost */
                cost?: (onrp.cfg.Cost|null);

                /** Mesh routerIdleS */
                routerIdleS?: (number|null);

                /** Mesh orphanHoldS */
                orphanHoldS?: (number|null);

                /** Mesh searchPauseMaxS */
                searchPauseMaxS?: (number|null);

                /** Mesh scanIntervalS */
                scanIntervalS?: (number|null);

                /** Mesh moveGain */
                moveGain?: (number|null);

                /** Mesh moveAfterS */
                moveAfterS?: (number|null);

                /** Mesh sourceRouting */
                sourceRouting?: (number|null);

                /** Mesh srValidityS */
                srValidityS?: (number|null);

                /** Mesh channelLeadS */
                channelLeadS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Mesh. */
            type $Shape = onrp.cfg.Mesh.$Properties;
        }

        /**
         * Properties of a Join.
         * @deprecated Use onrp.cfg.Join.$Properties instead.
         */
        interface IJoin extends onrp.cfg.Join.$Properties {
        }

        /** Represents a Join. */
        class Join {

            /**
             * Constructs a new Join.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Join.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Join maxPledges. */
            maxPledges?: (number|null);

            /** Join pledgeTimeS. */
            pledgeTimeS?: (number|null);

            /** Join windowS. */
            windowS?: (number|null);

            /** Join sessionS. */
            sessionS?: (number|null);

            /** Join retryAfterS. */
            retryAfterS?: (number|null);

            /** Join replyS. */
            replyS?: (number|null);

            /** Join attempts. */
            attempts?: (number|null);

            /** Join searchS. */
            searchS?: (number|null);

            /**
             * Creates a new Join instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Join instance
             */
            static create(properties: onrp.cfg.Join.$Shape): onrp.cfg.Join & onrp.cfg.Join.$Shape;
            static create(properties?: onrp.cfg.Join.$Properties): onrp.cfg.Join;

            /**
             * Encodes the specified Join message. Does not implicitly {@link onrp.cfg.Join.verify|verify} messages.
             * @param message Join message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Join.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Join message, length delimited. Does not implicitly {@link onrp.cfg.Join.verify|verify} messages.
             * @param message Join message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Join.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Join message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Join & onrp.cfg.Join.$Shape} Join
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Join & onrp.cfg.Join.$Shape;

            /**
             * Decodes a Join message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Join & onrp.cfg.Join.$Shape} Join
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Join & onrp.cfg.Join.$Shape;

            /**
             * Verifies a Join message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Join message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Join
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Join;

            /**
             * Creates a plain object from a Join message. Also converts values to other types if specified.
             * @param message Join
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Join, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Join to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Join
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Join {

            /** Properties of a Join. */
            interface $Properties {

                /** Join maxPledges */
                maxPledges?: (number|null);

                /** Join pledgeTimeS */
                pledgeTimeS?: (number|null);

                /** Join windowS */
                windowS?: (number|null);

                /** Join sessionS */
                sessionS?: (number|null);

                /** Join retryAfterS */
                retryAfterS?: (number|null);

                /** Join replyS */
                replyS?: (number|null);

                /** Join attempts */
                attempts?: (number|null);

                /** Join searchS */
                searchS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Join. */
            type $Shape = onrp.cfg.Join.$Properties;
        }

        /**
         * Properties of a Rekey.
         * @deprecated Use onrp.cfg.Rekey.$Properties instead.
         */
        interface IRekey extends onrp.cfg.Rekey.$Properties {
        }

        /** Represents a Rekey. */
        class Rekey {

            /**
             * Constructs a new Rekey.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Rekey.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Rekey retryS. */
            retryS?: (number|null);

            /** Rekey switchS. */
            switchS?: (number|null);

            /** Rekey graceS. */
            graceS?: (number|null);

            /**
             * Creates a new Rekey instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Rekey instance
             */
            static create(properties: onrp.cfg.Rekey.$Shape): onrp.cfg.Rekey & onrp.cfg.Rekey.$Shape;
            static create(properties?: onrp.cfg.Rekey.$Properties): onrp.cfg.Rekey;

            /**
             * Encodes the specified Rekey message. Does not implicitly {@link onrp.cfg.Rekey.verify|verify} messages.
             * @param message Rekey message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Rekey.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Rekey message, length delimited. Does not implicitly {@link onrp.cfg.Rekey.verify|verify} messages.
             * @param message Rekey message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Rekey.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Rekey message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Rekey & onrp.cfg.Rekey.$Shape} Rekey
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Rekey & onrp.cfg.Rekey.$Shape;

            /**
             * Decodes a Rekey message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Rekey & onrp.cfg.Rekey.$Shape} Rekey
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Rekey & onrp.cfg.Rekey.$Shape;

            /**
             * Verifies a Rekey message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Rekey message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Rekey
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Rekey;

            /**
             * Creates a plain object from a Rekey message. Also converts values to other types if specified.
             * @param message Rekey
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Rekey, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Rekey to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Rekey
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Rekey {

            /** Properties of a Rekey. */
            interface $Properties {

                /** Rekey retryS */
                retryS?: (number|null);

                /** Rekey switchS */
                switchS?: (number|null);

                /** Rekey graceS */
                graceS?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Rekey. */
            type $Shape = onrp.cfg.Rekey.$Properties;
        }

        /**
         * Properties of a Keepalive.
         * @deprecated Use onrp.cfg.Keepalive.$Properties instead.
         */
        interface IKeepalive extends onrp.cfg.Keepalive.$Properties {
        }

        /** Represents a Keepalive. */
        class Keepalive {

            /**
             * Constructs a new Keepalive.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Keepalive.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Keepalive ulPeriodS. */
            ulPeriodS?: (number|null);

            /** Keepalive forgetAfter. */
            forgetAfter?: (number|null);

            /**
             * Creates a new Keepalive instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Keepalive instance
             */
            static create(properties: onrp.cfg.Keepalive.$Shape): onrp.cfg.Keepalive & onrp.cfg.Keepalive.$Shape;
            static create(properties?: onrp.cfg.Keepalive.$Properties): onrp.cfg.Keepalive;

            /**
             * Encodes the specified Keepalive message. Does not implicitly {@link onrp.cfg.Keepalive.verify|verify} messages.
             * @param message Keepalive message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Keepalive.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Keepalive message, length delimited. Does not implicitly {@link onrp.cfg.Keepalive.verify|verify} messages.
             * @param message Keepalive message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Keepalive.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Keepalive message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Keepalive & onrp.cfg.Keepalive.$Shape} Keepalive
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Keepalive & onrp.cfg.Keepalive.$Shape;

            /**
             * Decodes a Keepalive message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Keepalive & onrp.cfg.Keepalive.$Shape} Keepalive
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Keepalive & onrp.cfg.Keepalive.$Shape;

            /**
             * Verifies a Keepalive message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Keepalive message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Keepalive
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Keepalive;

            /**
             * Creates a plain object from a Keepalive message. Also converts values to other types if specified.
             * @param message Keepalive
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Keepalive, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Keepalive to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Keepalive
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Keepalive {

            /** Properties of a Keepalive. */
            interface $Properties {

                /** Keepalive ulPeriodS */
                ulPeriodS?: (number|null);

                /** Keepalive forgetAfter */
                forgetAfter?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Keepalive. */
            type $Shape = onrp.cfg.Keepalive.$Properties;
        }

        /**
         * Properties of a Radio.
         * @deprecated Use onrp.cfg.Radio.$Properties instead.
         */
        interface IRadio extends onrp.cfg.Radio.$Properties {
        }

        /** Represents a Radio. */
        class Radio {

            /**
             * Constructs a new Radio.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Radio.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Radio txPowerDbm. */
            txPowerDbm?: (number|null);

            /** Radio channel. */
            channel?: (number|null);

            /**
             * Creates a new Radio instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Radio instance
             */
            static create(properties: onrp.cfg.Radio.$Shape): onrp.cfg.Radio & onrp.cfg.Radio.$Shape;
            static create(properties?: onrp.cfg.Radio.$Properties): onrp.cfg.Radio;

            /**
             * Encodes the specified Radio message. Does not implicitly {@link onrp.cfg.Radio.verify|verify} messages.
             * @param message Radio message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Radio.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Radio message, length delimited. Does not implicitly {@link onrp.cfg.Radio.verify|verify} messages.
             * @param message Radio message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Radio.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Radio message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Radio & onrp.cfg.Radio.$Shape} Radio
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Radio & onrp.cfg.Radio.$Shape;

            /**
             * Decodes a Radio message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Radio & onrp.cfg.Radio.$Shape} Radio
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Radio & onrp.cfg.Radio.$Shape;

            /**
             * Verifies a Radio message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Radio message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Radio
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Radio;

            /**
             * Creates a plain object from a Radio message. Also converts values to other types if specified.
             * @param message Radio
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Radio, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Radio to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Radio
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Radio {

            /** Properties of a Radio. */
            interface $Properties {

                /** Radio txPowerDbm */
                txPowerDbm?: (number|null);

                /** Radio channel */
                channel?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Radio. */
            type $Shape = onrp.cfg.Radio.$Properties;
        }

        /**
         * Properties of a Harq.
         * @deprecated Use onrp.cfg.Harq.$Properties instead.
         */
        interface IHarq extends onrp.cfg.Harq.$Properties {
        }

        /** Represents a Harq. */
        class Harq {

            /**
             * Constructs a new Harq.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Harq.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Harq maxRetx. */
            maxRetx?: (number|null);

            /**
             * Creates a new Harq instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Harq instance
             */
            static create(properties: onrp.cfg.Harq.$Shape): onrp.cfg.Harq & onrp.cfg.Harq.$Shape;
            static create(properties?: onrp.cfg.Harq.$Properties): onrp.cfg.Harq;

            /**
             * Encodes the specified Harq message. Does not implicitly {@link onrp.cfg.Harq.verify|verify} messages.
             * @param message Harq message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Harq.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Harq message, length delimited. Does not implicitly {@link onrp.cfg.Harq.verify|verify} messages.
             * @param message Harq message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Harq.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Harq message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Harq & onrp.cfg.Harq.$Shape} Harq
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Harq & onrp.cfg.Harq.$Shape;

            /**
             * Decodes a Harq message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Harq & onrp.cfg.Harq.$Shape} Harq
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Harq & onrp.cfg.Harq.$Shape;

            /**
             * Verifies a Harq message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Harq message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Harq
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Harq;

            /**
             * Creates a plain object from a Harq message. Also converts values to other types if specified.
             * @param message Harq
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Harq, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Harq to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Harq
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Harq {

            /** Properties of a Harq. */
            interface $Properties {

                /** Harq maxRetx */
                maxRetx?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Harq. */
            type $Shape = onrp.cfg.Harq.$Properties;
        }

        /**
         * Properties of a T2.
         * @deprecated Use onrp.cfg.T2.$Properties instead.
         */
        interface IT2 extends onrp.cfg.T2.$Properties {
        }

        /** Represents a T2. */
        class T2 {

            /**
             * Constructs a new T2.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.T2.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** T2 guardUs. */
            guardUs?: (number|null);

            /** T2 fallbackAfter. */
            fallbackAfter?: (number|null);

            /**
             * Creates a new T2 instance using the specified properties.
             * @param [properties] Properties to set
             * @returns T2 instance
             */
            static create(properties: onrp.cfg.T2.$Shape): onrp.cfg.T2 & onrp.cfg.T2.$Shape;
            static create(properties?: onrp.cfg.T2.$Properties): onrp.cfg.T2;

            /**
             * Encodes the specified T2 message. Does not implicitly {@link onrp.cfg.T2.verify|verify} messages.
             * @param message T2 message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.T2.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified T2 message, length delimited. Does not implicitly {@link onrp.cfg.T2.verify|verify} messages.
             * @param message T2 message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.T2.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a T2 message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.T2 & onrp.cfg.T2.$Shape} T2
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.T2 & onrp.cfg.T2.$Shape;

            /**
             * Decodes a T2 message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.T2 & onrp.cfg.T2.$Shape} T2
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.T2 & onrp.cfg.T2.$Shape;

            /**
             * Verifies a T2 message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a T2 message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns T2
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.T2;

            /**
             * Creates a plain object from a T2 message. Also converts values to other types if specified.
             * @param message T2
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.T2, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this T2 to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for T2
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace T2 {

            /** Properties of a T2. */
            interface $Properties {

                /** T2 guardUs */
                guardUs?: (number|null);

                /** T2 fallbackAfter */
                fallbackAfter?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a T2. */
            type $Shape = onrp.cfg.T2.$Properties;
        }

        /**
         * Properties of a Loss.
         * @deprecated Use onrp.cfg.Loss.$Properties instead.
         */
        interface ILoss extends onrp.cfg.Loss.$Properties {
        }

        /** Represents a Loss. */
        class Loss {

            /**
             * Constructs a new Loss.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Loss.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Loss maxMissed. */
            maxMissed?: (number|null);

            /** Loss unansweredAfter. */
            unansweredAfter?: (number|null);

            /**
             * Creates a new Loss instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Loss instance
             */
            static create(properties: onrp.cfg.Loss.$Shape): onrp.cfg.Loss & onrp.cfg.Loss.$Shape;
            static create(properties?: onrp.cfg.Loss.$Properties): onrp.cfg.Loss;

            /**
             * Encodes the specified Loss message. Does not implicitly {@link onrp.cfg.Loss.verify|verify} messages.
             * @param message Loss message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Loss.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Loss message, length delimited. Does not implicitly {@link onrp.cfg.Loss.verify|verify} messages.
             * @param message Loss message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Loss.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Loss message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Loss & onrp.cfg.Loss.$Shape} Loss
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Loss & onrp.cfg.Loss.$Shape;

            /**
             * Decodes a Loss message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Loss & onrp.cfg.Loss.$Shape} Loss
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Loss & onrp.cfg.Loss.$Shape;

            /**
             * Verifies a Loss message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Loss message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Loss
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Loss;

            /**
             * Creates a plain object from a Loss message. Also converts values to other types if specified.
             * @param message Loss
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Loss, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Loss to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Loss
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Loss {

            /** Properties of a Loss. */
            interface $Properties {

                /** Loss maxMissed */
                maxMissed?: (number|null);

                /** Loss unansweredAfter */
                unansweredAfter?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Loss. */
            type $Shape = onrp.cfg.Loss.$Properties;
        }

        /**
         * Properties of an Airtime.
         * @deprecated Use onrp.cfg.Airtime.$Properties instead.
         */
        interface IAirtime extends onrp.cfg.Airtime.$Properties {
        }

        /** Represents an Airtime. */
        class Airtime {

            /**
             * Constructs a new Airtime.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Airtime.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Airtime profile. */
            profile: number;

            /** Airtime field. */
            field: onrp.cfg.AirtimeField;

            /** Airtime value. */
            value: number;

            /**
             * Creates a new Airtime instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Airtime instance
             */
            static create(properties: onrp.cfg.Airtime.$Shape): onrp.cfg.Airtime & onrp.cfg.Airtime.$Shape;
            static create(properties?: onrp.cfg.Airtime.$Properties): onrp.cfg.Airtime;

            /**
             * Encodes the specified Airtime message. Does not implicitly {@link onrp.cfg.Airtime.verify|verify} messages.
             * @param message Airtime message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Airtime.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Airtime message, length delimited. Does not implicitly {@link onrp.cfg.Airtime.verify|verify} messages.
             * @param message Airtime message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Airtime.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes an Airtime message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Airtime & onrp.cfg.Airtime.$Shape} Airtime
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Airtime & onrp.cfg.Airtime.$Shape;

            /**
             * Decodes an Airtime message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Airtime & onrp.cfg.Airtime.$Shape} Airtime
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Airtime & onrp.cfg.Airtime.$Shape;

            /**
             * Verifies an Airtime message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates an Airtime message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Airtime
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Airtime;

            /**
             * Creates a plain object from an Airtime message. Also converts values to other types if specified.
             * @param message Airtime
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Airtime, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Airtime to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Airtime
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Airtime {

            /** Properties of an Airtime. */
            interface $Properties {

                /** Airtime profile */
                profile?: (number|null);

                /** Airtime field */
                field?: (onrp.cfg.AirtimeField|null);

                /** Airtime value */
                value?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of an Airtime. */
            type $Shape = onrp.cfg.Airtime.$Properties;
        }

        /**
         * Properties of a Coded.
         * @deprecated Use onrp.cfg.Coded.$Properties instead.
         */
        interface ICoded extends onrp.cfg.Coded.$Properties {
        }

        /** Represents a Coded. */
        class Coded {

            /**
             * Constructs a new Coded.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.Coded.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Coded group. */
            group: number;

            /** Coded field. */
            field: number;

            /** Coded values. */
            values: number[];

            /**
             * Creates a new Coded instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Coded instance
             */
            static create(properties: onrp.cfg.Coded.$Shape): onrp.cfg.Coded & onrp.cfg.Coded.$Shape;
            static create(properties?: onrp.cfg.Coded.$Properties): onrp.cfg.Coded;

            /**
             * Encodes the specified Coded message. Does not implicitly {@link onrp.cfg.Coded.verify|verify} messages.
             * @param message Coded message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.Coded.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Coded message, length delimited. Does not implicitly {@link onrp.cfg.Coded.verify|verify} messages.
             * @param message Coded message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.Coded.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Coded message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.Coded & onrp.cfg.Coded.$Shape} Coded
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.Coded & onrp.cfg.Coded.$Shape;

            /**
             * Decodes a Coded message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.Coded & onrp.cfg.Coded.$Shape} Coded
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.Coded & onrp.cfg.Coded.$Shape;

            /**
             * Verifies a Coded message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Coded message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Coded
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.Coded;

            /**
             * Creates a plain object from a Coded message. Also converts values to other types if specified.
             * @param message Coded
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.Coded, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Coded to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Coded
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Coded {

            /** Properties of a Coded. */
            interface $Properties {

                /** Coded group */
                group?: (number|null);

                /** Coded field */
                field?: (number|null);

                /** Coded values */
                values?: (number[]|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Coded. */
            type $Shape = onrp.cfg.Coded.$Properties;
        }

        /**
         * Properties of a MacConfig.
         * @deprecated Use onrp.cfg.MacConfig.$Properties instead.
         */
        interface IMacConfig extends onrp.cfg.MacConfig.$Properties {
        }

        /** Represents a MacConfig. */
        class MacConfig {

            /**
             * Constructs a new MacConfig.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.cfg.MacConfig.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** MacConfig version. */
            version?: (number|null);

            /** MacConfig beacon. */
            beacon?: (onrp.cfg.Beacon.$Properties|null);

            /** MacConfig rach. */
            rach?: (onrp.cfg.Rach.$Properties|null);

            /** MacConfig assoc. */
            assoc?: (onrp.cfg.Assoc.$Properties|null);

            /** MacConfig mesh. */
            mesh?: (onrp.cfg.Mesh.$Properties|null);

            /** MacConfig join. */
            join?: (onrp.cfg.Join.$Properties|null);

            /** MacConfig rekey. */
            rekey?: (onrp.cfg.Rekey.$Properties|null);

            /** MacConfig keepalive. */
            keepalive?: (onrp.cfg.Keepalive.$Properties|null);

            /** MacConfig radio. */
            radio?: (onrp.cfg.Radio.$Properties|null);

            /** MacConfig harq. */
            harq?: (onrp.cfg.Harq.$Properties|null);

            /** MacConfig t2. */
            t2?: (onrp.cfg.T2.$Properties|null);

            /** MacConfig loss. */
            loss?: (onrp.cfg.Loss.$Properties|null);

            /** MacConfig airtime. */
            airtime: onrp.cfg.Airtime.$Properties[];

            /**
             * Creates a new MacConfig instance using the specified properties.
             * @param [properties] Properties to set
             * @returns MacConfig instance
             */
            static create(properties: onrp.cfg.MacConfig.$Shape): onrp.cfg.MacConfig & onrp.cfg.MacConfig.$Shape;
            static create(properties?: onrp.cfg.MacConfig.$Properties): onrp.cfg.MacConfig;

            /**
             * Encodes the specified MacConfig message. Does not implicitly {@link onrp.cfg.MacConfig.verify|verify} messages.
             * @param message MacConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.cfg.MacConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified MacConfig message, length delimited. Does not implicitly {@link onrp.cfg.MacConfig.verify|verify} messages.
             * @param message MacConfig message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.cfg.MacConfig.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a MacConfig message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.cfg.MacConfig & onrp.cfg.MacConfig.$Shape} MacConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.cfg.MacConfig & onrp.cfg.MacConfig.$Shape;

            /**
             * Decodes a MacConfig message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.cfg.MacConfig & onrp.cfg.MacConfig.$Shape} MacConfig
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.cfg.MacConfig & onrp.cfg.MacConfig.$Shape;

            /**
             * Verifies a MacConfig message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a MacConfig message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns MacConfig
             */
            static fromObject(object: { [k: string]: any }): onrp.cfg.MacConfig;

            /**
             * Creates a plain object from a MacConfig message. Also converts values to other types if specified.
             * @param message MacConfig
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.cfg.MacConfig, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this MacConfig to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for MacConfig
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace MacConfig {

            /** Properties of a MacConfig. */
            interface $Properties {

                /** MacConfig version */
                version?: (number|null);

                /** MacConfig beacon */
                beacon?: (onrp.cfg.Beacon.$Properties|null);

                /** MacConfig rach */
                rach?: (onrp.cfg.Rach.$Properties|null);

                /** MacConfig assoc */
                assoc?: (onrp.cfg.Assoc.$Properties|null);

                /** MacConfig mesh */
                mesh?: (onrp.cfg.Mesh.$Properties|null);

                /** MacConfig join */
                join?: (onrp.cfg.Join.$Properties|null);

                /** MacConfig rekey */
                rekey?: (onrp.cfg.Rekey.$Properties|null);

                /** MacConfig keepalive */
                keepalive?: (onrp.cfg.Keepalive.$Properties|null);

                /** MacConfig radio */
                radio?: (onrp.cfg.Radio.$Properties|null);

                /** MacConfig harq */
                harq?: (onrp.cfg.Harq.$Properties|null);

                /** MacConfig t2 */
                t2?: (onrp.cfg.T2.$Properties|null);

                /** MacConfig loss */
                loss?: (onrp.cfg.Loss.$Properties|null);

                /** MacConfig airtime */
                airtime?: (onrp.cfg.Airtime.$Properties[]|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a MacConfig. */
            type $Shape = onrp.cfg.MacConfig.$Properties;
        }
    }

    /** Namespace peer. */
    namespace peer {

        /**
         * Properties of a PeerMessage.
         * @deprecated Use onrp.peer.PeerMessage.$Properties instead.
         */
        interface IPeerMessage extends onrp.peer.PeerMessage.$Properties {
        }

        /** Represents a PeerMessage. */
        class PeerMessage {

            /**
             * Constructs a new PeerMessage.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.peer.PeerMessage.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** PeerMessage fromLongRdId. */
            fromLongRdId: number;

            /** PeerMessage toLongRdId. */
            toLongRdId: number;

            /** PeerMessage endpoint. */
            endpoint: number;

            /** PeerMessage qos. */
            qos: number;

            /** PeerMessage num. */
            num: number;

            /** PeerMessage hops. */
            hops: number;

            /** PeerMessage ageMs. */
            ageMs?: (number|null);

            /** PeerMessage lifeMs. */
            lifeMs: number;

            /** PeerMessage payload. */
            payload: Uint8Array;

            /**
             * Creates a new PeerMessage instance using the specified properties.
             * @param [properties] Properties to set
             * @returns PeerMessage instance
             */
            static create(properties: onrp.peer.PeerMessage.$Shape): onrp.peer.PeerMessage & onrp.peer.PeerMessage.$Shape;
            static create(properties?: onrp.peer.PeerMessage.$Properties): onrp.peer.PeerMessage;

            /**
             * Encodes the specified PeerMessage message. Does not implicitly {@link onrp.peer.PeerMessage.verify|verify} messages.
             * @param message PeerMessage message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.peer.PeerMessage.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified PeerMessage message, length delimited. Does not implicitly {@link onrp.peer.PeerMessage.verify|verify} messages.
             * @param message PeerMessage message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.peer.PeerMessage.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a PeerMessage message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.peer.PeerMessage & onrp.peer.PeerMessage.$Shape} PeerMessage
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.peer.PeerMessage & onrp.peer.PeerMessage.$Shape;

            /**
             * Decodes a PeerMessage message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.peer.PeerMessage & onrp.peer.PeerMessage.$Shape} PeerMessage
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.peer.PeerMessage & onrp.peer.PeerMessage.$Shape;

            /**
             * Verifies a PeerMessage message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a PeerMessage message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns PeerMessage
             */
            static fromObject(object: { [k: string]: any }): onrp.peer.PeerMessage;

            /**
             * Creates a plain object from a PeerMessage message. Also converts values to other types if specified.
             * @param message PeerMessage
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.peer.PeerMessage, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this PeerMessage to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for PeerMessage
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace PeerMessage {

            /** Properties of a PeerMessage. */
            interface $Properties {

                /** PeerMessage fromLongRdId */
                fromLongRdId?: (number|null);

                /** PeerMessage toLongRdId */
                toLongRdId?: (number|null);

                /** PeerMessage endpoint */
                endpoint?: (number|null);

                /** PeerMessage qos */
                qos?: (number|null);

                /** PeerMessage num */
                num?: (number|null);

                /** PeerMessage hops */
                hops?: (number|null);

                /** PeerMessage ageMs */
                ageMs?: (number|null);

                /** PeerMessage lifeMs */
                lifeMs?: (number|null);

                /** PeerMessage payload */
                payload?: (Uint8Array|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a PeerMessage. */
            type $Shape = onrp.peer.PeerMessage.$Properties;
        }

        /**
         * Properties of a PeerWord.
         * @deprecated Use onrp.peer.PeerWord.$Properties instead.
         */
        interface IPeerWord extends onrp.peer.PeerWord.$Properties {
        }

        /** Represents a PeerWord. */
        class PeerWord {

            /**
             * Constructs a new PeerWord.
             * @param [properties] Properties to set
             */
            constructor(properties?: onrp.peer.PeerWord.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** PeerWord toLongRdId. */
            toLongRdId: number;

            /** PeerWord num. */
            num: number;

            /** PeerWord delivered. */
            delivered: boolean;

            /** PeerWord lifeMs. */
            lifeMs: number;

            /**
             * Creates a new PeerWord instance using the specified properties.
             * @param [properties] Properties to set
             * @returns PeerWord instance
             */
            static create(properties: onrp.peer.PeerWord.$Shape): onrp.peer.PeerWord & onrp.peer.PeerWord.$Shape;
            static create(properties?: onrp.peer.PeerWord.$Properties): onrp.peer.PeerWord;

            /**
             * Encodes the specified PeerWord message. Does not implicitly {@link onrp.peer.PeerWord.verify|verify} messages.
             * @param message PeerWord message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: onrp.peer.PeerWord.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified PeerWord message, length delimited. Does not implicitly {@link onrp.peer.PeerWord.verify|verify} messages.
             * @param message PeerWord message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: onrp.peer.PeerWord.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a PeerWord message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {onrp.peer.PeerWord & onrp.peer.PeerWord.$Shape} PeerWord
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): onrp.peer.PeerWord & onrp.peer.PeerWord.$Shape;

            /**
             * Decodes a PeerWord message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {onrp.peer.PeerWord & onrp.peer.PeerWord.$Shape} PeerWord
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): onrp.peer.PeerWord & onrp.peer.PeerWord.$Shape;

            /**
             * Verifies a PeerWord message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a PeerWord message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns PeerWord
             */
            static fromObject(object: { [k: string]: any }): onrp.peer.PeerWord;

            /**
             * Creates a plain object from a PeerWord message. Also converts values to other types if specified.
             * @param message PeerWord
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: onrp.peer.PeerWord, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this PeerWord to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for PeerWord
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace PeerWord {

            /** Properties of a PeerWord. */
            interface $Properties {

                /** PeerWord toLongRdId */
                toLongRdId?: (number|null);

                /** PeerWord num */
                num?: (number|null);

                /** PeerWord delivered */
                delivered?: (boolean|null);

                /** PeerWord lifeMs */
                lifeMs?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a PeerWord. */
            type $Shape = onrp.peer.PeerWord.$Properties;
        }
    }
}

/** Namespace google. */
export namespace google {

    /** Namespace protobuf. */
    namespace protobuf {

        /**
         * Properties of a Timestamp.
         * @deprecated Use google.protobuf.Timestamp.$Properties instead.
         */
        interface ITimestamp extends google.protobuf.Timestamp.$Properties {
        }

        /** Represents a Timestamp. */
        class Timestamp {

            /**
             * Constructs a new Timestamp.
             * @param [properties] Properties to set
             */
            constructor(properties?: google.protobuf.Timestamp.$Properties);

            /** Unknown fields preserved while decoding when enabled */
            $unknowns?: Uint8Array[];

            /** Timestamp seconds. */
            seconds: (number|Long);

            /** Timestamp nanos. */
            nanos: number;

            /**
             * Creates a new Timestamp instance using the specified properties.
             * @param [properties] Properties to set
             * @returns Timestamp instance
             */
            static create(properties: google.protobuf.Timestamp.$Shape): google.protobuf.Timestamp & google.protobuf.Timestamp.$Shape;
            static create(properties?: google.protobuf.Timestamp.$Properties): google.protobuf.Timestamp;

            /**
             * Encodes the specified Timestamp message. Does not implicitly {@link google.protobuf.Timestamp.verify|verify} messages.
             * @param message Timestamp message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encode(message: google.protobuf.Timestamp.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Encodes the specified Timestamp message, length delimited. Does not implicitly {@link google.protobuf.Timestamp.verify|verify} messages.
             * @param message Timestamp message or plain object to encode
             * @param [writer] Writer to encode to
             * @returns Writer
             */
            static encodeDelimited(message: google.protobuf.Timestamp.$Properties, writer?: $protobuf.Writer): $protobuf.Writer;

            /**
             * Decodes a Timestamp message from the specified reader or buffer.
             * @param reader Reader or buffer to decode from
             * @param [length] Message length if known beforehand
             * @returns {google.protobuf.Timestamp & google.protobuf.Timestamp.$Shape} Timestamp
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decode(reader: ($protobuf.Reader|Uint8Array), length?: number): google.protobuf.Timestamp & google.protobuf.Timestamp.$Shape;

            /**
             * Decodes a Timestamp message from the specified reader or buffer, length delimited.
             * @param reader Reader or buffer to decode from
             * @returns {google.protobuf.Timestamp & google.protobuf.Timestamp.$Shape} Timestamp
             * @throws {Error} If the payload is not a reader or valid buffer
             * @throws {$protobuf.util.ProtocolError} If required fields are missing
             */
            static decodeDelimited(reader: ($protobuf.Reader|Uint8Array)): google.protobuf.Timestamp & google.protobuf.Timestamp.$Shape;

            /**
             * Verifies a Timestamp message.
             * @param message Plain object to verify
             * @returns `null` if valid, otherwise the reason why it is not
             */
            static verify(message: { [k: string]: any }): (string|null);

            /**
             * Creates a Timestamp message from a plain object. Also converts values to their respective internal types.
             * @param object Plain object
             * @returns Timestamp
             */
            static fromObject(object: { [k: string]: any }): google.protobuf.Timestamp;

            /**
             * Creates a plain object from a Timestamp message. Also converts values to other types if specified.
             * @param message Timestamp
             * @param [options] Conversion options
             * @returns Plain object
             */
            static toObject(message: google.protobuf.Timestamp, options?: $protobuf.IConversionOptions): { [k: string]: any };

            /**
             * Converts this Timestamp to JSON.
             * @returns JSON object
             */
            toJSON(): { [k: string]: any };

            /**
             * Gets the type url for Timestamp
             * @param [prefix] Custom type url prefix, defaults to `"type.googleapis.com"`
             * @returns The type url
             */
            static getTypeUrl(prefix?: string): string;
        }

        namespace Timestamp {

            /** Properties of a Timestamp. */
            interface $Properties {

                /** Timestamp seconds */
                seconds?: (number|Long|null);

                /** Timestamp nanos */
                nanos?: (number|null);

                /** Unknown fields preserved while decoding when enabled */
                $unknowns?: Uint8Array[];
            }

            /** Shape of a Timestamp. */
            type $Shape = google.protobuf.Timestamp.$Properties;
        }
    }
}
