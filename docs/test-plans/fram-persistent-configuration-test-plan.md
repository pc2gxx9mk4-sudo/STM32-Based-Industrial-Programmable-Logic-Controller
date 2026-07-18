# F-RAM Persistent Configuration Test Plan

## Document Status

Status: FROZEN BEFORE IMPLEMENTATION

Host tests prove protocol bytes, media logic, redundancy, and fault handling.
They do not prove a physical F-RAM, supply ramp, retention, or PCB signal
integrity. Those rows remain HIL REQUIRED until hardware exists.

## Build and Static Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-BLD-001 | All | Changes complete | `git diff --check` | No whitespace errors | build | None | NOT RUN |
| FRAM-BLD-002 | All | ARM toolchain | Clean configure/build | Warning-free ELF | build | No target | NOT RUN |
| FRAM-BLD-003 | HR-002/003/005 | User-generated files | Inspect `.ioc`, GPIO, SPI init, call order | Exact frozen profile; both CS initially High | static | No manual GPIO edits | NOT RUN |
| FRAM-BLD-004 | SR-004 | Source | Search heap, delay, retry/busy wait | None present | static | None | NOT RUN |
| FRAM-BLD-005 | Architecture | Source | Inspect includes and callers | Media core has no HAL dependency; single bus owner | static | None | NOT RUN |
| FRAM-BLD-006 | Existing CAN | Source | Search `CanService_TryReceive()` callers | Dispatcher remains sole application caller | static | None | NOT RUN |
| FRAM-BLD-007 | FR-008 | Source | Inspect all F-RAM writes | No C-structure cast/write | static | None | NOT RUN |

## F-RAM Device Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-DEV-001 | FR-002/003 | Fake bus | Null/missing callbacks, begin/transfer failure | Init rejected; end cleanup where applicable | host unit | Fake bus | NOT RUN |
| FRAM-DEV-002 | FR-002 | Exact fake RDID | Initialize | Ready; exact `9F` transaction | host unit | Read-only | NOT RUN |
| FRAM-DEV-003 | FR-002 | Each wrong ID byte | Initialize | Not ready; no WREN/WRITE | host unit | Read-only | NOT RUN |
| FRAM-DEV-004 | FR-003 | Protected/WEL status variants | Initialize | Not ready; status not changed | host unit | Read-only | NOT RUN |
| FRAM-DEV-005 | FR-004 | Ready device | Read known range | Exact opcode/address/data and CS boundaries | host unit | Fake data | NOT RUN |
| FRAM-DEV-006 | FR-004/006 | Ready device | Write known range | WREN, WEL check, WRITE, WEL-clear check exact | host unit | Fake data | NOT RUN |
| FRAM-DEV-007 | FR-005 | Ready device | Null/zero/out-of-range/wrap ranges | Rejected before bus activity | host unit | None | NOT RUN |
| FRAM-DEV-008 | SR-003/FR-006 | Inject failure at each transaction/transfer | Read/write | CS cleanup and best-effort WRDI after possible WEL set | host unit | Fake bus | NOT RUN |
| FRAM-DEV-009 | FR-006 | WEL never sets/remains set | Write | Failure; data WRITE suppressed or rejected | host unit | Fake bus | NOT RUN |
| FRAM-DEV-010 | FR-016 | Low test counter max | Repeat reads/writes/errors | Every counter saturates | host unit/static | None | NOT RUN |

## Persistent Configuration Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-CFG-001 | FR-009 | Known vector | CRC `123456789` | `0xCBF43926` | host unit | None | NOT RUN |
| FRAM-CFG-002 | FR-007/008 | Empty fake F-RAM | Initialize/load | Ready store; load NOT_FOUND; output untouched | host unit | None | NOT RUN |
| FRAM-CFG-003 | FR-008/010 | Empty store | Store 1/192-byte payloads | Exact LE fields, CRCs, marker-last sequence | host unit | Fake media | NOT RUN |
| FRAM-CFG-004 | FR-011/014 | One valid slot | Load | Exact payload/schema/length; no overrun | host unit | None | NOT RUN |
| FRAM-CFG-005 | FR-010/011 | Repeated distinct stores | Store/load | Slots alternate; generation advances; old retained | host unit | None | NOT RUN |
| FRAM-CFG-006 | FR-015 | Current record | Store identical payload | UNCHANGED; no media write/generation change | host unit | None | NOT RUN |
| FRAM-CFG-007 | FR-008/009/011 | Valid plus corrupt peer | Corrupt magic/version/length/header CRC/payload CRC | Valid peer selected; corrupt never copied | host unit | None | NOT RUN |
| FRAM-CFG-008 | FR-010 | Valid old slot | Cut power after every byte/write phase of new store | Old record always loads; partial never commits | host fault injection | Fake media | NOT RUN |
| FRAM-CFG-009 | FR-010 | Valid old slot | Corrupt read-back before commit | Verification failure; marker remains invalid | host fault injection | None | NOT RUN |
| FRAM-CFG-010 | FR-010 | Valid old slot | Fail final marker/final validation | Store fails; old record loads | host fault injection | None | NOT RUN |
| FRAM-CFG-011 | FR-013 | Newer incompatible, older compatible | Load old schema | SCHEMA_MISMATCH; no fallback/copy | host unit | None | NOT RUN |
| FRAM-CFG-012 | FR-011/012 | Equal identical records | Load | Deterministic success | host unit | None | NOT RUN |
| FRAM-CFG-013 | FR-012 | Equal different records | Load | CONFLICT; output untouched | host unit | None | NOT RUN |
| FRAM-CFG-014 | FR-011/012 | Generations around wrap | Select | Correct wrap ordering; exact half-range conflicts | host unit | None | NOT RUN |
| FRAM-CFG-015 | FR-014 | Valid payload > caller capacity | Load | BUFFER_TOO_SMALL; data/length untouched | host unit | None | NOT RUN |
| FRAM-CFG-016 | Interfaces | Ready/not-ready | Null pointers, schema zero, length zero/193 | Exact rejection; no media mutation | host unit | None | NOT RUN |
| FRAM-CFG-017 | FR-016 | Low test counter max | Repeat outcomes | Every diagnostic counter saturates | host unit/static | None | NOT RUN |
| FRAM-CFG-018 | SR-001/002 | Sentinel state/output fakes | Every load/store failure | No state, fault, output, CAN, or Modbus mutation | host integration | No actuation | NOT RUN |

## Storage SPI Service Host Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-SPI-001 | FR-001/SR-003 | Fake HAL | Initialize | Both CS High before ready | host integration | Fake GPIO | NOT RUN |
| FRAM-SPI-002 | FR-001 | Ready bus | Begin FRAM/NOR | Both High then exactly selected Low | host integration | Fake GPIO | NOT RUN |
| FRAM-SPI-003 | FR-001 | Transaction active | Nested begin | Rejected; original selection preserved | host integration | None | NOT RUN |
| FRAM-SPI-004 | HR-005/SR-004 | Transaction active | TX-only/RX-only/full-duplex | Correct HAL API, exact length, 2 ms timeout | host integration | Fake HAL | NOT RUN |
| FRAM-SPI-005 | SR-003 | HAL busy/error/timeout | Transfer/end | Failure counted; both CS High after end | host integration | Fake HAL | NOT RUN |
| FRAM-SPI-006 | FR-016 | Low test counter max | Repeat operations/errors | Every counter saturates | host integration/static | None | NOT RUN |

## Regression and Current-Board Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-REG-001 | Existing modules | Host build | Complete CTest | All old/new executables pass | host unit | None | NOT RUN |
| FRAM-REG-002 | CubeMX | Identified STM32F446RE | Flash/boot with no F-RAM | Firmware responsive; storage NOT READY | target | Both CS High; outputs zero | NOT RUN |
| FRAM-REG-003 | SR-005 | Target booted | UART `e` | Cached read-only status; no SPI write | manual target | No media/output mutation | NOT RUN |
| FRAM-REG-004 | Existing CAN | Safe target | UART `k`, reset, `g` | Existing raw/protocol suites pass | loopback | No RUN/output | NOT RUN |
| FRAM-REG-005 | Existing safety | Before/after diagnostics | UART `p`,`d`,`o`,`v`,`m` | STANDBY/no unsafe output; existing modules coherent | manual target | Read-only | NOT RUN |

## Physical F-RAM HIL Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| FRAM-HIL-001 | HR-001/002/005 | Selected F-RAM fitted | Boot/RDID | Exact ID/status; ready | HIL | 3.3 V current-limited | HIL REQUIRED |
| FRAM-HIL-002 | HR-003/SR-003 | Scope/logic analyzer | Reset and transactions | No dual-select; CS setup/hold and mode 0 pass | scope HIL | No field loads | HIL REQUIRED |
| FRAM-HIL-003 | FR-004/005 | Maintenance fixture | Scratch-range boundary patterns | Exact read/write; protected ranges untouched | HIL | Only `0x0F00-0x0FFF` | HIL REQUIRED |
| FRAM-HIL-004 | FR-006 | Logic analyzer | One scratch write | Exact WREN/RDSR/WRITE/RDSR sequence | HIL | Scratch only | HIL REQUIRED |
| FRAM-HIL-005 | FR-010/011 | Controlled power switch | Interrupt scratch/config test fixture at each phase | Previous committed record always recovers | power-cycle HIL | Isolated test image/data | HIL REQUIRED |
| FRAM-HIL-006 | Data retention | Written scratch pattern | Power off/on and dwell | Pattern retained within approved test interval | HIL | Scratch only | HIL REQUIRED |
| FRAM-HIL-007 | Signal integrity | Final routed PCB | Capture worst-case SCK/SI/SO/CS | Logic levels/timing have reviewed margin | scope HIL | Ground spring probes | HARDWARE REQUIRED |
| FRAM-HIL-008 | Power integrity | Final PCB | Slow/brownout/ramp cycles | No false commit or dual-select | controlled HIL | Current limit; outputs disabled | HARDWARE REQUIRED |

## Execution Rules

- Normal target diagnostics are read-only and never write a test pattern.
- Destructive HIL uses only the reserved scratch range and a controlled image.
- An absent current-board F-RAM is an expected NOT READY result, not a PASS for
  physical storage.
- No storage test enters RUNNING, clears a real fault, or sets nonzero output.
- Inventory is rechecked before schematic approval and procurement.
- Failed HIL never triggers an automatic retry loop or unsafe configuration
  fallback.
