# firmware/join

The join security shared by the node and the gateway host: EDHOC
(RFC 9528, method 3, cipher suite 2), OSCORE (RFC 8613), a minimal CoAP
and CBOR, on the PSA crypto API. A Zephyr module (`zephyr/module.yml`);
`make test` runs its unit tests on native_sim. Design and use:
`doc/join/library.org`.
