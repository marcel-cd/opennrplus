#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""Nordic's modem firmware onto a gateway's radio over its console, without
a J-Link (`make radio-modem-update` in firmware/gateway/).

    modem_update.py <port> <mfw-nr+-phy_….zip> [--check]

The radio must run the gateway's firmware with the `modem_update` command
(its frames: radio/src/modules/modem/modem_update_shell.c). The package is
checked here first; --check: only that. The modem checks the package's
signature before it takes it; at the end the checksums that come with the
package are compared with the modem's flash. Needs pyserial (esptool's
Python has it).
"""

import argparse
import hashlib
import re
import struct
import sys
import time
import zipfile
import zlib

BAUD = 115200
TRIES = 3
BOOTED = r'PHY (up|DOWN), waiting for the host'  # the radio's last line of its start


class Failed(Exception):
    pass


def cbor(b, i):
    """One CBOR item at b[i:]: (value, next i). What the package uses only."""
    major, n = b[i] >> 5, b[i] & 31
    i += 1
    if n in (24, 25, 26):
        size = 1 << (n - 24)
        n = int.from_bytes(b[i:i + size], 'big')
        i += size
    elif n > 26:
        raise Failed('the package is not in the expected format')
    if major == 0:
        return n, i
    if major == 1:
        return -1 - n, i
    if major == 2:
        if i + n > len(b):
            raise Failed('the package is cut off')
        return b[i:i + n], i + n
    if major == 4:
        out = []
        for _ in range(n):
            v, i = cbor(b, i)
            out.append(v)
        return out, i
    if major == 5 and n == 0:
        return {}, i
    if major == 6:
        return cbor(b, i)
    raise Failed('the package is not in the expected format')


def package(path):
    """(manifest, [(address, data)], [(start, end, sha256)]) of Nordic's zip."""
    with zipfile.ZipFile(path) as z:
        names = [n for n in z.namelist() if re.fullmatch(r'mfw-nr\+-phy_nrf91x1_[\d.]+\.cbor', n)]
        if len(names) != 1:
            raise Failed(f'{path}: not a DECT NR+ PHY modem firmware for the nRF91x1')
        raw = z.read(names[0])
        text = z.read('firmware.update.image.digest.txt').decode()
    (_, _, payload, _), head = cbor(raw, 0)
    _, _, want, segs = cbor(payload, 0)[0]
    # A sequence of pairs in one array: address, length, address, length, …
    flat = cbor(segs, 0)[0]
    blob = raw[head:]
    if sum(flat[1::2]) != len(blob) or hashlib.sha256(blob).digest() != want:
        raise Failed(f'{path}: damaged (its checksum does not match)')
    parts, at = [], 0
    for addr, size in zip(flat[::2], flat[1::2]):
        parts.append((addr, blob[at:at + size]))
        at += size
    sums = [(int(a, 16), int(b, 16), bytes.fromhex(h)) for a, b, h in
            re.findall(r'Range: (0x[0-9A-Fa-f]+)--(0x[0-9A-Fa-f]+)\s+SHA256:\s+([0-9A-Fa-f]{64})', text)]
    if not sums:
        raise Failed(f'{path}: no checksums in it')
    return names[0][:-5], raw[:head], parts, sums


class Radio:
    def __init__(self, port):
        import serial
        self.s = serial.Serial(port, BAUD, timeout=0.2)
        self.seq = 0
        self.max = 0

    def line(self, pattern, wait):
        """The first line with `pattern`, within `wait` seconds; else None."""
        end, buf = time.monotonic() + wait, b''
        while time.monotonic() < end:
            buf += self.s.read(max(1, self.s.in_waiting))
            *lines, buf = buf.split(b'\n')
            for raw in lines:
                m = re.search(pattern, raw.decode('ascii', 'replace'))
                if m:
                    return m
        return None

    def start(self):
        self.s.reset_input_buffer()
        # A radio still in an update that was broken off restarts on Ctrl-C;
        # the shell ignores it.
        self.s.write(b'\x03')
        if self.line(r'restarting', 1):
            self.line(BOOTED, 60)
        self.s.write(b'\r')
        time.sleep(0.3)
        self.s.write(b'modem_update\r')
        m = self.line(r'#mu ready (\d+)|(command not found|does not (?:switch off|start).*)', 30)
        if not m or not m[1]:
            raise Failed((m[2].strip() if m else 'the radio does not answer')
                         + ' (it must run a gateway firmware with modem_update)')
        self.max = int(m[1])

    # A frame may come twice: the radio answers it again, without writing.
    def call(self, kind, addr=0, data=b'', wait=5):
        self.seq = (self.seq + 1) & 0xff
        f = struct.pack('<2scBIHH', b'MU', kind, self.seq, addr, len(data), 0) + data
        f += struct.pack('<I', zlib.crc32(f))
        for _ in range(TRIES):
            self.s.write(f)
            m = self.line(rf'#mu {self.seq} (-?\d+)(?: ([0-9a-f]+))?', wait)
            if m and int(m[1]) == 0:
                return bytes.fromhex(m[2] or '')
            if m and int(m[1]) != -EBADMSG:
                raise Failed(f'the modem refused step {kind.decode()} at 0x{addr:x} ({m[1]})')
            time.sleep(0.6)  # the radio drops half a frame
        raise Failed(f'no answer from the radio in step {kind.decode()} at 0x{addr:x}')


EBADMSG = 77  # Zephyr's (newlib and picolibc)


def pieces(data, size):
    return ((i, data[i:i + size]) for i in range(0, len(data), size))


def update(r, manifest, parts, sums):
    total, sent, t0 = sum(len(d) for _, d in parts[1:]), 0, time.monotonic()
    shown = -1
    for _, p in pieces(parts[0][1], r.max):
        r.call(b'B', data=p)
    r.call(b'A')
    print('The modem checks the signature …', flush=True)
    r.call(b'V', data=manifest, wait=100)
    print('Writing. Leave the cable in.', flush=True)
    for addr, data in parts[1:]:
        for i, p in pieces(data, r.max):
            r.call(b'F', addr + i, p, wait=15)
            sent += len(p)
            if 100 * sent // total != shown:
                shown = 100 * sent // total
                print(f'\r  {shown:3d} %  {time.monotonic() - t0:.0f} s', end='', flush=True)
    print()
    r.call(b'A', wait=60)
    for start, end, want in sums:
        got = r.call(b'D', start, struct.pack('<I', end), wait=60)
        # Of the flash as the modem reads it (the package's data is encrypted);
        # the modem gives the hash as 32-bit words.
        if want not in (got, b''.join(got[i:i + 4][::-1] for i in range(0, 32, 4))):
            raise Failed(f'the modem holds something else at 0x{start:x}: start again')
    print('Checksums match. Restarting the radio …', flush=True)
    r.call(b'R')
    m = r.line(BOOTED, 60)
    if not m or m[1] != 'up':
        raise Failed('written, but the radio did not come up with it: see its console')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('port')
    a.add_argument('zip')
    a.add_argument('--check', action='store_true', help='check the package only')
    o = a.parse_args()
    started = False
    try:
        name, manifest, parts, sums = package(o.zip)
        print(f'{name}: {sum(len(d) for _, d in parts) // 1024} KiB in {len(parts)} parts')
        if o.check:
            return 0
        r = Radio(o.port)
        r.start()
        started = True
        update(r, manifest, parts, sums)
        print(f'Done: the radio runs with {name}')
        return 0
    except (Failed, OSError, KeyboardInterrupt) as e:
        print(f'\nmodem update: {str(e) or "stopped"}', file=sys.stderr)
        if started:
            print('Start it again. Until it is complete the modem may be without firmware;\n'
                  'the radio still starts and takes the update.', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
