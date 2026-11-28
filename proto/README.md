# proto

Protobuf schemas (nanopb) shared by the node firmware, the gateway and
the backend.

The `*_001` files (packages `onrp.mesh` / `onrp.cloud`) define the mesh
envelope and the cloud uplink / downlink / enrolment messages; the
gateway host and the cloud exchange the latter over MQTT (`tb/`
topics). The OpenNR+ demo messages get added here.

Rules: a shipped `*_001.proto` is append-only; a breaking change is a
new `*_002.proto` with its own `Envelope`.
