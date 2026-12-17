// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

const P = {
  width: 18,
  height: 18,
  viewBox: '0 0 24 24',
  fill: 'none',
  stroke: 'currentColor',
  strokeWidth: 2,
  strokeLinecap: 'round',
  strokeLinejoin: 'round',
  'aria-hidden': true,
} as const;

export const IconHome = () => (
  <svg {...P} aria-hidden="true">
    <path d="M3 11l9-7 9 7" />
    <path d="M5 10v10h14V10" />
  </svg>
);
export const IconNode = () => (
  <svg {...P} aria-hidden="true">
    <rect x="6" y="3" width="12" height="18" rx="2" />
    <path d="M10 17h4" />
  </svg>
);
export const IconGateway = () => (
  <svg {...P} aria-hidden="true">
    <rect x="3" y="13" width="18" height="7" rx="2" />
    <path d="M7 13V9M12 13V5M17 13V9" />
  </svg>
);
export const IconNetwork = () => (
  <svg {...P} aria-hidden="true">
    <circle cx="12" cy="5" r="2" />
    <circle cx="5" cy="19" r="2" />
    <circle cx="19" cy="19" r="2" />
    <path d="M12 7v5M12 12l-6 5M12 12l6 5" />
  </svg>
);
export const IconProblem = () => (
  <svg {...P} aria-hidden="true">
    <path d="M12 3l10 18H2z" />
    <path d="M12 10v5M12 18v.5" />
  </svg>
);
export const IconUpdate = () => (
  <svg {...P} aria-hidden="true">
    <path d="M12 16V4M7 9l5-5 5 5" />
    <path d="M4 15v5h16v-5" />
  </svg>
);
export const IconDocs = () => (
  <svg {...P} aria-hidden="true">
    <path d="M4 4h10l6 6v10H4z" />
    <path d="M14 4v6h6" />
  </svg>
);
export const IconPlus = () => (
  <svg {...P} width={16} height={16} aria-hidden="true">
    <path d="M12 5v14M5 12h14" />
  </svg>
);
export const IconOut = () => (
  <svg {...P} aria-hidden="true">
    <path d="M15 4h4v16h-4M10 8l-4 4 4 4M6 12h10" />
  </svg>
);
