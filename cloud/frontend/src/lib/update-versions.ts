// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device, FirmwareImage } from '@opennrplus/shared';

/** One file of a version and the nodes of its hardware model. */
export interface VersionFile {
  file: FirmwareImage;
  /** The nodes of the file's model in the network. */
  nodes: number;
  /** Those of them that do not run the version: the nodes it would update. */
  todo: number;
  /** A newer upload of the same version and model is used instead. */
  replaced: boolean;
}

/** A firmware version on the Updates page: its files and what an update with it does. */
export interface UpdateVersion {
  version: string;
  files: VersionFile[];
  /** Hardware models with nodes in the network, but without a file of this version. */
  missing: { hwModel: number; nodes: number }[];
  /** The files an update sends, in their order: one per model that has a node to update. */
  start: FirmwareImage[];
  /** The nodes the update would bring to this version. */
  todo: number;
}

type Node = Pick<Device, 'hwModel' | 'firmware'>;

/**
 * The uploaded files by version, newest upload first (the order of
 * `files`). One update takes one file per hardware model: of two uploads
 * of the same version and model the newer one is used.
 */
export function updateVersions(files: FirmwareImage[], devices: Node[]): UpdateVersion[] {
  const inNetwork = new Map<number, number>();
  for (const d of devices) {
    if (d.hwModel != null) inNetwork.set(d.hwModel, (inNetwork.get(d.hwModel) ?? 0) + 1);
  }
  const out: UpdateVersion[] = [];
  for (const file of files) {
    let v = out.find((x) => x.version === file.version);
    if (!v) {
      v = { version: file.version, files: [], missing: [], start: [], todo: 0 };
      out.push(v);
    }
    const of = devices.filter((d) => d.hwModel === file.hwModel);
    const todo = of.filter((d) => d.firmware !== file.version).length;
    const replaced = v.files.some((x) => x.file.hwModel === file.hwModel);
    v.files.push({ file, nodes: of.length, todo, replaced });
    if (!replaced && todo > 0) {
      v.start.push(file);
      v.todo += todo;
    }
  }
  for (const v of out) {
    for (const [hwModel, nodes] of inNetwork) {
      if (!v.files.some((x) => x.file.hwModel === hwModel)) v.missing.push({ hwModel, nodes });
    }
    v.missing.sort((a, b) => a.hwModel - b.hwModel);
  }
  return out;
}

/**
 * The other hardware models that have a file of `version` and whose nodes
 * all run it: at the end of an update for several models the page names
 * them beside the last one (the backend keeps only the current file).
 */
export function modelsOnVersion(
  files: Pick<FirmwareImage, 'hwModel' | 'version'>[],
  devices: Node[],
  version: string,
  except: number,
): { hwModel: number; nodes: number }[] {
  const out: { hwModel: number; nodes: number }[] = [];
  for (const f of files) {
    if (f.version !== version || f.hwModel === except) continue;
    if (out.some((x) => x.hwModel === f.hwModel)) continue;
    const of = devices.filter((d) => d.hwModel === f.hwModel);
    if (of.length > 0 && of.every((d) => d.firmware === version)) {
      out.push({ hwModel: f.hwModel, nodes: of.length });
    }
  }
  return out.sort((a, b) => a.hwModel - b.hwModel);
}
