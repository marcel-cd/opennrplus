# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0

"""The cloud's lab registry: /api/admin/registry/nodes (bearer
PLATFORM_ADMIN_TOKEN, doc/cloud/cojp.org): a Known node's public key."""

import json
import urllib.error
import urllib.request


class RegistryError(Exception):
    pass


class Registry:
    def __init__(self, base_url, token):
        self.url = base_url.rstrip("/") + "/api/admin/registry/nodes"
        self.token = token

    def _call(self, method, body=None):
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(
            self.url,
            data=data,
            method=method,
            headers={"Authorization": "Bearer " + self.token, "content-type": "application/json"},
        )
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return json.loads(r.read().decode() or "null")
        except urllib.error.HTTPError as e:
            raise RegistryError(f"cloud: HTTP {e.code} {e.read().decode(errors='replace')[:300]}")
        except urllib.error.URLError as e:
            raise RegistryError(f"cloud not reachable at {self.url}: {e.reason}")

    def find(self, eui64=None, serial=None):
        """The registry entry with this EUI-64 or serial, or None."""
        for n in self._call("GET"):
            if (eui64 and n["eui64"] == eui64) or (serial and n["serial"] == serial):
                return n
        return None

    def register(self, serial, eui64, public_key_hex, hw_model):
        return self._call(
            "POST",
            {"serial": serial, "eui64": eui64, "publicKeyHex": public_key_hex, "hwModel": hw_model},
        )
