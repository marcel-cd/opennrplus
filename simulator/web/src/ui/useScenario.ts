// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The scenario the page edits: its text (the one thing every part shows
// and changes), its name, what it was when loaded, and the steps back and
// forward. A link with #s=… opens its text.

import { useCallback, useEffect, useMemo, useState } from 'react';
import { exampleById } from '../scenario/examples';
import { read, type Scenario, write } from '../scenario/model';
import { unpackText } from '../scenario/share';

const FIRST = 'warehouse';
const HISTORY = 200;

interface Doc {
  serial: number; // counts the scenarios loaded: the map fits a new one
  text: string;
  name: string;
  loaded: string;
  past: string[];
  future: string[];
}

let serial = 0;
const fresh = (text: string, name: string): Doc => ({
  serial: ++serial,
  text,
  name,
  loaded: text,
  past: [],
  future: [],
});

function changed(d: Doc, text: string): Doc {
  if (text === d.text) return d;
  return { ...d, text, past: [...d.past.slice(-HISTORY), d.text], future: [] };
}

export function useScenario() {
  const [doc, setDoc] = useState<Doc>(() => {
    const ex = exampleById(FIRST) ?? exampleById('empty')!;
    return fresh(ex.text, ex.id);
  });
  const sc = useMemo(() => read(doc.text), [doc.text]);

  const edit = useCallback((f: (sc: Scenario) => Scenario) => {
    setDoc((d) => changed(d, write(f(read(d.text)))));
  }, []);
  const setText = useCallback((text: string) => setDoc((d) => changed(d, text)), []);
  const load = useCallback((text: string, name: string) => setDoc(fresh(text, name)), []);
  const undo = useCallback(() => {
    setDoc((d) => {
      const prev = d.past[d.past.length - 1];
      return prev === undefined
        ? d
        : { ...d, text: prev, past: d.past.slice(0, -1), future: [d.text, ...d.future] };
    });
  }, []);
  const redo = useCallback(() => {
    setDoc((d) => {
      const next = d.future[0];
      return next === undefined
        ? d
        : { ...d, text: next, past: [...d.past, d.text], future: d.future.slice(1) };
    });
  }, []);

  // A link's scenario, when the page was opened with one.
  useEffect(() => {
    let live = true;
    unpackText(window.location.hash).then((t) => {
      if (live && t !== null) setDoc(fresh(t, 'shared'));
    });
    return () => {
      live = false;
    };
  }, []);

  return {
    serial: doc.serial,
    text: doc.text,
    name: doc.name,
    sc,
    dirty: doc.text !== doc.loaded,
    canUndo: doc.past.length > 0,
    canRedo: doc.future.length > 0,
    edit,
    setText,
    load,
    undo,
    redo,
  };
}

export type ScenarioState = ReturnType<typeof useScenario>;
