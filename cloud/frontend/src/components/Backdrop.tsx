// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type CSSProperties, type ReactNode, useEffect, useRef } from 'react';

// Open backdrops, innermost last: Escape only dismisses the top one.
const openBackdrops: object[] = [];

interface Props {
  onDismiss: () => void;
  className?: string;
  style?: CSSProperties;
  children: ReactNode;
}

/**
 * Modal backdrop: dismisses on a click outside the dialog (its children) or
 * on Escape. Escape is caught in the capture phase so editors underneath
 * that also bind Escape don't see it.
 */
export function Backdrop({ onDismiss, className, style, children }: Props) {
  const dismiss = useRef(onDismiss);
  dismiss.current = onDismiss;

  useEffect(() => {
    const self = {};
    openBackdrops.push(self);
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== 'Escape' || openBackdrops.at(-1) !== self) return;
      // An open combobox popup closes first (WAI-ARIA combobox pattern).
      if (
        e.target instanceof Element &&
        e.target.matches('[role="combobox"][aria-expanded="true"]')
      ) {
        return;
      }
      e.stopPropagation();
      dismiss.current();
    };
    window.addEventListener('keydown', onKey, true);
    return () => {
      openBackdrops.splice(openBackdrops.indexOf(self), 1);
      window.removeEventListener('keydown', onKey, true);
    };
  }, []);

  return (
    // biome-ignore lint/a11y/noStaticElementInteractions: outside-click is a pointer shortcut; keyboard users dismiss with Escape.
    <div
      className={className}
      style={style}
      role="presentation"
      onClick={(e) => {
        if (e.target === e.currentTarget) dismiss.current();
      }}
    >
      {children}
    </div>
  );
}
