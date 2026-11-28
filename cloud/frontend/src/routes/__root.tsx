// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createRootRoute, Outlet } from '@tanstack/react-router';
import { useTranslation } from 'react-i18next';

function PhoneNotice() {
  const { t } = useTranslation();
  return (
    <div className="phone-only-notice" aria-live="polite">
      <h1>{t('phoneNotice.title')}</h1>
      <p>{t('phoneNotice.body')}</p>
    </div>
  );
}

export const Route = createRootRoute({
  component: () => (
    <>
      <PhoneNotice />
      <Outlet />
    </>
  ),
});
