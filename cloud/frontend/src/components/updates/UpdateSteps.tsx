// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

const STEPS = ['Download to the nodes', 'Install', 'Done'] as const;

/** The update's three steps, the current one marked (plan 7.1c). */
export function UpdateSteps({ step }: { step: 0 | 1 | 2 }) {
  return (
    <ol className="upd-steps" aria-label="Steps of the update">
      {STEPS.map((label, i) => {
        const state = i < step || step === 2 ? 'done' : i === step ? 'now' : 'next';
        return (
          <li key={label} className={state} aria-current={state === 'now' ? 'step' : undefined}>
            <span className="num">{state === 'done' ? '✓' : i + 1}</span>
            {label}
          </li>
        );
      })}
    </ol>
  );
}
