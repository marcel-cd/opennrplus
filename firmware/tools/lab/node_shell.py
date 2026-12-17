# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

"""The node's shell over its serial port, for the lab tool.

Log lines interleave with command output, so every answer is found by a
pattern, not by position. Nothing secret passes here: the node keeps its
private key, the tool reads only the public key.
"""

import re
import time

import serial

ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


class ShellError(Exception):
    pass


class NodeShell:
    def __init__(self, port, baud=115200):
        self.ser = serial.Serial()
        self.ser.port, self.ser.baudrate, self.ser.timeout = port, baud, 0.1
        # The Thingy:91 X's USB bridge forwards only while DTR is set.
        self.ser.dtr = self.ser.rts = True
        self.buf = ""

    def __enter__(self):
        self.ser.open()
        self.ser.write(b"\r")
        self._read(0.5)
        self.buf = ""
        return self

    def __exit__(self, *exc):
        self.ser.close()

    def _read(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            chunk = self.ser.read(512)
            if chunk:
                self.buf += chunk.decode("utf-8", "replace")

    def command(self, line, patterns, timeout=5.0):
        """Send line; the first of `patterns` (compiled regexes) found in
        the output after it: (index, match). ShellError on timeout."""
        self.buf = ""
        self.ser.write(line.encode() + b"\r")
        end = time.monotonic() + timeout
        while True:
            text = ANSI.sub("", self.buf)
            for i, p in enumerate(patterns):
                m = p.search(text)
                if m:
                    return i, m
            if time.monotonic() >= end:
                raise ShellError(f"no answer to '{line}'; last output:\n{text[-400:]}")
            self._read(0.1)
