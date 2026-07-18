# Monocypher 4.0.3 Provenance

- Upstream: <https://monocypher.org/download/monocypher-4.0.3.tar.gz>
- Retrieved: 2026-07-18
- Release archive SHA-512:
  `40904ada5c7ee4f7741733e38b69a30a4b0561cbffba5ffe7c2dce16136d540251ec0d9056ff606510d3b5b708fb8a40db7e0870d4a0b2dc17ba2bfb880f8965`
- License: BSD-2-Clause OR CC0-1.0; see `LICENCE.md`.
- Local modifications to upstream files: none.

Only the core source/header and optional RFC 8032 Ed25519 source/header are
vendored. Project wrappers call `crypto_ed25519_check()`; target code does not
call Monocypher signing or key-generation APIs.

## Vendored File SHA-256

```text
5f8360e4c06ddcc584bdb4b210c6af824c4bb301e6a9a521869b6d90795ca4b3  LICENCE.md
60fce3578fb00b00da96490653d993c4cb427b1e1be38183285c66e04d22cc18  monocypher-ed25519.c
abc4fad381879f5c29176ebe014b9189956b3dfe0a3e36459b6990bc57212380  monocypher-ed25519.h
57eb914fc88136119bd41655cccb8c250048bf54d470540625186f8ab16f64be  monocypher.c
c494da712122da7ff679fdcf318a5317e84972b6c950fe9d896212947797facd  monocypher.h
```

Before upgrading, review the upstream changelog and known-bugs page, verify
the new published archive checksum, rerun upstream/RFC/cross-implementation
vectors, measure target timing/stack, and update this record.

