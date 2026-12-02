// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// 16x16 viewBox, 1.5 stroke, inherits currentColor.

import type { ReactNode, SVGProps } from 'react';

type IconProps = Omit<SVGProps<SVGSVGElement>, 'children'> & {
  size?: number;
  children?: ReactNode;
};

const Icon = ({ children, size = 14, ...rest }: IconProps) => (
  <svg
    width={size}
    height={size}
    viewBox="0 0 16 16"
    fill="none"
    stroke="currentColor"
    strokeWidth="1.5"
    strokeLinecap="round"
    strokeLinejoin="round"
    aria-hidden="true"
    focusable="false"
    {...rest}
  >
    {children}
  </svg>
);

type Props = Omit<IconProps, 'children'>;

export const IconDevices = (p: Props) => (
  <Icon {...p}>
    <rect x="2" y="3" width="12" height="8" rx="1.5" />
    <path d="M6 13h4M8 11v2" />
  </Icon>
);
export const IconChip = (p: Props) => (
  <Icon {...p}>
    <rect x="4" y="4" width="8" height="8" rx="1" />
    <path d="M6 2v2M10 2v2M6 12v2M10 12v2M2 6h2M2 10h2M12 6h2M12 10h2" />
  </Icon>
);
export const IconMesh = (p: Props) => (
  <Icon {...p}>
    <circle cx="4" cy="4" r="1.5" />
    <circle cx="12" cy="4" r="1.5" />
    <circle cx="8" cy="12" r="1.5" />
    <path d="M5 4.5h6M5 5l2.3 5.5M11 5l-2.3 5.5" />
  </Icon>
);
export const IconLog = (p: Props) => (
  <Icon {...p}>
    <path d="M3 3h10M3 6h10M3 9h7M3 12h10" />
  </Icon>
);
export const IconSearch = (p: Props) => (
  <Icon {...p}>
    <circle cx="7" cy="7" r="4" />
    <path d="M10 10l3 3" />
  </Icon>
);
export const IconPlus = (p: Props) => (
  <Icon {...p}>
    <path d="M8 3v10M3 8h10" />
  </Icon>
);
export const IconTrash = (p: Props) => (
  <Icon {...p}>
    <path d="M3 4h10M6 4V3a1 1 0 0 1 1-1h2a1 1 0 0 1 1 1v1M5 4l1 9h4l1-9" />
  </Icon>
);
export const IconClose = (p: Props) => (
  <Icon {...p}>
    <path d="M3 3l10 10M13 3L3 13" />
  </Icon>
);
export const IconCopy = (p: Props) => (
  <Icon {...p}>
    <rect x="5" y="5" width="9" height="9" rx="1" />
    <path d="M3 11V3a1 1 0 0 1 1-1h7" />
  </Icon>
);
export const IconSettings = (p: Props) => (
  <Icon {...p}>
    <circle cx="8" cy="8" r="2" />
    <path d="M8 2v1.5M8 12.5V14M14 8h-1.5M3.5 8H2M12.2 3.8l-1 1M4.8 11.2l-1 1M12.2 12.2l-1-1M4.8 4.8l-1-1" />
  </Icon>
);
