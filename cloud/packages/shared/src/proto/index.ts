// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Stable re-export of the generated bindings. `generated/` is rebuilt by
// `pnpm --filter @opennrplus/shared codegen:proto` from the monorepo's proto/
// (mesh-messages, cloud-uplink, cloud-downlink, cloud-enrol, all *_001, and
// what they import). The protobuf packages are `onrp.mesh`, `onrp.cloud` and
// the imported ones (`onrp.peer`, `onrp.diag`, …).
export { onrp } from './generated/uplinks.js';
