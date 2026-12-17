// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The settings: the settings file the firmware is built with (dev.conf,
// as it is) under every run, the `set` lines on top of it, and the battery
// the current estimate assumes.

import { useId, useState } from 'react';
import { addSetting, removeLine, setBattery, setSetting } from '../../scenario/edit-setup';
import { find } from '../../scenario/model';
import { battery, world } from '../../scenario/query';
import { SETTING_KEYS, SETTINGS_FILE, takenLines } from '../../scenario/settings';
import { Field, NumberInput, TextInput } from '../controls';
import type { ScenarioState } from '../useScenario';

const KEYS_ID = 'setting-keys';
const isKey = (k: string) => /^[a-z0-9_.]+$/.test(k);
const isValue = (v: string) => /^-?(0x[0-9a-fA-F]+|\d+)$/.test(v);

export function SettingsPanel({ s }: { s: ScenarioState }) {
  const sets = find(s.sc, 'set');
  const taken = takenLines(SETTINGS_FILE.text);
  const [key, setKey] = useState('');
  const [value, setValue] = useState('');
  const keyId = useId();
  const valueId = useId();
  const ok = isKey(key) && isValue(value);
  return (
    <div className="panel-body">
      <datalist id={KEYS_ID}>
        {SETTING_KEYS.map((k) => (
          <option key={k} value={k} />
        ))}
      </datalist>
      <h3>The settings file: {SETTINGS_FILE.name}</h3>
      <p className="hint">
        The development network’s, as the firmware is built with it. Every run starts with it; the
        simulator takes the network’s MCS, part length and door and the starting values of the
        runtime settings ({taken.length} lines).
      </p>
      {world(s.sc).k === 'reset' ? (
        <p className="note">
          The scenario begins with <code>reset</code>, which forgets the settings file (World has
          the switch to <code>world</code>).
        </p>
      ) : null}
      <details>
        <summary>The lines it takes</summary>
        <pre className="conf">{taken.join('\n')}</pre>
      </details>

      <h3>On top of it</h3>
      {sets.length === 0 ? (
        <p className="hint">
          No <code>set</code> line. A setting’s key is its name in lower case with dots:
          CONFIG_ONRP_CFG_KEEPALIVE_UL_PERIOD_S is keepalive.ul_period_s.
        </p>
      ) : (
        <ul className="sets">
          {sets.map(({ i, c }) => (
            <li key={i}>
              <TextInput
                id={`set-k-${i}`}
                label="Key"
                mono
                list={KEYS_ID}
                value={c.key}
                valid={isKey}
                onCommit={(k) => s.edit((sc) => setSetting(sc, i, k, c.value))}
              />
              <TextInput
                id={`set-v-${i}`}
                label={`Value of ${c.key}`}
                mono
                value={c.value}
                valid={isValue}
                onCommit={(v) => s.edit((sc) => setSetting(sc, i, c.key, v))}
              />
              <button
                type="button"
                className="icon"
                aria-label={`Remove ${c.key}`}
                onClick={() => s.edit((sc) => removeLine(sc, i))}
              >
                ×
              </button>
            </li>
          ))}
        </ul>
      )}
      <form
        className="add-row"
        onSubmit={(e) => {
          e.preventDefault();
          if (!ok) return;
          s.edit((sc) => addSetting(sc, key, value));
          setKey('');
          setValue('');
        }}
      >
        <label htmlFor={keyId} className="sr-only">
          Key
        </label>
        <input
          id={keyId}
          className="mono"
          type="text"
          list={KEYS_ID}
          placeholder="mesh.orphan_hold_s"
          value={key}
          spellCheck={false}
          onChange={(e) => setKey(e.target.value)}
        />
        <label htmlFor={valueId} className="sr-only">
          Value
        </label>
        <input
          id={valueId}
          className="mono narrow"
          type="text"
          placeholder="30"
          value={value}
          onChange={(e) => setValue(e.target.value)}
        />
        <button type="submit" disabled={!ok}>
          Set
        </button>
      </form>

      <h3>The current estimate</h3>
      <Field label="Battery (mAh)" hint="For the days a battery lasts; 0: none">
        {(id) => (
          <NumberInput
            id={id}
            value={battery(s.sc)}
            min={0}
            step={100}
            onCommit={(v) => s.edit((sc) => setBattery(sc, Math.round(v)))}
          />
        )}
      </Field>
    </div>
  );
}
