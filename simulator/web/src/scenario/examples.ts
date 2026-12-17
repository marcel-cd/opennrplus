// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The examples: the engine's scenarios (simulator/engine/scenarios/),
// bundled at the build as they are, and an empty one to start from.

const files = import.meta.glob('../../../engine/scenarios/*.sim', {
  query: '?raw',
  import: 'default',
  eager: true,
}) as Record<string, string>;

export interface Example {
  id: string; // the file's name without .sim; `empty`
  title: string;
  text: string;
}

// In the order a newcomer reads them; a scenario added to the engine's
// folder comes after these, by its file name.
const TITLES: Record<string, string> = {
  line5: 'A line of five: five hops',
  hall30: 'A hall with 30 nodes',
  'router-dies': 'A router dies',
  warehouse: 'A warehouse: traffic, a fault, limits',
  fading: 'A workshop with fading',
};

/** A world, the gateway, ten minutes to form, half an hour measured. */
export const EMPTY = `# A network of my own: click the map to add nodes.
world 1 0 45
node gw 0 0 sink
start
run 600000
mark
run 1800000
report
`;

const fromFiles: Example[] = Object.entries(files).map(([path, text]) => {
  const id = path.replace(/^.*\//, '').replace(/\.sim$/, '');
  return { id, title: TITLES[id] ?? id, text };
});

const rank = (id: string) => {
  const r = Object.keys(TITLES).indexOf(id);
  return r < 0 ? 99 : r;
};

export const EXAMPLES: readonly Example[] = [
  ...fromFiles.sort((a, b) => rank(a.id) - rank(b.id) || a.id.localeCompare(b.id)),
  { id: 'empty', title: 'Empty: a gateway, nothing else', text: EMPTY },
];

export const exampleById = (id: string) => EXAMPLES.find((e) => e.id === id);
