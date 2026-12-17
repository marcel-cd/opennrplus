// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The bar on top: the examples, a scenario from a file or to one, the link
// that passes it on, and the steps back and forward.

import { type ChangeEvent, useId, useRef, useState } from 'react';
import { EXAMPLES } from '../scenario/examples';
import { packText } from '../scenario/share';
import { download, nameOf, readScenario } from './files';
import type { ScenarioState } from './useScenario';

// The logo's icon, beside the page (public/): a relative URL works under any path.
const ICON = 'favicon.svg';

export function Header({ s, onError }: { s: ScenarioState; onError: (msg: string) => void }) {
  const exId = useId();
  const file = useRef<HTMLInputElement>(null);
  const [link, setLink] = useState<{ url: string; copied: boolean } | null>(null);

  const pick = (e: ChangeEvent<HTMLSelectElement>) => {
    const ex = EXAMPLES.find((x) => x.id === e.target.value);
    if (!ex) return;
    if (s.dirty && !window.confirm('Open the example in place of your changes?')) return;
    s.load(ex.text, ex.id);
    setLink(null);
  };
  const open = async (e: ChangeEvent<HTMLInputElement>) => {
    const f = e.target.files?.[0];
    e.target.value = '';
    if (!f) return;
    try {
      s.load(await readScenario(f), nameOf(f.name));
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err));
    }
  };
  const share = async () => {
    const hash = await packText(s.text);
    window.history.replaceState(null, '', `#${hash}`);
    const url = window.location.href;
    let copied = false;
    try {
      await navigator.clipboard.writeText(url);
      copied = true;
    } catch {
      // No clipboard (an insecure page, or not allowed): the link is shown.
    }
    setLink({ url, copied });
  };
  const known = EXAMPLES.some((x) => x.id === s.name);

  return (
    <header className="top">
      <div className="brand">
        {/* On the website the page is /simulator/: one folder up is the site. */}
        <a className="home" href="../" title="OpenNR+: the website">
          <img src={ICON} alt="" width={30} height={30} />
          <span className="word">
            OpenNR<span className="plus">+</span>
          </span>
        </a>
        <span className="what">Simulator</span>
      </div>
      <div className="scenario-name" title="The scenario's name">
        {s.name}
        {s.dirty ? <span className="edited"> (edited)</span> : null}
      </div>
      <div className="top-actions">
        <label htmlFor={exId} className="inline-label">
          Example
        </label>
        <select id={exId} value={known ? s.name : ''} onChange={pick}>
          {known ? null : <option value="">Choose…</option>}
          {EXAMPLES.map((x) => (
            <option key={x.id} value={x.id}>
              {x.title}
            </option>
          ))}
        </select>
        <button type="button" onClick={() => file.current?.click()}>
          Open .sim
        </button>
        <input
          ref={file}
          type="file"
          accept=".sim,text/plain"
          className="hidden"
          onChange={open}
          tabIndex={-1}
          aria-hidden="true"
        />
        <button type="button" onClick={() => download(`${s.name}.sim`, s.text)}>
          Save .sim
        </button>
        <button type="button" onClick={share}>
          Copy link
        </button>
        <span className="sep" />
        <button type="button" onClick={s.undo} disabled={!s.canUndo} title="Undo (Ctrl+Z)">
          Undo
        </button>
        <button type="button" onClick={s.redo} disabled={!s.canRedo} title="Redo (Ctrl+Shift+Z)">
          Redo
        </button>
      </div>
      {link ? (
        <div className="link-box" role="status">
          <span>
            {link.copied
              ? 'Link copied. It holds the whole scenario:'
              : 'The link holds the whole scenario:'}
          </span>
          <input
            type="text"
            readOnly
            value={link.url}
            aria-label="Link to this scenario"
            onFocus={(e) => e.target.select()}
          />
          <button type="button" onClick={() => setLink(null)}>
            Close
          </button>
        </div>
      ) : null}
    </header>
  );
}
