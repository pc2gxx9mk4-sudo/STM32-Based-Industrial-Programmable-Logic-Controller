# F-RAM Persistent Configuration Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

Target: STM32F446RET6 cooperative main loop

Selected procurement memory: Infineon `FM25V02A-G`, 32 KiB SPI F-RAM

Approved exact-identity alternate: Infineon `CY15B256Q-SXE`

Current-board limitation: no physical F-RAM is fitted

## Problem Statement

The controller currently loses configuration metadata, counters, and fault
history across reset. It also has no external-memory identity check, bounded
SPI owner, versioned on-media format, CRC protection, or recovery from a write
interrupted by power loss.

This module establishes the reliable F-RAM and persistent-configuration
foundation without silently applying unvalidated values to runtime safety or
communications behavior.

## Scope

### In scope

- Shared SPI2 bus ownership for the F-RAM and future SPI NOR chip selects.
- exact approved-device identity, status, bounds, read, and write handling.
- Explicit little-endian on-media encoding independent of C structure layout.
- Two 256-byte configuration slots with generation, schema, CRC32, and a
  commit marker written last.
- Recovery from corrupt, incomplete, or interrupted writes.
- Deterministic generation wrap and ambiguity behavior.
- Fixed-size diagnostics and saturating counters.
- Read-only UART storage status.
- Host fault-injection tests, clean ARM build, and safe no-device target test.

### Out of scope

- Applying persistent values to CAN, Modbus, analog calibration, or outputs.
- Persisting the current RAM fault-history ring in this feature.
- Persistent operating counters beyond reserving their address range.
- Selecting or driving the SPI NOR device.
- Bootloader, staged image, signature, or rollback behavior.
- Runtime configuration writes through CAN or Modbus.
- Claiming F-RAM electrical operation without fitted hardware.

## Hardware Requirements

### FRAM-HR-001 — Device and supply

The procurement baseline device shall be `FM25V02A-G`, powered from regulated
3.3 V, with a local 100 nF X7R decoupling capacitor. `CY15B256Q-SXE` is an
approved exact-identity alternate. Procurement status and authorized stock
shall be rechecked at schematic freeze and before purchase.

### FRAM-HR-002 — Fixed pins

SPI2 shall use PB13/SCK AF5, PB14/MISO AF5, and PB15/MOSI AF5. PA4 shall be the
active-low `FRAM_CS`; PC4 shall be the inactive future `NOR_CS`. These pins
shall not conflict with CAN1, USART2, USART3, TIM1/TIM8, TIM2, protected I/O,
SWD, SWO, or reset resources.

### FRAM-HR-003 — Reset-safe selection

Both chip selects shall be initialized High before output mode is enabled and
shall have independent external 10 kOhm pull-ups. A reset, unpowered MCU, GPIO
high-impedance interval, software error, or bus-owner failure shall not select
both memories.

### FRAM-HR-004 — WP and HOLD

F-RAM active-low WP and HOLD shall be tied to 3.3 V when unused. Neither input
may float. Software shall still reject a status register that reports block or
status-register protection.

### FRAM-HR-005 — SPI profile

The initial profile shall be SPI mode 0, 8-bit, MSB first, software NSS,
full-duplex master, and 5.25 MHz nominal SCK from the 42 MHz APB1 peripheral
clock using prescaler 8. CRC, TI mode, DMA, and SPI interrupts shall be disabled.

### FRAM-HR-006 — No direct field connection

Storage signals remain logic-domain PCB signals. They shall not be exposed as
24 V, field-bus, or unprotected external connector signals.

## Functional Requirements

### FRAM-FR-001 — Single bus owner

`StorageSpiBus` shall be the only module that controls SPI2 and the two storage
chip selects. One transaction may be active at a time. Beginning any
transaction shall first command both chip selects High and then assert exactly
one selected chip Low.

### FRAM-FR-002 — Exact identity gate

`FramDevice` shall read and compare the complete nine-byte RDID response against
the explicit approved-device table before becoming ready. It shall not issue
WREN, WRSR, or WRITE after an identity mismatch or bus failure.

### FRAM-FR-003 — Status gate

Initialization shall read the status register and require WEL clear and all
block-protection/WPEN bits clear. Unexpected protection shall leave the device
not ready; firmware shall not silently clear protection.

### FRAM-FR-004 — Supported commands

The device layer shall use the manufacturer opcodes WREN `0x06`, WRDI `0x04`,
RDSR `0x05`, READ `0x03`, WRITE `0x02`, and RDID `0x9F`. It shall use a two-byte,
most-significant-byte-first F-RAM address with bit 15 zero.

### FRAM-FR-005 — Bounds

Every read and write shall reject null data, zero length, and any range that
extends past address `0x7FFF`. Rejection shall occur before chip select or SPI
activity.

### FRAM-FR-006 — Write authorization

Each memory write shall use a separate WREN transaction, verify WEL set through
RDSR, perform one bounded WRITE transaction, and verify WEL cleared after CS
rises. A failed check shall report failure. Any path that may leave WEL set
shall issue a best-effort WRDI before returning.

### FRAM-FR-007 — Fixed media layout

The memory map in `docs/fram-memory-map.md` shall be the only authority for
persistent addresses. Configuration slot A begins at `0x0000`; slot B begins
at `0x0100`; both are exactly 256 bytes.

### FRAM-FR-008 — Explicit record encoding

Persistent records shall be serialized byte-by-byte in little-endian order.
No implementation may write or cast a C structure directly to F-RAM. Format
version, header length, reserved values, and maximum payload shall be checked.

### FRAM-FR-009 — CRC32

Header and payload integrity shall use CRC-32/ISO-HDLC with reflected
polynomial `0xEDB88320`, initial value `0xFFFFFFFF`, and final XOR
`0xFFFFFFFF`. The `123456789` check value shall be `0xCBF43926`.

### FRAM-FR-010 — Commit ordering

A store shall target the inactive/older slot and perform, in order:

1. write an all-zero invalid commit marker;
2. write the complete header;
3. write the payload;
4. read back and verify header and payload;
5. write the nonzero four-byte commit marker last; and
6. read and validate the completed slot.

The previously selected valid slot shall not be invalidated after success.

### FRAM-FR-011 — Load selection

Load shall validate both slots. One valid slot shall be used. Two valid slots
shall select the newer generation using modulo-32-bit serial arithmetic. Equal
generations are acceptable only when schema, length, and payload are identical.

### FRAM-FR-012 — Ambiguity and conflict

Two valid, different records with equal generations, or generations separated
by exactly `0x80000000`, shall return conflict and shall not copy either payload
to the caller.

### FRAM-FR-013 — Schema behavior

The newest structurally valid record controls schema compatibility. If it does
not match the caller's expected schema, load shall report schema mismatch and
shall not fall back to an older schema silently.

### FRAM-FR-014 — Output integrity

Load shall not partially modify the caller payload or reported length when
validation, schema, conflict, capacity, or bus checks fail.

### FRAM-FR-015 — Idempotent store

Storing an identical schema and payload shall return unchanged without writing
F-RAM or advancing the generation.

### FRAM-FR-016 — Diagnostics

Snapshots shall expose readiness, identity/status, bus state, valid slots,
active slot, schema, payload length, generation, read/write counts, recoveries,
CRC/format failures, conflicts, verification failures, bounds failures, and
transport failures. Counters shall saturate.

## Safety Requirements

### FRAM-SR-001 — Fail closed

An absent/wrong/protected device, invalid record, incompatible schema, conflict,
or SPI failure shall leave persistent configuration unavailable. This feature
shall not enter RUNNING, clear a fault, or command nonzero digital/PWM output.

### FRAM-SR-002 — Defaults are explicit

This feature shall not automatically apply a compiled default or stored payload
to existing application modules. Each future consumer requires a separate
requirements review defining whether invalid persistence blocks startup or
uses a documented safe default.

### FRAM-SR-003 — Transaction cleanup

Every transaction exit, including all error paths, shall deassert both chip
selects and release bus ownership.

### FRAM-SR-004 — Bounded execution

No storage module shall allocate heap memory, recurse, busy-wait, or call
`HAL_Delay()`. SPI polling calls shall use a two-millisecond timeout and return
at the first failure. Successful configuration operations shall have fixed
maximum byte counts.

### FRAM-SR-005 — Read-only target diagnostic

The normal UART diagnostic shall only report state and counters. It shall not
write test patterns, erase configuration, enter RUNNING, clear faults, or
alter outputs.

### FRAM-SR-006 — Destructive test isolation

Physical write testing shall use only the reserved `0x0F00-0x0FFF` HIL scratch
block through a maintenance build or external fixture. It shall never overwrite
configuration, counters, or fault-history ranges.

## Timing and Resource Requirements

- F-RAM capacity: 32,768 bytes.
- Configuration slots: two times 256 bytes.
- Configuration payload maximum: 192 bytes.
- SPI SCK: 5.25 MHz nominal, always below the 33 MHz device maximum.
- Per-HAL-call timeout: 2 ms; no retry loop in one main-loop call.
- Static payload verification scratch: at most 32 bytes.
- No DMA, IRQ, RTOS object, heap, linked list, or unbounded queue.
- Tick-independent configuration media logic; no generation comparison based
  on time.

## Failure Behavior

| Failure | Required behavior |
|---|---|
| SPI/bus initialization unavailable | Not ready; both CS High |
| RDID mismatch | Not ready; no write command |
| Protected status | Not ready; do not unlock silently |
| Invalid range/arguments | Reject before bus activity |
| WREN/WEL failure | Abort; CS High; count failure |
| Header/payload CRC failure | Reject that slot |
| Interrupted new write | Retain and load previous valid slot |
| Verification mismatch before commit | Do not write commit marker |
| Final validation failure | Report store failure; older slot remains valid |
| Newest schema unsupported | Schema mismatch; no older silent fallback |
| Generation ambiguity | Conflict; no payload returned |
| Diagnostic formatting failure | Report error only; no storage mutation |

## Interfaces

```text
CubeMX SPI2 + GPIO
        |
        v
StorageSpiBus
        |
        v
FramDevice
        |
        v
PersistentConfiguration
        |
        +--> read-only UART diagnostic
        +--> future reviewed configuration consumers
```

## Acceptance Criteria

- Requirements, design, memory map, device decision, and complete test matrix
  are committed before implementation.
- Host tests pass the command, bounds, CRC, redundancy, torn-write, schema,
  conflict, wrap, verification, and saturation matrix.
- `git diff --check` and a warning-free clean ARM build pass.
- Generated SPI2 and GPIO files exactly match the reviewed CubeMX profile.
- With no F-RAM fitted, target boot reports not ready, emits no write opcode,
  remains responsive, and keeps all controlled outputs safe.
- Physical identity/read/write/retention tests remain `HIL REQUIRED` until the
  selected device is fitted.
- No commit contains `AGENTS.md`, and no merge to `main` occurs.

## Assumptions and Open Questions

- The future custom PCB provides a stable 3.3 V rail and the frozen external
  pulls/decoupling.
- Configuration schema contents remain intentionally opaque in this module.
- The fault-history journal format and retention count are a later feature.
- The SPI NOR ordering code, mode, clock ceiling, and bootloader ownership are
  still open and must fit the same bus contract.
