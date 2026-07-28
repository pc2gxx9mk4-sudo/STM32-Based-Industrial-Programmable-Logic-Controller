# Factory Provisioning and Release Package Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| FPR-T001 | 001,009–014 | Fixed C golden values | Encode all records | Every byte/CRC/commit equals independent golden vectors | Host unit | Temporary buffers |
| FPR-T002 | 002–004 | Two public Ed25519 keys | Render in both argument orders | Byte-identical sorted header, exact raw keys/fingerprints | Host unit/OpenSSL | Public keys only |
| FPR-T003 | 003 | Private PEM, non-Ed25519 public PEM, duplicate/invalid IDs, uniform key | Render trust | Reject with no output | Host/CLI | Temporary keys |
| FPR-T004 | 004 | No config directory | Build default direct/relocated/bootloader | Zero-key fail-closed build unchanged | Build | No target |
| FPR-T005 | 004 | Generated one-key header | Clean relocated and bootloader builds | Both compile, key count present, exact ELF gates pass | Build | Test-only key |
| FPR-T006 | 005–008 | Signed bundle, matching public key, valid vectors | Package | Signature/vector/identity accepted | Host integration | No devices |
| FPR-T007 | 006–008 | Valid base inputs | Wrong key/ID/target/release/image/hash/signature/vector/length | Each rejected before destination publication | Host fault injection | Temp only |
| FPR-T008 | 009 | Valid development and custom runtime JSON | Unknown/missing/type/bool/profile/count/unit/order and below/at/above every profile/channel bound | Exact acceptance/rejection and exact two-channel offsets | Host table-driven | No media |
| FPR-T009 | 010–014 | Valid package | Decode F-RAM/NOR | Exact locations, erased remainder, identities and recovery bytes | Host integration | Full in-memory media |
| FPR-T010 | 012 | Valid package | Decode boot metadata | CONFIRMED, generation 1, no candidate/recovery flag, identity exact | Host unit | No target |
| FPR-T011 | 015–017 | Valid package | Inspect JSON/header/artifacts | All hashes, offsets, fingerprints, programming gates exact | Host integration | Read-only |
| FPR-T012 | 016,018,020 | Same inputs twice | Create two new destinations | All files byte-identical | Host integration | Temp dirs |
| FPR-T013 | 018,020 | Existing destination; injected prepublish failure | Package | Refuse existing; failed build leaves no published destination | Host/CLI | No recursive delete |
| FPR-T014 | 019 | Valid package copy | Flip each meaningful record class, erased region, binary, header, manifest/plan field | Inspector rejects every corruption | Host table-driven | Read-only copy |
| FPR-T015 | 019 | Truncated/oversized/symlink/unexpected file package | Inspect | Reject bounded/path-unsafe package | Host security | Temp dirs |
| FPR-T016 | 021–022 | Missing/failing OpenSSL and malformed PEM | Render/package/inspect | Stable English failure; no key bytes or passphrase logged | Host/CLI | Test environment |
| FPR-T017 | 023 | Complete tool source | Static search/mock | No serial/CAN/ST-Link/programmer/device access | Review | No target |
| FPR-T018 | all software | Feature complete | `git diff --check`, Python tests, clean full CTest, default/provisioned builds and ELF gates | PASS | Build/host | No target write |
| FPR-T019 | 024–027 | Generated test package | Review result language and repository | Package is not called programmed; release/HIL gates explicit; no private key/artifact committed | Review | Release boundary |
| FPR-T020 | 025–026 | Fitted custom PCB and approved programmer | Execute programming plan/readback/power-cut/boot tests | Exact verified media, safe outputs, confirmed boot | FACTORY HIL REQUIRED | Reset-held output-disabled fixture |
| FPR-T021 | 026 | Production release authority/HSM/MES | Key ceremony, option bytes, traceability, revocation drill | Approved evidence | RELEASE PROCESS REQUIRED | Not a development test |

## Execution Rules

- Host tests create ephemeral keys only under private temporary directories and
  delete them automatically. No private-key bytes enter logs or fixtures.
- Test packages remain in temporary directories and are not committed.
- Provisioned builds use test-only public trust and are never flashed to the
  current NUCLEO.
- The target direct image may be rebuilt for regression but no target action is
  required because this module is intentionally host-only.
- FPR-T020 and FPR-T021 cannot be marked PASS without real hardware and release
  evidence.

## Latest Execution Status — 2026-07-26

Detailed commands and immutable artifact hashes are recorded in
`docs/test-results/factory-provisioning-2026-07-26.md`. The original
2026-07-18 execution record remains preserved as historical evidence.

| Test ID | Status | Evidence summary |
|---|---|---|
| FPR-T001 | PASS | Host golden tests checked every frozen field class, CRC input, reserved range, and commit marker. |
| FPR-T002 | PASS | Two ephemeral Ed25519 public keys rendered byte-identically in both argument orders. |
| FPR-T003 | PASS | Private PEM, RSA public PEM, duplicate/out-of-range IDs, malformed specification, symlink, and missing OpenSSL were rejected. |
| FPR-T004 | PASS | Default direct, relocated, and bootloader builds retained the zero-key trust store and passed exact ELF gates. |
| FPR-T005 | PASS | Test-only one-key relocated application and bootloader builds contained the provisioned immutable key and passed exact ELF gates. |
| FPR-T006 | PASS | A real provisioned ARM application/bootloader pair was signed with an ephemeral key, packaged, self-inspected, and independently inspected. |
| FPR-T007 | PASS | Bundle structure/CRC/hash, target, signature, application vector, bootloader vector, and input length corruptions were rejected without publication. Existing signed-bundle tests cover descriptor semantic boundaries. |
| FPR-T008 | PASS | Table-driven tests covered exact RET6 and VET6 profile identity, channel count/order/unit, payload offsets, and every numeric bound. |
| FPR-T009 | PASS | Full-device F-RAM/NOR images decoded exactly and byte changes in meaningful or erased regions were rejected. |
| FPR-T010 | PASS | Initial record decoded as generation-1 CONFIRMED with zero candidate/trial/recovery state and exact image identity. |
| FPR-T011 | PASS | Derived JSON/header/hash/address/fingerprint/programming gates matched; any changed claim was rejected. |
| FPR-T012 | PASS | Two packages from identical inputs were byte-identical for every file. |
| FPR-T013 | PASS | Existing destination remained untouched; validation failure produced no destination. |
| FPR-T014 | PASS | Application, bootloader, descriptor, trust header, both records, both erased media regions, recovery data, manifest, and plan corruption were rejected. |
| FPR-T015 | PASS | Truncation, symlink entry, and unexpected package entry were rejected. Reads are bounded and recheck length after reading. |
| FPR-T016 | PASS | Private/malformed key and unavailable OpenSSL returned stable English errors without publishing output. |
| FPR-T017 | PASS (REVIEW) | Production tool source contains only bounded filesystem operations and OpenSSL public-key verification; no device transport/programmer API. |
| FPR-T018 | PASS | Original factory verification passed 16 focused tests, 42/42 CTest, and five build/layout gates; the VET6 extension passed 19 focused tests, 47/47 CTest, and the three current default build/layout gates. |
| FPR-T019 | PASS (REVIEW) | CLI explicitly says generated/inspected is not programmed; package plan retains HIL/release gates; all keys/packages used were temporary. |
| FPR-T020 | FACTORY HIL REQUIRED | No fitted custom PCB or approved external programmer exists. |
| FPR-T021 | RELEASE PROCESS REQUIRED | No production HSM/MES, key ceremony, option-byte approval, or revocation exercise exists. |
