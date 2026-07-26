# F-RAM Procurement Compatibility Requirements

## Document Status

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

Date: 2026-07-18

## Problem Statement

The approved `CY15B256Q-SXE` software baseline is not normally stocked by
DigiKey Canada. The pin-compatible `FM25V02A-G` is active and stocked, but its
nine-byte RDID differs from the original device. Substituting it without a
reviewed firmware change would leave persistence unavailable.

## Scope

In scope:

- exact support for `CY15B256Q-SXE` and `FM25V02A-G`;
- reporting the detected model in the device snapshot and UART diagnostics;
- retaining the existing 32 KiB media map, SPI profile, command sequencing,
  protection checks, and fail-closed behavior;
- host coverage for both exact identities and unsupported identities; and
- procurement and schematic documentation updates.

Out of scope:

- accepting devices by density-only or masked identity matching;
- supporting arbitrary 32 KiB SPI memories;
- changing the on-media format or F-RAM address allocation;
- changing GPIO, SPI2, chip-select, or supply configuration; and
- claiming physical validation before fitted-board HIL.

## Requirements

| ID | Requirement |
|---|---|
| FPC-REQ-001 | The driver shall support exactly `CY15B256Q-SXE` RDID `7F 7F 7F 7F 7F 7F C2 22 88` and `FM25V02A-G` RDID `7F 7F 7F 7F 7F 7F C2 22 08`. |
| FPC-REQ-002 | Every other RDID shall leave the device not ready and shall not issue WREN or WRITE. |
| FPC-REQ-003 | A successful identity match shall expose a stable model enum in `FramDeviceSnapshot`; an unsupported or unread identity shall expose `UNKNOWN`. |
| FPC-REQ-004 | UART startup and storage diagnostics shall derive the device name from the detected model and shall not hard-code `CY15B256Q`. |
| FPC-REQ-005 | Both supported devices shall retain the exact existing WREN, WRDI, RDSR, READ, WRITE, and RDID command sequences and two-byte big-endian address transport. |
| FPC-REQ-006 | Initialization shall continue to require status `0x00`; firmware shall not clear protection bits automatically. |
| FPC-REQ-007 | Capacity shall remain exactly 32,768 bytes and all existing media records shall remain byte-compatible. |
| FPC-REQ-008 | No heap, delay, retry loop, ISR work, output action, state transition, or media write shall be added to initialization. |
| FPC-REQ-009 | Host tests shall prove both accepted IDs, exact model reporting, complete wrong-ID rejection, unchanged bounds/write sequencing, and counter saturation. |
| FPC-REQ-010 | Physical model identification, signal timing, protection, retention, and interrupted-write behavior shall remain HIL REQUIRED. |

## Interfaces

`FramDeviceSnapshot` gains a `FramDeviceModel model` value. The public helper
`FramDevice_ModelToString()` returns a fixed English diagnostic name for every
enum value.

No existing function signature or media interface changes.

## Timing and Failure Behavior

Initialization still performs one bounded RDID transaction followed by RDSR
only after an exact match. Unsupported devices stop after RDID. Any failure
leaves persistence unavailable without affecting CAN, Modbus, state, faults,
PWM, or digital outputs.

## Acceptance Criteria

- both exact device identities pass host initialization and report the correct
  model;
- an altered byte in either identity is rejected unless it exactly forms the
  other approved identity;
- the full host regression and clean ARM builds pass;
- `git diff --check` passes; and
- documentation names the DigiKey-stocked model as the procurement baseline
  without claiming fitted-hardware validation.

## Assumptions and Open Questions

- The custom board operating ambient is presently limited to the selected
  component set's industrial range; final enclosure thermal limits remain a
  PCB/system qualification task.
- `FM25V02A-G` physical HIL cannot run until custom hardware exists.
