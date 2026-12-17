// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type QueryClient, useQueryClient } from '@tanstack/react-query';
import { useEffect, useRef } from 'react';
import { getSocket } from './socket.js';

interface CacheInvalidateMessage {
  queryKey: readonly unknown[];
}

/**
 * Subscribes to the Socket.IO `cache:invalidate` channel and refetches
 * every active query whose key starts with the broadcast key — for views
 * that get no row push (e.g. the pending joins). Invalidations within
 * 250 ms collapse into one refetch per query. Mounted once in the admin
 * layout.
 */
export function useRealtimeInvalidate(): void {
  const qc = useQueryClient();
  // Pending sets of query-key prefixes flushed after debounce.
  const pendingRef = useRef<Array<readonly unknown[]>>([]);
  const timerRef = useRef<ReturnType<typeof setTimeout> | null>(null);

  useEffect(() => {
    const socket = getSocket();

    function flush() {
      const batch = pendingRef.current;
      pendingRef.current = [];
      timerRef.current = null;
      // De-dupe identical prefix arrays (string-equal on JSON form). With
      // small batches this is fast enough — n is typically < 5.
      const seen = new Set<string>();
      for (const key of batch) {
        const sig = JSON.stringify(key);
        if (seen.has(sig)) continue;
        seen.add(sig);
        invalidateMatching(qc, key);
      }
    }

    function onInvalidate(msg: CacheInvalidateMessage) {
      if (!Array.isArray(msg?.queryKey)) return;
      pendingRef.current.push(msg.queryKey);
      if (timerRef.current == null) {
        timerRef.current = setTimeout(flush, 250);
      }
    }

    socket.on('cache:invalidate', onInvalidate);
    return () => {
      socket.off('cache:invalidate', onInvalidate);
      if (timerRef.current != null) {
        clearTimeout(timerRef.current);
        timerRef.current = null;
      }
    };
  }, [qc]);
}

function invalidateMatching(qc: QueryClient, prefix: readonly unknown[]): void {
  // Prefix match: `['devices']` also refreshes `['devices', id]`, so the
  // server can signal coarsely.
  qc.invalidateQueries({
    predicate: (query) => {
      const key = query.queryKey;
      if (!Array.isArray(key) || key.length < prefix.length) return false;
      for (let i = 0; i < prefix.length; i++) {
        if (key[i] !== prefix[i]) return false;
      }
      return true;
    },
  });
}
