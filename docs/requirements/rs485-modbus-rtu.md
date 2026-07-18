# RS-485 / Modbus RTU Requirements

## Document Status

Status: IMPLEMENTED; EXTERNAL RS-485 HIL PENDING

Target: STM32F446RET6 cooperative main loop

Initial role: read-only Modbus RTU server

Current development profile: USART3 on PC10/PC11, PC12 direction control,
TIM2 1 MHz time base

## Problem Statement

The product requires an industrial half-duplex RS-485 interface using Modbus
RTU. The current firmware has no USART3 configuration, physical-layer service,
RTU framing, CRC validation, exception handling, or stable register map.

The first implementation must establish a deterministic and fail-safe server
without creating a second remote actuation path. CAN currently owns the only
remote control lease. A Modbus write path would require an explicit
cross-transport control-authority design and is therefore not silently added.

## Scope

### In scope

- USART3/PC10/PC11 and GPIO PC12 allocation review.
- TIM2 free-running 1 MHz frame-timing source.
- Fixed-capacity, HAL-independent Modbus RTU server core.
- Non-blocking RS-485 USART adapter with interrupt-driven RX/TX.
- CRC-16/Modbus validation and RTU silent-interval enforcement.
- Server address 1 and broadcast/foreign-address behavior.
- Function 0x03 Read Holding Registers.
- Function 0x04 Read Input Registers.
- Standard exception responses.
- Stable read-only register map for configuration and live status.
- Saturating diagnostic counters and read-only UART status.
- Host tests and safe target diagnostics.
- Preliminary isolated RS-485 physical-layer and procurement baseline.

### Out of scope

- Modbus client/master behavior.
- Coils or write functions 0x05, 0x06, 0x0F, or 0x10.
- RUN, fault clear, PWM, or digital-output control over Modbus.
- Runtime address/baud changes before FRAM configuration exists.
- Modbus ASCII or Modbus TCP.
- Claiming external-bus conformance without a transceiver and second node.
- Final PCB creepage, surge class, connector, shield, grounding, or isolation
  approval.

## Hardware Requirements

### MB-HR-001 — Fixed peripheral and pins

The baseline shall use USART3_TX on PC10 AF7, USART3_RX on PC11 AF7, and one
active-high combined DE/nRE GPIO on PC12. These assignments shall not conflict
with TIM8, CAN1, USART2, SPI2, SWD, or future protected I/O.

### MB-HR-002 — Dedicated timing resource

TIM2 shall run as an internal, unsigned 32-bit, 1 MHz free-running counter.
No TIM2 channel pin or interrupt is required.

### MB-HR-003 — Reset-safe direction

PC12 Low shall mean transmitter disabled and receiver enabled. The future PCB
shall include an external pull-down so reset, unpowered MCU, and high-impedance
states cannot enable the RS-485 driver.

### MB-HR-004 — Galvanic isolation baseline

The preliminary custom-PCB baseline shall use an isolated half-duplex
transceiver and an isolated bus-side supply. Logic ground and field-side
RS-485 reference shall not be joined across the isolation barrier.

### MB-HR-005 — Field protection

A/B shall use a reviewed RS-485 TVS network placed at the connector. The PCB
shall provide an optional common-mode choke footprint, controlled termination,
and a field reference terminal. Protection shall be coordinated with the
transceiver absolute maximum ratings and required surge level.

### MB-HR-006 — Termination and bias ownership

The PCB shall provide switchable 120-ohm termination. Bias components shall be
optional and populated at only one approved bus location. Receiver internal
failsafe does not authorize arbitrary bias networks at every node.

### MB-HR-007 — Procurement gate

Every production BOM item shall be active and available from an authorized
distributor at schematic freeze and again immediately before procurement.
Time-stamped availability evidence shall be recorded. A part that is obsolete,
not recommended for new designs, marketplace-only, or unavailable shall not be
approved without a reviewed replacement.

### MB-HR-008 — No direct field connection

RS-485 A, B, shield, and field reference shall never connect directly to an
STM32 pin or logic ground without the reviewed transceiver/isolation network.

## Functional Requirements

### MB-FR-001 — Server identity

The initial server address shall be 1. Valid individual addresses are 1 through
247. Address 0 is broadcast and shall never produce a response.

### MB-FR-002 — Serial profile

The frozen development profile shall be 38400 baud, eight data bits, even
parity, and one stop bit. STM32 USART configuration therefore uses a 9-bit word
length with parity enabled.

### MB-FR-003 — RTU ADU capacity

The server shall accept at most 256 bytes including address and CRC. It shall
use fixed static buffers and reject an overflow without memory corruption.

### MB-FR-004 — CRC

Frames shall use CRC-16/Modbus, polynomial 0xA001, initial value 0xFFFF. The
low CRC byte is transmitted first. CRC failure shall not call the register map
and shall not produce a response.

### MB-FR-005 — Frame timing

At 38400 baud, the implementation shall use the Modbus-recommended fixed
750 microsecond inter-character limit and 1750 microsecond inter-frame silent
interval. Comparisons shall use unsigned subtraction and tolerate TIM2 wrap.

### MB-FR-006 — Gap violation

A gap greater than 750 microseconds but shorter than 1750 microseconds inside a
frame shall invalidate that frame. Bytes shall be discarded until a complete
1750 microsecond silent interval is observed.

### MB-FR-007 — Address filtering

Frames for other unit addresses shall be ignored without a response. Broadcast
frames shall be counted and ignored because this release supports no writes.

### MB-FR-008 — Supported functions

Functions 0x03 and 0x04 shall support quantities 1 through 125 registers.
Requests shall have an exact eight-byte RTU length.

### MB-FR-009 — Exceptions

The server shall return:

- 0x01 Illegal Function for unsupported addressed functions;
- 0x02 Illegal Data Address for a range outside the frozen map;
- 0x03 Illegal Data Value for malformed length or quantity;
- 0x04 Server Device Failure when a valid mapped snapshot cannot be obtained.

### MB-FR-010 — Register encoding

Register bytes shall use Modbus big-endian order. A 32-bit value occupies two
consecutive registers, high word first. Internal C enum values shall be mapped
explicitly rather than cast onto the wire.

### MB-FR-011 — Read-only policy

No valid or invalid Modbus frame may modify system state, faults, requested
outputs, PWM duty, calibration, configuration, or persistent data in this
release.

### MB-FR-012 — Response retention

A response shall remain pending until the physical service accepts a complete
copy for transmission. Queue/transmit-start failure shall not silently discard
the response.

### MB-FR-013 — One request at a time

While a response is pending or transmitting, a new request shall be rejected
and counted. The physical service shall abort receive before asserting the
combined DE/nRE signal and shall not re-arm receive until transmission ends.
No dynamic queue or reentrant register callback is permitted.

### MB-FR-014 — Diagnostics

Diagnostics shall expose at least received bytes, completed frames, addressed
frames, foreign/broadcast frames, CRC errors, length/value errors, gap errors,
overflow, busy drops, exceptions, responses, UART errors, RX overruns, TX start
failures, and direction-safe recoveries. Counters shall saturate.

### MB-FR-015 — Stable map

The map in `docs/modbus-register-map.md` is version 1.0. Unknown or partially
overlapping ranges shall return Illegal Data Address rather than partial data.

## Safety Requirements

### MB-SR-001 — Receive default

Initialization and every recovery path shall command PC12 Low before starting
or restarting UART receive.

### MB-SR-002 — Bounded ISR

USART ISR callbacks may copy one byte/timestamp, update bounded indices and
counters, force direction Low, and publish flags. CRC, parsing, register reads,
formatting, faults, CAN, and state changes remain in main context.

### MB-SR-003 — TX direction

The service shall assert direction, wait at least 5 microseconds, then start
interrupt-driven transmit. It shall deassert direction immediately after the
UART transmission-complete event, not merely after the final byte enters the
data register.

### MB-SR-004 — Failure-safe direction

Initialization failure, UART error, TX start failure, timeout, and explicit
shutdown shall synchronously command direction Low.

### MB-SR-005 — Corrupt traffic isolation

CRC failure, overflow, timing violation, foreign address, broadcast, unsupported
function, or invalid register range shall not alter application state.

### MB-SR-006 — Diagnostic non-actuation

Target diagnostics shall not enter RUNNING, clear a real fault, or set any
nonzero PWM/digital output.

## Timing and Resource Requirements

- USART: 38400 8E1, interrupt-driven, no DMA in this profile.
- TIM2: 1 MHz, 32-bit polling counter, no interrupt.
- t1.5: 750 microseconds; t3.5: 1750 microseconds.
- DE setup: at least 5 microseconds before TX start.
- Maximum ADU: 256 bytes; maximum read response: 255 bytes.
- No heap, recursion, `HAL_Delay()`, busy wait, or unbounded loop.
- Main-loop work is bounded by one ADU and at most 125 register reads.

## Failure Behavior

| Failure | Required behavior |
|---|---|
| Invalid core configuration | Not ready; no response |
| USART/TIM2 init unavailable | Service not ready; direction Low |
| RX ring overflow | Drop current frame; discard to silence; count |
| Inter-character violation | Drop current frame; discard to silence; count |
| CRC/length error | No application access and no response |
| Unsupported addressed function | Exception 0x01 |
| Invalid register range/value | Exception 0x02/0x03 |
| Snapshot failure | Exception 0x04 |
| TX start/error | Direction Low; response retained or failure counted |
| New request while busy | Reject/count; never overwrite pending response |

## Interfaces

```text
USART3 IRQ / HAL callbacks
  -> Rs485Service fixed RX event ring
  -> ModbusApplication bounded scheduling bridge
  -> ModbusRtuServer_ReceiveByte()
  -> silent-interval/CRC/function validation
  -> ModbusRegisterMap read-only callbacks
  -> retained response
  -> Rs485Service non-blocking TX with PC12 direction
```

## Acceptance Criteria

1. Requirements, design, map, code, and tests use the same 38400 8E1 profile.
2. CubeMX-generated USART3/TIM2/PC12 changes match the approved checklist.
3. Core and register-map host tests pass with warnings as errors.
4. Existing host regression and clean ARM build pass.
5. Target boots with direction Low and all controlled outputs zero.
6. Physical timing and two-node communication remain HIL REQUIRED until the
   transceiver hardware exists.
7. The Git `main` branch is not modified and no write-capable Modbus path
   exists.

## Assumptions and Open Questions

- Runtime-configuration schema 1 supplies a startup-only unit address in the
  range 1–247. The direct profile defaults to 1 when F-RAM is unavailable.
  The 38400 8E1 serial profile remains fixed by the reviewed CubeMX setup.
- A/B naming shall be verified against connector polarity at schematic review;
  vendor A/B conventions are not inferred from signal names alone.
- Shield/chassis termination and field reference grounding require enclosure
  and system-ground decisions.
- A future write phase requires shared control authority across CAN and Modbus.
