# SPI NOR Device Requirements

## Problem Statement

The controller needs bounded, fail-closed access to external SPI NOR before a
staged firmware-image format or bootloader can be implemented. The existing
shared SPI2 owner can select a NOR device, but no driver currently validates
the part, enforces program/erase geometry, or prevents long erase operations
from blocking the cooperative main loop.

## Scope

In scope:

- the selected `W25Q128JVSIQ` device-family identity and status gate;
- bounded standard-SPI reads;
- cooperative page program and 4 KiB sector erase;
- precondition and readback verification;
- shared-bus arbitration with current F-RAM persistence owners;
- read-only target diagnostics and host fault-injection tests.

Out of scope:

- image metadata, partition layout, signatures, encryption, or anti-rollback;
- bootloader and internal-Flash programming;
- CAN, UART, or Modbus firmware download transports;
- Quad SPI, SFDP-based generic part discovery, deep power-down, or suspend;
- automatic protection-register changes;
- automatic page program or erase on the current NUCLEO board;
- schematic approval or physical NOR validation.

## Assumptions and Open Questions

- The future PCB fits `W25Q128JVSIQ`; a BOM substitution requires a separate
  compatibility review even when JEDEC ID matches.
- SPI2 remains mode 0 at 5.25 MHz on PB13/PB14/PB15, with PC4 as active-low
  NOR chip select. No CubeMX change is required for this module.
- Future staged-image requirements will allocate sectors and decide whether
  one or two complete image banks are required.
- Image authenticity and rollback policy remain open and shall be resolved
  before any bootloader consumes external data.

## Functional Requirements

| ID | Requirement |
|---|---|
| NOR-REQ-001 | The driver shall support only the frozen 16 MiB, 24-bit-address W25Q128JV baseline. |
| NOR-REQ-002 | Initialization shall read JEDEC ID and accept only `EF 40 18`. |
| NOR-REQ-003 | Initialization shall read status registers without modifying them and shall require BUSY=0, WEL=0, BP=0, CMP=0, and SUS=0. |
| NOR-REQ-004 | Initialization failure shall leave the driver not ready and shall issue no write-enable, program, erase, chip-erase, or status-write command. |
| NOR-REQ-005 | A read shall require ready and idle state, a non-null destination, length 1-256, and an address range wholly inside 16 MiB. |
| NOR-REQ-006 | Page program shall accept 1-256 bytes wholly within one 256-byte page and inside device capacity. |
| NOR-REQ-007 | Before programming, the driver shall read existing bytes and reject any requested 0-to-1 bit transition. |
| NOR-REQ-008 | Program shall execute WREN, verify WEL, issue one page-program command, poll BUSY, and verify all programmed bytes by readback. |
| NOR-REQ-009 | Sector erase shall accept only a 4 KiB-aligned sector address inside device capacity. |
| NOR-REQ-010 | Erase shall execute WREN, verify WEL, issue one 4 KiB sector-erase command, poll BUSY, and verify the complete sector reads as `0xFF`. |
| NOR-REQ-011 | The driver shall never issue chip erase or status-register-write commands. |
| NOR-REQ-012 | Start APIs shall copy caller-owned program data into fixed internal storage before returning. |
| NOR-REQ-013 | At most one NOR operation may be active, and a read or second start request shall be rejected while active. |
| NOR-REQ-014 | The driver shall expose a cached diagnostic snapshot without media access. |

## Safety and Failure Requirements

| ID | Requirement |
|---|---|
| NOR-REQ-015 | Initialization and UART diagnostics shall be read-only and shall not enter RUNNING, clear faults, or request nonzero outputs. |
| NOR-REQ-016 | A transport failure during a modifying operation shall fail the operation, mark the device not ready, deselect both storage devices, and prevent further access until reinitialization. |
| NOR-REQ-017 | A program operation shall time out no earlier than 3 ms and no later than a conservative 10 ms after command issue. |
| NOR-REQ-018 | A sector erase shall time out no earlier than 400 ms and no later than a conservative 1000 ms after command issue. |
| NOR-REQ-019 | Timeout comparison shall remain correct across `HAL_GetTick()` wraparound. |
| NOR-REQ-020 | The driver shall use no heap, blocking delay, ISR business logic, or unbounded loop. |
| NOR-REQ-021 | Invalid requests and asynchronous failures shall not issue a later program or erase command. |
| NOR-REQ-022 | Diagnostic counters shall saturate instead of wrapping. |
| NOR-REQ-023 | Existing output-first safe-state processing and fault-journal priority shall not be weakened by NOR work. |

## Timing and Resource Requirements

| ID | Requirement |
|---|---|
| NOR-REQ-024 | One `NorFlashDevice_Process()` call shall execute at most one complete SPI transaction and shall not wait for BUSY to clear. |
| NOR-REQ-025 | BUSY polling shall be rate-limited to at most once per millisecond. |
| NOR-REQ-026 | Each shared-bus transfer shall remain within the existing 256-byte bounded transfer limit and 2 ms HAL timeout. |
| NOR-REQ-027 | Program and verification buffers shall be fixed-size static storage. |
| NOR-REQ-028 | Persistent-storage scheduling order shall be fault journal, active NOR operation, then operating-counter checkpoint. |

## Interfaces

- `StorageSpiBus_GetNorBus()` binds the device driver to the exclusive SPI2
  owner and PC4 chip-select control.
- `NorFlashDevice_Init()` performs the read-only device gate.
- `NorFlashDevice_Read()` performs one bounded synchronous read while idle.
- `NorFlashDevice_StartPageProgram()` and
  `NorFlashDevice_StartSectorErase()` enqueue one cooperative operation.
- `NorFlashDevice_Process()` advances at most one transaction.
- `NorFlashDevice_GetSnapshot()` supplies cached UART and test diagnostics.
- `PersistentStorageScheduler_Process()` arbitrates NOR work against existing
  F-RAM owners.

## Acceptance Criteria

- Requirements, design, test plan, code, and diagnostics describe the same
  device, geometry, timeouts, and failure behavior.
- Host tests cover the frozen matrix, including command ordering, boundary
  rejection, timeout wraparound, transport faults, and destructive-command
  absence.
- `git diff --check` passes and a clean ARM Debug build succeeds.
- On the current board without NOR fitted, initialization reports NOT_READY,
  performs no write operation, and existing safe CAN/UART diagnostics regress.
- Physical program/erase/readback is explicitly recorded as HIL REQUIRED until
  the selected part is fitted to the custom PCB or controlled fixture.
