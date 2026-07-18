# RS-485 / Modbus RTU Design

## Status and Scope

Status: IMPLEMENTED; EXTERNAL RS-485 HIL PENDING

This design implements a read-only Modbus RTU server. It deliberately excludes
remote actuation until CAN and Modbus can share one explicit control authority.

## Architecture Position

```text
USART3 IRQ + TIM2 timestamp
        |
        v
Rs485Service
  - one-byte interrupt RX
  - fixed SPSC event ring
  - PC12 DE/nRE state machine
  - interrupt TX and error recovery
        |
        v
ModbusApplication
  - bounded event drain
  - overflow ordering
  - retained-response handoff
        |
        v
ModbusRtuServer
  - RTU timing and frame state
  - CRC/address/function validation
  - bounded response retention
        |
        v
ModbusRegisterMap
  - explicit stable wire codes
  - read-only application snapshots
```

USART2 remains the diagnostic console. CAN Dispatcher ownership is unchanged.

## Ownership

| Resource/state | Owner |
|---|---|
| USART3 and its HAL callbacks | `Rs485Service` |
| PC12 DE/nRE GPIO | `Rs485Service` |
| TIM2 microsecond timestamp | `Rs485Service` read-only counter API |
| RX event ring and TX buffer | `Rs485Service` |
| Transport/core scheduling and response handoff | `ModbusApplication` |
| RTU frame buffer/state/CRC | `ModbusRtuServer` |
| Register addresses and wire codes | `ModbusRegisterMap` |
| Application state/fault/output data | Existing application owners |

## Frozen CubeMX Profile

USART3:

- asynchronous TX/RX on PC10/PC11 AF7;
- 38400 baud;
- 9-bit word length, even parity, one stop bit;
- no flow control, oversampling 16;
- USART3 global interrupt enabled;
- no hardware RS-485 DE mode.

PC12:

- GPIO output labelled `RS485_DE_RE`;
- push-pull, no pull, low speed;
- initial Low.

TIM2:

- internal clock, APB1 timer clock 84 MHz;
- prescaler 83, up counter, period 0xFFFFFFFF;
- no channel and no interrupt.

The user generates these files through CubeMX. Application code does not
hand-write GPIO alternate-function or clock configuration.

## ModbusRtuServer Public API

```c
bool ModbusRtuServer_Init(
    const ModbusRtuServerConfiguration *configuration);

void ModbusRtuServer_ReceiveByte(
    uint8_t byte,
    uint32_t timestamp_us);

void ModbusRtuServer_Process(uint32_t now_us);

bool ModbusRtuServer_GetPendingResponse(
    const uint8_t **data,
    uint16_t *length);

void ModbusRtuServer_AcknowledgeResponse(void);

bool ModbusRtuServer_GetSnapshot(
    ModbusRtuServerSnapshot *snapshot);
```

Configuration copies the unit address, t1.5/t3.5 values, and two bounded
register-read callbacks. No HAL type enters this API.

## ModbusApplication Bridge

`ModbusApplication_InitWithUnitAddress()` applies the validated startup unit,
starts the physical service, configures the frozen server callbacks, and shuts
the service down if protocol initialization fails. `ModbusApplication_Init()`
remains the unit-1 compatibility wrapper used by baseline tests.
`ModbusApplication_Process()` performs at most one physical ring capacity of
receive work per main-loop call. It drains all older queued events before
publishing a latched overflow timestamp, preserving event chronology across
the ISR/main boundary.

After RTU processing, a pending response is acknowledged only when
`Rs485Service_QueueTransmit()` has copied the complete ADU. A busy or rejected
physical queue therefore leaves the core response intact for the next loop.

## Core Receive State Machine

```text
IDLE
  -- byte --> RECEIVING

RECEIVING
  -- next byte within t1.5 --> append
  -- gap > t1.5 and < t3.5 --> DISCARD_UNTIL_SILENCE
  -- no byte for t3.5 --> validate/dispatch, then IDLE
  -- capacity exceeded --> DISCARD_UNTIL_SILENCE

DISCARD_UNTIL_SILENCE
  -- byte before t3.5 --> remain/discard
  -- byte after t3.5 --> begin a new frame
  -- process sees t3.5 --> IDLE
```

All time comparisons use unsigned 32-bit subtraction. The maximum measured
interval is far below half the TIM2 wrap period.

## Validation and Dispatch Order

1. Verify minimum and function-specific length.
2. Verify CRC.
3. Ignore foreign and broadcast addresses.
4. Reject if a response is already pending.
5. Validate supported function and exact request fields.
6. Validate quantity and complete register range.
7. Invoke the read-only register callback.
8. Build response or standard exception.
9. Append CRC low byte then high byte.

No register callback runs for a corrupt, foreign, or broadcast frame.

## Response Retention

The core owns one 256-byte response buffer. `GetPendingResponse()` returns a
read-only pointer. The response remains valid until `AcknowledgeResponse()` is
called after `Rs485Service` successfully copies the complete response into its
TX buffer. A transient physical-service busy condition therefore cannot lose
an already executed request response.

## Rs485Service Design

### RX

Initialization commands DE/nRE Low, starts TIM2, and arms one-byte
`HAL_UART_Receive_IT()`. Each USART3 RX callback reads TIM2, pushes one
byte/timestamp into a fixed single-producer/single-consumer ring, and re-arms
receive. Main drains the ring and calls the core.

If the ring is full, ISR sets an overflow flag and increments a saturating
counter. While that flag remains latched, later ISR bytes are discarded even
if the main loop creates ring space. Main drains the older events first and
then instructs the core to discard until silence. No byte overwrites an unread
event and no post-overflow timestamp is delivered ahead of the loss marker.

### TX

```text
RX_ACTIVE
  -- queue response --> DE_SETUP (PC12 High, timestamp captured)

DE_SETUP
  -- >= 5 us --> HAL_UART_Transmit_IT(), TX_ACTIVE
  -- HAL reject --> PC12 Low, TX_FAILED

TX_ACTIVE
  -- UART TC callback --> PC12 Low, TX_COMPLETE flag
  -- UART error --> PC12 Low, TX_FAILED flag

TX_COMPLETE / TX_FAILED
  -- Process --> re-arm receive as required, RX_ACTIVE
```

PC12 is deasserted in the completion/error callback because delaying it until a
later main-loop iteration could hold the shared bus active and collide with the
client. The ISR operation is one bounded GPIO write plus flag/counter updates.

## Register Map

`docs/modbus-register-map.md` is the wire authority. Version 1.0 exposes only
configuration and read-only live state. Internal enums are converted through
switch statements. A request must lie wholly inside one defined contiguous
range.

## Initialization Order

```text
MX_GPIO_Init()
MX_TIM2_Init()
MX_USART3_UART_Init()
existing application owners
ModbusApplication_Init()
  -> Rs485Service_Init()
  -> ModbusRtuServer_Init()
```

Direction Low is established by generated GPIO initialization before USART3
interrupt reception begins.

## Main-Loop Order

```text
existing safety/input/analog/output processing
ModbusApplication_Process()
  -> Rs485Service_Process()
  -> bounded RX-event drain
  -> ModbusRtuServer_Process(now_us)
  -> retained response queue/acknowledge
watchdog refresh
```

The final exact order is reviewed against current `main.c` after CubeMX
generation. No blocking wait is inserted.

## Concurrency

- UART callbacks are the only producer of RX events.
- Main is the only consumer and the only context touching RTU state.
- TX completion/error flags are volatile and taken in a bounded critical
  section if a multi-field transfer is required.
- Register callbacks run only in main.
- No UART console call occurs from ISR.

## Resource Limits

- RTU RX frame: 256 bytes.
- RTU response: 256 bytes.
- Physical TX copy: 256 bytes.
- RX event ring: fixed power-of-two capacity selected during implementation.
- One pending request/response; no heap or linked list.
- Maximum register quantity: 125.

## Error Handling

| Error | Core/service response |
|---|---|
| CRC or timing | Drop silently and count |
| Foreign/broadcast | Ignore and count |
| Unsupported function | Exception 0x01 |
| Bad address/value | Exception 0x02/0x03 |
| Snapshot failure | Exception 0x04 |
| RX overflow | Discard until silence |
| UART error | Direction Low, recover receive |
| TX start failure | Direction Low, report failure |
| Response already pending | Drop/count new request |

## Diagnostics

UART command `m` shall print only readiness, serial profile, direction/TX
state, core framing counters, UART errors, and overflow counters. It shall not
inject frames or alter application state.

## Rejected Alternatives

- Modbus writes in the first release: would bypass cross-transport ownership.
- USART2 reuse: conflicts with the diagnostic console.
- HAL tick framing: insufficient resolution for fixed 750/1750 us intervals.
- Busy-wait DE timing: violates cooperative scheduling.
- Hardware automatic DE only: does not also control active-low receiver enable
  and complicates reset-safe combined direction ownership.
- DMA in the initial profile: interrupt load at 38400 baud is bounded and the
  simpler one-byte ring is easier to verify. DMA may be reconsidered only with
  measured need.
- Integrated-power ISOW1412 baseline: current selected orderable variant was
  observed out of stock during this review.
