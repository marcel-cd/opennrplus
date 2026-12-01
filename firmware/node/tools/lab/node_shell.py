# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

"""The node's shell over its serial port, for the lab tool.

Log lines interleave with command output, so every answer is found by a
pattern, not by position. Secrets given to `redact()` never leave this
module in any text: the shell's echo is switched off while one is typed,
and any hex run of 6 or more digits that is part of one is replaced.
"""

import re
import time

import serial

HEX_RUN = re.compile(r"[0-9a-fA-F]{6,}")
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


class ShellError(Exception):
    pass


class NodeShell:
    def __init__(self, port, baud=115200):
        self.ser = serial.Serial()
        self.ser.port, self.ser.baudrate, self.ser.timeout = port, baud, 0.1
        # The Thingy:91 X's USB bridge forwards only while DTR is set.
        self.ser.dtr = self.ser.rts = True
        self.secrets = []
        self.buf = ""

    def __enter__(self):
        self.ser.open()
        self.ser.write(b"\r")
        self._read(0.5)
        self.buf = ""
        return self

    def __exit__(self, *exc):
        self.ser.close()

    def redact(self, text):
        text = ANSI.sub("", text)
        for run in set(HEX_RUN.findall(text)):
            if any(run.lower() in s for s in self.secrets):
                text = text.replace(run, "<secret>")
        return text

    def _read(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            chunk = self.ser.read(512)
            if chunk:
                self.buf += chunk.decode("utf-8", "replace")

    def send(self, line):
        self.buf = ""
        self.ser.write(line.encode() + b"\r")

    def expect(self, patterns, timeout=5.0):
        """The first of `patterns` (compiled regexes) found in the output
        since the last send(): (index, match). ShellError on timeout."""
        end = time.monotonic() + timeout
        while True:
            text = ANSI.sub("", self.buf)
            for i, p in enumerate(patterns):
                m = p.search(text)
                if m:
                    return i, m
            if time.monotonic() >= end:
                tail = self.redact(text)[-400:]
                raise ShellError(f"no answer from the node; last output:\n{tail}")
            self._read(0.1)

    def command(self, line, patterns, timeout=5.0):
        self.send(line)
        return self.expect(patterns, timeout)

    def secret_command(self, line, secret_hex, patterns, timeout=5.0):
        """`line` carries `secret_hex`: typed with the echo off, never shown."""
        self.secrets.append(secret_hex.lower())
        self.send("shell echo off")
        self._read(0.4)
        try:
            return self.command(line, patterns, timeout)
        finally:
            self.send("shell echo on")
            self._read(0.4)
