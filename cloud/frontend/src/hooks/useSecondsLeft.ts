// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useEffect, useState } from 'react';

/**
 * Whole seconds until `until`, counted down every second; 0 once it has
 * passed, or without one. Read from the clock at every render, so a tab
 * that slept shows the right value when it wakes.
 */
export function useSecondsLeft(until: Date | string | null | undefined): number {
  const end = until ? new Date(until).getTime() : null;
  const [, tick] = useState(0);
  useEffect(() => {
    if (end == null) return;
    const timer = setInterval(() => {
      tick((n) => n + 1);
      if (Date.now() >= end) clearInterval(timer);
    }, 1000);
    return () => clearInterval(timer);
  }, [end]);
  return end == null ? 0 : Math.max(0, Math.ceil((end - Date.now()) / 1000));
}
