# External CAN Interface Design

## Design Status

Status: IMPLEMENTED; HOST AND INTERNAL-LOOPBACK VERIFIED

## Architecture Position

```text
STM32F446RE CAN1 (PB9 TX / PB8 RX)
        |
        | 3.3 V logic domain
        v
TI ISO1042DW isolation barrier
        |
        | isolated 5 V CAN domain
        v
protection / optional choke / selectable termination
        |
        v
CANH / CANL / isolated CAN reference / shield strategy
```

Software flow:

```text
CubeMX-generated MX_CAN1_Init
        |
        v
CanService_Init(configuration)
        +--> validate generated mode and policy
        +--> LOOPBACK: accept-all filter
        +--> NORMAL: exact standard-data request ID-list filter
        +--> HAL_CAN_Start
        |
        v
CanService_Process
        +--> observe ESR
        +--> BUS_OFF -> not operational
        +--> hardware ABOM exit
        +--> 1000 ms stable recovery holdoff
        +--> operational
        |
        v
CanDispatcher (only RX FIFO consumer)
        |
        v
CanProtocol / CanTelemetry / safe-output path
```

## Hardware Decision

The custom-PCB baseline is TI ISO1042DW plus an isolated 3.3 V-to-5 V supply
based initially on RECOM R1SX-3.305/H and its R-REF03-CAN1 reference design.

Reasons:

- VCC1 directly supports the STM32 3.3 V logic domain.
- The isolated bus side uses 5 V for CAN noise margin.
- The device supports classic CAN well above the required 500 kbit/s.
- ±70 V bus-fault and ±30 V common-mode specifications provide a strong
  physical-layer baseline.
- Wide-body isolation simplifies barrier inspection during PCB review.
- No standby or enable GPIO is required, so the frozen MCU pin plan does not
  gain another assignment.
- TXD dominant timeout and ideal-passive unpowered behavior reduce, but do not
  eliminate, system fault risks.

The non-isolated TCAN1042HGV-Q1 remains a possible development-adapter option,
not the custom-PCB baseline. Changing to it would require a reviewed STB policy
and potentially another GPIO assignment.

## Package-Level Pin Audit Consequences

DS10693 Rev 11 establishes the following LQFP64-specific constraints:

- PB8 is CAN1_RX on AF9 and PB9 is CAN1_TX on AF9.
- PB11 is not bonded; VCAP_1 occupies the package resource used at that position.
- VCAP_2 is not bonded; one regulator capacitor is used as specified for a
  one-VCAP package.
- A separate VDDUSB pin is not bonded and is internally connected to VDD.
- PA11, PA12, PB14, and PB15 remain in the USB-related I/O supply domain.
- PDR_ON is not bonded; the internal reset supervisor remains enabled.

The detailed allocation audit is in `docs/io/stm32f446re-pin-audit.md`.

## Ownership

- STM32CubeMX owns CAN mode, bit timing, automatic bus-off, automatic
  retransmission, PB8/PB9 alternate-function setup, and generated initialization.
- `CanService` owns service configuration validation, hardware filters,
  transmit/receive access, hardware-error observation, and recovery state.
- `CanDispatcher` is the only application receive-FIFO consumer.
- `CanProtocol` owns lease invalidation and immediate safe-output consequences
  when the service reports a new bus-off entry.
- `CanTelemetry` owns best-effort event publication after communication returns.
- Diagnostics observe state and counters but never bypass service ownership.

## Public API

```c
#define CAN_SERVICE_DEFAULT_RECOVERY_HOLDOFF_MS 1000U

typedef enum
{
    CAN_SERVICE_MODE_UNSUPPORTED = 0,
    CAN_SERVICE_MODE_INTERNAL_LOOPBACK,
    CAN_SERVICE_MODE_NORMAL
} CanServiceMode;

typedef enum
{
    CAN_SERVICE_RECOVERY_NOT_INITIALIZED = 0,
    CAN_SERVICE_RECOVERY_OPERATIONAL,
    CAN_SERVICE_RECOVERY_BUS_OFF,
    CAN_SERVICE_RECOVERY_HOLDOFF
} CanServiceRecoveryState;

typedef struct
{
    uint16_t normal_mode_standard_ids[3];
    uint32_t recovery_holdoff_ms;
} CanServiceConfiguration;

bool CanService_Init(const CanServiceConfiguration *configuration);
void CanService_Process(void);
bool CanService_IsReady(void);
CanServiceMode CanService_GetMode(void);
```

The existing send, receive, and diagnostic snapshot APIs remain non-blocking.

## Mode Validation

`CanService_Init()` reads the configuration produced by `MX_CAN1_Init()`:

| Generated mode | Required policy | Result |
|---|---|---|
| `CAN_MODE_LOOPBACK` | Existing development settings | Accept |
| `CAN_MODE_NORMAL` | AutoBusOff ENABLE, AutoRetransmission ENABLE | Accept |
| Silent | Not in scope | Reject |
| Silent loopback | Not in scope | Reject |
| Unknown value | Invalid | Reject |

The service does not change `hcan1.Init.Mode`, PB8/PB9 GPIO registers, bit
timing, ABOM, or retransmission policy. A future CubeMX normal-mode generation
must supply the approved settings.

## Hardware Filter Design

### Internal loopback

Filter bank 0 uses a zero identifier and zero mask. Raw and protocol
diagnostics therefore receive request, response, telemetry, event, and
diagnostic IDs transmitted by the same bxCAN peripheral.

### Normal mode

Filter bank 0 uses a 16-bit identifier-list filter for three 11-bit standard
data frames. The fourth entry duplicates the normal control request:

```text
FilterIdHigh     = control_request_id << 5
FilterIdLow      = update_control_request_id << 5
FilterMaskIdHigh = update_data_request_id << 5
FilterMaskIdLow  = control_request_id << 5
```

In 16-bit list mode the shifted entries encode standard IDE and data RTR. The
service also rejects any remote frame returned by HAL before dispatch. External
or remote frames and transmitted telemetry IDs are not admitted to FIFO0.

## Recovery State Machine

```text
NOT_INITIALIZED
      |
      | valid configuration, filter and HAL start
      v
OPERATIONAL
      |
      | ESR.BOFF set
      v
BUS_OFF
      |
      | ABOM clears BOFF after the bxCAN recovery sequence
      v
RECOVERY_HOLDOFF
      |
      | 1000 ms continuously free of warning/passive/bus-off
      v
OPERATIONAL
```

Any new warning, passive, or bus-off indication during the holdoff clears the
stable timer. A new bus-off returns directly to BUS_OFF. Unsigned tick
subtraction makes the holdoff correct across tick wraparound.

`CanService_IsReady()` means operational, not merely initialized. Send and
receive calls return immediately while non-operational and increment distinct
saturating suppression counters.

## Bus-Off Safety Call Flow

```text
CanService_Process / GetDiagnostics observes new bus-off entry
  -> CanProtocol_Process sees bus_off_entries advance
  -> CanControlLease_ForceInvalidate
  -> PwmControl_ForceSafeOff
       requested duty = 0 for all channels
       applied duty = 0 for all channels
       CCR = 0 for all configured channels
  -> RUNNING requests STANDBY
  -> response cache invalidated
```

Recovery only restores transport readiness. It does not restore ownership,
RUNNING, PWM duty, or cached command authority.

## Initialization and Main-Loop Order

```text
MX_CAN1_Init
  -> CanService_Init
  -> CanProtocol_Init
  -> CanTelemetry_Init
  -> CanDispatcher_Init

main loop:
  -> safety and analog processing
  -> CanService_Process
  -> CanDispatcher_Process
  -> diagnostics
  -> CanProtocol_Process
  -> CanTelemetry_Process
  -> UART commands
  -> output safe-state enforcement
  -> watchdog
```

Updating the service before dispatch ensures a newly observed bus-off prevents
command processing in that same loop iteration.

## Diagnostics

The service snapshot adds:

- active mode;
- recovery state;
- initialized versus operational state;
- completed recovery count;
- recovery-interruption count;
- suppressed transmit and receive counts.

UART startup derives its mode string from the service. UART `t` reports mode,
recovery state, live REC/TEC flags, and the new counters.

The raw and protocol self-loopback suites check the service mode before
transmission. They return the existing service-not-ready result in NORMAL mode
because self-echo is unavailable and diagnostic requests must not be injected
onto a real bus as if it were an internal test fixture.

## Concurrency and Resource Limits

- Cooperative main loop; no new ISR business logic.
- No dynamic allocation.
- One fixed configuration structure.
- One bxCAN 16-bit list filter bank for the three normal-mode request IDs.
- At most one receive is dispatched per main-loop iteration.
- Counters saturate at `UINT32_MAX`.
- No blocking wait for ABOM or the recovery holdoff.

## CubeMX Normal-Mode Gate

No CubeMX change is required for the current single-board implementation. When
external hardware becomes available, the user must generate these changes:

1. Keep CAN1 RX PB8 and TX PB9, AF9.
2. Keep 500 kbit/s: prescaler 6, BS1 11 TQ, BS2 2 TQ, SJW 1 TQ at 42 MHz APB1.
3. Change CAN mode from Loopback to Normal.
4. Enable Automatic Bus-Off Management.
5. Enable Automatic Retransmission.
6. Keep Time Triggered Mode, Auto Wake-Up, FIFO Locked Mode, and Transmit FIFO
   Priority disabled unless a later requirement changes them.
7. Run CubeMX conflict checking and generate code; do not hand-edit GPIO.
8. Return the generated diff for audit before flashing normal mode.

## Rejected Alternatives

### Hand-edit generated CAN mode

Rejected. It would make `.ioc` and generated `can.c` disagree and violate the
project's CubeMX ownership rule.

### Use a non-isolated transceiver on the custom PCB

Rejected as the baseline because the industrial installation and ground
potential are not yet controlled. It remains acceptable for a clearly labeled
bench adapter after separate review.

### Allocate a transceiver standby GPIO now

Rejected because ISO1042 does not require it and every added pin must justify a
package-level conflict. Recessive TXD bias provides the reset-state policy.

### Accept every frame in normal mode

Rejected because unrelated bus traffic could consume dispatcher capacity and
make command latency dependent on other nodes.

### Immediately resume application traffic when BOFF clears

Rejected because a flapping or marginal bus should not immediately regain
remote-control command processing. The fixed holdoff is bounded and
non-blocking.
