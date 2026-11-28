# Vendored third-party proto files

This tree is on the nanopb generator's `--proto-path` so files imported
by our schemas (in `proto/`) resolve without depending on a
system-wide `/usr/include/google/protobuf/` install.

## Contents

| File | Upstream | Reason |
|------|----------|--------|
| `google/protobuf/timestamp.proto` | https://github.com/protocolbuffers/protobuf/blob/main/src/google/protobuf/timestamp.proto | Required by `cloud-uplink_001.proto` (`UplinkEnvelope.ts`, `GatewayDeviceFrame.received_at`). Stable since proto3 launch (2016); refresh from upstream only if google adds new fields. |

Files here are byte-identical to their upstream source. Do not edit.
