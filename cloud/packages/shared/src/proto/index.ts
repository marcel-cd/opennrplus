// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Stable re-export of the generated bindings. `generated/` is rebuilt by
// `pnpm --filter @opennrplus/shared codegen:proto` from the monorepo's proto/
// (mesh-messages, cloud-uplink, cloud-downlink, cloud-enrol, all *_001).
// The protobuf packages are `onrp.mesh` and `onrp.cloud`.
export { onrp } from './generated/uplinks.js';
