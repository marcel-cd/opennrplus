// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { FirmwareImage } from '@opennrplus/shared';
import { modelName } from '../../lib/update-text.js';
import { Card } from '../ui/Page.js';
import { StopInEffect } from './StopInEffect.js';

/**
 * A done update stays in effect (TS 103 874-4 5.2: the control element
 * stays in the network's configuration data): a node of its model that
 * joins later, or comes back, fetches the file from its parent and
 * installs it — the gateway and the routers do that without the cloud.
 * The next update replaces it; Stop ends it. Its file is needed until then.
 */
export function InEffect({ file }: { file: FirmwareImage }) {
  const model = modelName(file.hwModel);
  return (
    <Card title={`In effect: ${file.version}`} hint={model}>
      <p>
        The update is done and stays in effect: a node of this model that joins later, or comes back
        after it was off, gets {file.version} from its parent and installs it by itself. The next
        update replaces it.
      </p>
      <div className="form-row">
        <StopInEffect version={file.version} />
      </div>
    </Card>
  );
}
