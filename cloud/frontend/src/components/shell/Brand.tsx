// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** The logo and the name, as the sidebar and the sign-in page show them. */
export function Brand() {
  return (
    <div className="brand">
      <img src="/favicon.svg" alt="" width={28} height={28} />
      <span className="wordmark">
        Open<b>NR</b>
        <i>+</i>
      </span>
      <span className="brand-part">Cloud</span>
    </div>
  );
}
