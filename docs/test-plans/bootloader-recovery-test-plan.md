# Immutable Bootloader and Recovery Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| BLR-T001 | 001–003,038–039 | Three build profiles | Clean link/map/objdump | Exact origins; boot <=64 KiB; app <=448 KiB | Build | No target write |
| BLR-T002 | 002 | Direct profile | Clean build/hash | Existing direct artifact remains flashable at `0x08000000` | Build | Development profile |
| BLR-T003 | 005–007 | Exact manifest vectors | Encode/decode/corrupt each field | Exact LE bytes and classification | Host unit | Fake NOR |
| BLR-T004 | 007,016 | Empty/uncommitted/corrupt/I/O media | Initialize | No valid recovery authority | Host unit | Read-only |
| BLR-T005 | 008,036 | Existing/empty recovery | Interrupt every erase/program/body/commit boundary | No partial manifest accepted | Host unit | Fake NOR |
| BLR-T006 | 008,040 | Maximum recovery image | Run process loop | <=256-byte chunk and exact address limits | Host unit | Fake NOR |
| BLR-T007 | 009–010,034 | Valid RFC/cross vectors | Authenticate three source types | Exact identity only after signature+CRC+SHA | Host unit | No private key committed |
| BLR-T008 | 009–010,016 | Invalid target/key/signature/digest/read | Authenticate | Fail before identity publication; signature before first read | Host unit | Fail closed |
| BLR-T009 | 011–012,033 | Fake internal Flash | Program min/max/unaligned/oversize | Only sectors 4–7 and in-range words touched | Host unit | No target Flash |
| BLR-T010 | 011–013 | Inject every erase/program/read/lock failure | Process | Terminal failure, lock attempted, no success claim | Host unit | Fake Flash |
| BLR-T011 | 014–015 | Vector boundary table | Validate MSP/reset/image ranges | Exact valid cases accepted; all others rejected | Host unit | Jump callback mocked |
| BLR-T012 | 016–023 | Metadata/action matrix | Run each legal state with valid sources | Exact transition/copy/program/jump order | Host integration | All hardware mocked |
| BLR-T013 | 016–023 | Same matrix | Fail each ordered dependency | Safe hold; no later destructive call/jump | Host integration | Fail closed |
| BLR-T014 | 018,036 | INSTALL_PENDING | Power loss before/after recovery commit and INSTALLING store | Internal confirmed preserved or authenticated recovery available | Host integration | Fake power cuts |
| BLR-T015 | 019–020 | Candidate installed | Reboot/crash repeatedly | Three durably counted jumps; fourth causes rollback | Host integration | Jump mocked |
| BLR-T016 | 021 | ROLLBACK_PENDING | Valid/mismatched recovery | Exact restore or safe hold | Host integration | Fake Flash |
| BLR-T017 | 022,030 | Missing trust/F-RAM/NOR | Initialize executor | Safe recovery hold; zero erase/program/jump | Host integration | Development default |
| BLR-T018 | 024,029,040–041 | Long max operations/counter cap/tick wrap | Repeated process | Bounded progress, saturation, wrap safety | Host unit | No hardware |
| BLR-T019 | 025–028,042 | Valid TRIAL | 9,999/10,000 ms healthy STANDBY | Only boundary stores exact confirmation | Host unit | No RUN/output |
| BLR-T020 | 026–028 | Health interval active | Inject RUN/fault/safety/output/readiness/watchdog failure | Timer resets; no confirmation | Host unit | Pure sample |
| BLR-T021 | 028 | Store failure/success | Qualify health | Failure remains unconfirmed; one success only | Host unit | Fake F-RAM |
| BLR-T022 | 004,031–033 | Bootloader source review | Search GPIO/Flash/commands | Generated safe GPIO only; no forbidden erase/write command | Review | Safety gate |
| BLR-T023 | all | Feature complete | `git diff --check`, full CTest, all clean builds | PASS | Build/host | No output command |
| BLR-T024 | 002,029–032 | Unique NUCLEO, direct profile | Flash/reset/UART `e,p,v,o` | Existing app boots; recovery modules fail closed; outputs zero | Target/manual | Read-only diagnostic |
| BLR-T025 | 001–037 | Fitted F-RAM/NOR, release public key, isolated outputs | Program production bootloader+app and execute install/trial/confirm/rollback | Exact target behavior and captured timing | HIL REQUIRED | Controlled fixture |
| BLR-T026 | 036–037 | Same HIL with programmable supply | Cut power at every real boundary and vary VDDA in approved range | Recoverable safe state; no bootloader corruption | HIL REQUIRED | Instrumented power |
| BLR-T027 | 015,031 | Same HIL | Observe pins during reset/install/jump | Outputs remain safe through all transitions | HIL REQUIRED | Logic analyzer, no load |
| BLR-T028 | 033 | Production hardware review | Configure write protection deliberately | Sectors 0–3 protected; recovery path retained | HIL/RELEASE REQUIRED | Destructive approval required |

## Execution Rules

- Host tests compile production logic with warnings as errors and replace all
  target writes/jumps with explicit fakes.
- Build tests inspect ELF program headers, symbols, vector bytes, linker map,
  and binary size rather than trusting CMake configuration alone.
- No target test may flash the production bootloader on the current board while
  F-RAM, NOR, and a provisioned public key are absent.
- Target diagnostics may flash only the direct development artifact and may
  send only read-only commands.
- BLR-T025–T028 remain HIL/RELEASE REQUIRED until the custom hardware and key
  process exist.

## Execution Status — 2026-07-18

| Tests | Status | Evidence |
|---|---|---|
| BLR-T001–T023 | PASS | Three clean target profiles, ELF layout gate, source review, and 38/38 host tests |
| BLR-T024 | PASS | Unique STM32F446 direct artifact verify/reset plus read-only UART `e,p,v,o`; all outputs zero |
| BLR-T025–T027 | HIL REQUIRED / NOT RUN | Fitted F-RAM/NOR, provisioned public key, isolated outputs, and programmable supply are unavailable |
| BLR-T028 | RELEASE APPROVAL REQUIRED / NOT RUN | Option-byte/write-protection operation is intentionally excluded from NUCLEO testing |

Detailed commands, hashes, actual UART output, limitations, and tool versions
are recorded in
`docs/test-results/bootloader-recovery-2026-07-18.md`.
