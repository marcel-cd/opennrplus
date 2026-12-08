// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { ReactNode } from 'react';
import { useDevices } from '../../hooks/api/devices.js';
import { useGateways } from '../../hooks/api/gateways.js';
import { useNetworkSettings } from '../../hooks/api/network.js';
import { useProblems } from '../../hooks/useProblems.js';
import { signOut } from '../../lib/auth.js';
import { plural } from '../../lib/format.js';
import {
  IconDocs,
  IconGateway,
  IconHome,
  IconNetwork,
  IconNode,
  IconOut,
  IconProblem,
  IconUpdate,
} from '../ui/Icons.js';

// The repository's doc/ folder, if the build names it (plan 6.3a).
const DOCS_URL: string | undefined = import.meta.env.VITE_DOCS_URL;

function Item({
  to,
  icon,
  label,
  exact,
  count,
}: {
  to: string;
  icon: ReactNode;
  label: string;
  exact?: boolean;
  count?: number;
}) {
  return (
    <Link
      to={to}
      className="nav"
      activeOptions={{ exact: exact ?? false }}
      activeProps={{ className: 'nav cur', 'aria-current': 'page' }}
    >
      {icon}
      {label}
      {count ? <span className="count">{count}</span> : null}
    </Link>
  );
}

export function Sidebar() {
  const problems = useProblems();
  const gateways = useGateways().data?.length ?? 0;
  const nodes = useDevices().data?.length ?? 0;
  const conf = useNetworkSettings().data?.gateways[0]?.confName;
  return (
    <nav className="side" aria-label="Main">
      <div className="brand">
        <b>OpenNR+</b>
        <span>Cloud</span>
      </div>
      <Item to="/" exact icon={<IconHome />} label="Home" />
      <Item to="/nodes" icon={<IconNode />} label="Nodes" />
      <Item to="/gateways" icon={<IconGateway />} label="Gateways" />
      <Item to="/network" icon={<IconNetwork />} label="Network" />
      <Item to="/updates" icon={<IconUpdate />} label="Updates" />
      <Item to="/problems" icon={<IconProblem />} label="Problems" count={problems.length} />
      <div className="spacer" />
      {DOCS_URL && (
        <a className="nav" href={DOCS_URL} target="_blank" rel="noreferrer">
          <IconDocs />
          Docs
        </a>
      )}
      <button
        type="button"
        className="nav"
        style={{ background: 'none', border: 0, font: 'inherit', cursor: 'pointer' }}
        onClick={() => void signOut().then(() => window.location.assign('/login'))}
      >
        <IconOut />
        Sign out
      </button>
      <div className="foot">
        <span style={{ fontWeight: 600 }}>Network {conf ?? '—'}</span>
        <span className="hint">
          {plural(gateways, 'gateway')} · {plural(nodes, 'node')}
        </span>
      </div>
    </nav>
  );
}
