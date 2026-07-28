# Controller Hardware Baseline Test Plan

## Document Status

Status: PRE-SCHEMATIC MATRIX FROZEN

Date: 2026-07-18

No result is PASS unless the stated execution was actually performed. Design
review can pass while the associated physical test remains `NOT RUN`.

## Test Matrix

| Test ID | Requirement ID | Precondition | Stimulus | Expected result | Execution type | Safety notes | Status |
|---|---|---|---|---|---|---|---|
| HWB-T-001 | HWB-FR-001, HWB-FR-002 | Current STM32 datasheet available | Audit every assigned LQFP100 pin and AF | All pins bonded, unique and AF-compatible | Manual datasheet review | No hardware | PLANNED |
| HWB-T-002 | HWB-FR-003, HWB-FR-016, HWB-FR-018, HWB-SR-004 | Power schematic captured | Independent peer review of 24 V protection, buck/LDO equations and load budgets | Ratings, clamp, feedback, inductor, capacitor and thermal networks match datasheets | Manual design review | Power disconnected | NOT RUN |
| HWB-T-003 | HWB-FR-004, HWB-FR-005 | DI schematic captured | Verify every ISO1212 pin and Type 3 value | Correct topology, SUB islands, output mapping and isolation boundary | Manual design review | No 24 V applied | NOT RUN |
| HWB-T-004 | HWB-FR-006, HWB-SR-002, HWB-SR-005 | Output schematic captured | Review reset bias, PTC branches, clamp and thermal paths | Outputs default off and current/thermal gates are explicit | Manual design review | No load connected | NOT RUN |
| HWB-T-005 | HWB-FR-007, HWB-SR-006 | Analog schematic captured | Calculate nominal transfer, burden and protection current | 10 V -> 2.492 V; 4–20 mA -> 0.48–2.40 V; sustained miswire is limited | Calculation / design review | No field source | PLANNED |
| HWB-T-006 | HWB-FR-008, HWB-SR-003, HWB-SR-012 | PWM schematic captured | Review buffer pin map and reset pulls | Eight unique logic outputs, default low, no field-drive claim | Manual design review | No loads | NOT RUN |
| HWB-T-007 | HWB-FR-009, HWB-FR-017, HWB-SR-007, HWB-SR-008 | CAN schematic captured | Verify ISO1042 sides, regulated isolated supply, choke, TVS and termination | Domains and connector are correct; supply is guaranteed in range; termination default off | Manual design review | No external bus | NOT RUN |
| HWB-T-008 | HWB-FR-010, HWB-FR-017, HWB-SR-007, HWB-SR-008 | RS-485 schematic captured | Verify ISO1410 truth table, regulated isolated supply, TVS and termination | Reset receives with driver off; supply is guaranteed in range; termination default off | Manual design review | No external bus | NOT RUN |
| HWB-T-009 | HWB-FR-011 | USB schematic captured | Verify CP2102N self-powered circuit and USB-C USB2 pins | No VBUS back-power path; UART crossing and ESD correct | Manual design review | USB disconnected | NOT RUN |
| HWB-T-010 | HWB-FR-012 | Storage schematic captured | Verify package-specific pin maps, CS/WP/HOLD pulls | Only one device selectable; both default inactive | Manual design review | No hardware | NOT RUN |
| HWB-T-011 | HWB-FR-013, HWB-FR-014 | MCU sheet captured | Review every supply, VCAP, reset, boot, SWD/SWO and LED pin | Datasheet connections complete; debug/recovery preserved | Manual design review | No hardware | NOT RUN |
| HWB-T-012 | Acceptance 2, 3 | DigiKey pages available | Recheck exact MPN, lifecycle, stock and one-unit CAD estimate | All mandatory lines stocked or explicitly blocked; CAD 150–200 estimate | Procurement review | Inventory is volatile | PLANNED |
| HWB-T-013 | Acceptance 5 | Repository configured | `git diff --check` | No whitespace errors | Build | No hardware | PLANNED |
| HWB-T-014 | Acceptance 5 | Host toolchain available | Clean configure, build and CTest | All host tests pass | Host unit | No hardware | PLANNED |
| HWB-T-015 | Acceptance 5 | ARM GCC available | Clean direct Debug application build | ELF links within flash/RAM budget | Build | No hardware | PLANNED |
| HWB-T-016 | Acceptance 5 | ARM GCC available | Clean relocated Release application build and layout gate | Signed/staged layout fits frozen regions | Build | No hardware | PLANNED |
| HWB-T-017 | Acceptance 5 | ARM GCC available | Clean bootloader build and layout gate | Immutable boot image fits boot region | Build | No hardware | PLANNED |
| HWB-T-018 | HWB-SR-013 | Correct NUCLEO uniquely identified | Flash direct image and query UART safe snapshots | STANDBY, zero requested/applied PWM, zero CCR, outputs disabled | Target / UART | Do not clear real faults or enter RUNNING | PLANNED |
| HWB-T-019 | HWB-FR-004, HWB-TR-006 | Custom PCB and 24 V current-limited source | Sweep all four digital inputs including reverse polarity and pulses | Type 3 thresholds, timing and interlock polarity pass | HIL | No actuator loads | HARDWARE REQUIRED |
| HWB-T-020 | HWB-FR-006, HWB-SR-002, HWB-SR-005 | Custom PCB, electronic load, scope and thermal camera | Reset, fault, open/short and 0–500 mA load tests | Immediate off, fault latch, acceptable voltage/temperature | HIL | Current-limited source; guarded load | HARDWARE REQUIRED |
| HWB-T-021 | HWB-FR-007, HWB-TR-005 | Calibrated sources and DMM | Sweep normal, open, reverse and miswire cases | Transfer/error/fault behaviour meets final limits | HIL | Energy-limited sources | HARDWARE REQUIRED |
| HWB-T-022 | HWB-FR-008, HWB-TR-004 | Custom PCB and logic analyzer | Command safe no-load duty sweep on all eight channels | 20 kHz and requested duty on all channels; safe reset low | HIL | Logic-only; no power loads | HARDWARE REQUIRED |
| HWB-T-023 | HWB-FR-009, HWB-TR-002 | Two external CAN nodes and qualified cabling | Normal, termination, error-passive, bus-off and recovery tests | Protocol and local fail-safe satisfy CAN plans | HIL | No actuators | HARDWARE REQUIRED |
| HWB-T-024 | HWB-FR-010, HWB-TR-003 | RS-485 peer and scope | Modbus framing, DE timing, open/short/reversed pair tests | Valid RTU traffic and fail-safe receive behaviour | HIL | Isolated bench setup | HARDWARE REQUIRED |
| HWB-T-025 | HWB-FR-011 | Assembled board and USB host | Enumerate, reset, disconnect/reconnect and UART stress | Self-powered enumeration without back-power; diagnostics stable | HIL | No loads | HARDWARE REQUIRED |
| HWB-T-026 | HWB-FR-012 | F-RAM and NOR populated | Identity, read/write, persistence, staged-image and recovery tests | Exact IDs accepted and complete storage workflows pass | HIL | Use disposable test records/images | HARDWARE REQUIRED |
| HWB-T-027 | HWB-SR-009, HWB-SR-010 | Routed PCB and final enclosure requirements | Clearance/creepage and insulation review | Meets selected system standard with evidence | Compliance review | High-voltage testing by qualified lab | NOT RUN |
| HWB-T-028 | All safety requirements | Production-intent assembly | ESD, EFT, surge, RF, emissions, thermal and brownout campaign | No unsafe output and limits met | Accredited/pre-compliance HIL | Qualified lab and fixtures | HARDWARE REQUIRED |
| HWB-T-029 | Acceptance 6 | Schematic review complete | User creates VET6 CubeMX profile from checklist and regenerates | No conflicts; safe initial levels; generated diff reviewed | Manual / build | Do not hand-edit generated GPIO | USER ACTION REQUIRED LATER |
| HWB-T-030 | HWB-FR-003, HWB-FR-016 to HWB-FR-018 | Assembled custom PCB and programmable loads available | Measure all rails at min/nom/max 24 V, maximum modeled traffic and qualified ambient limits | Rails remain in tolerance; buck, LDO and isolated converters stay within derated electrical and thermal limits | HIL | Power-limited bench setup | HARDWARE REQUIRED |

## Required Evidence

- Manufacturer datasheet revision links and reviewed pin tables.
- Dated DigiKey inventory/pricing snapshot.
- Exact build/test commands and raw CTest output.
- ELF memory spans and layout-gate output.
- Unique ST-Link serial, target ID and UART transcript for target work.
- Schematics, ERC report, netlist pin audit, PCB DRC and isolation review.
- Logic-analyzer/scope/DMM/thermal evidence for every HIL interface.
- Failure analysis for every failed or blocked item.
