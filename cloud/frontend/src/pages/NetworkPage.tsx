// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useTranslation } from 'react-i18next';
import { AirtimeCard } from '../components/network/AirtimeCard.js';
import { DiagnosticsCard } from '../components/network/DiagnosticsCard.js';
import { MacConfigCard } from '../components/network/MacConfigCard.js';
import { NetworkCard } from '../components/network/NetworkCard.js';
import { NetworkKeysCard } from '../components/network/NetworkKeysCard.js';
import { SettingsCard } from '../components/network/SettingsCard.js';
import { useNetwork, useNetworkSettings } from '../hooks/api/network.js';

function hex32(n: number): string {
  return `0x${n.toString(16).padStart(8, '0')}`;
}

/**
 * The network (plan 3.3, rule C2): its values, its MAC keys and their
 * rekey (5.5), what its gateways were built with (4.10b), the MAC
 * configuration. Every save is a new configuration version, to every
 * gateway at once.
 */
export function NetworkPage() {
  const { t } = useTranslation();
  const net = useNetwork();
  const settings = useNetworkSettings();

  return (
    <div className="content">
      <div className="page-header">
        <div>
          <h1>{t('network.title')}</h1>
          <div className="subtitle">
            {net.data
              ? t('network.subtitle', { id: hex32(net.data.networkId), version: net.data.version })
              : t('common.loading')}
          </div>
        </div>
      </div>
      {net.data && (
        <>
          <NetworkCard net={net.data} settings={settings.data} />
          <DiagnosticsCard />
          <NetworkKeysCard net={net.data} />
          <SettingsCard settings={settings.data} />
          <AirtimeCard net={net.data} settings={settings.data} />
          <MacConfigCard net={net.data} settings={settings.data} />
        </>
      )}
    </div>
  );
}
