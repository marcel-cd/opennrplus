// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Fragment } from 'react';
import { useTranslation } from 'react-i18next';
import { signOut, useSession } from '../../lib/auth.js';
import { closeSocket } from '../../lib/socket.js';

interface TopbarProps {
  crumbs: string[];
}

function initials(name: string): string {
  return name
    .split(/\s+/)
    .map((p) => p[0])
    .filter(Boolean)
    .slice(0, 2)
    .join('')
    .toLowerCase();
}

export function Topbar({ crumbs }: TopbarProps) {
  const { t } = useTranslation();
  const session = useSession();
  const user = session.data?.user;

  const onSignOut = async () => {
    await signOut();
    closeSocket();
    // Full reload so no cached query of the old session survives.
    window.location.href = '/login';
  };

  return (
    <div className="topbar">
      <div className="breadcrumbs">
        {crumbs.map((c, i) => (
          // biome-ignore lint/suspicious/noArrayIndexKey: fixed-order trail whose labels can repeat
          <Fragment key={`${i}-${c}`}>
            {i > 0 && <span className="sep">/</span>}
            <span className={i === crumbs.length - 1 ? 'current' : ''}>{c}</span>
          </Fragment>
        ))}
      </div>
      <div className="spacer" />
      {user && (
        <div className="user-chip" title={user.email}>
          <div className="avatar">{initials(user.name || user.email)}</div>
          <span>{user.name.split(' ')[0]?.toLowerCase() || user.email}</span>
        </div>
      )}
      <button type="button" className="btn ghost sm" onClick={onSignOut}>
        {t('shell.signOut')}
      </button>
    </div>
  );
}
