# Industrial Analog Input Platform Design

## Status and Scope

Status: IMPLEMENTED; DEVELOPMENT PA0 PROFILE VERIFIED; CUSTOM TWO-CHANNEL
SOFTWARE VERIFIED; CUSTOM CUBEMX/HIL OPEN

This design introduces a HAL-independent two-channel `AnalogInputBank` and a
profile-selected `AnalogMonitor` adapter. The development profile retains the
interrupt-driven ADC1_IN0 path. The custom profile implements the bounded
two-rank ADC1 DMA path for ADC1_IN0/IN1, but it does not configure PA1 itself or
claim physical accuracy before the user-generated CubeMX profile and HIL.

## Architecture Position

```text
ADC1 IRQ / HAL callback
        |
        v
AnalogMonitor selected-profile adapter
  - pending raw sample or ordered DMA pair
  - acquisition scheduler/counters
  - channel-zero fault policy
        |
        v
AnalogInputBank
  - fixed configuration and filters
  - calibration and range confirmation
  - freshness and snapshots
        |
        +--> UART read-only diagnostics
        +--> existing channel-zero CAN protocol/telemetry
        +--> FaultManager
```

The bank does not include STM32 HAL, `FaultManager`, UART, CAN, or state headers.

## Ownership

| Resource/state | Owner |
|---|---|
| ADC1 peripheral and HAL callbacks | `AnalogMonitor` |
| Pending ISR sample and busy state | `AnalogMonitor` |
| Per-channel filter/calibration/freshness/range | `AnalogInputBank` |
| Latched system fault | `FaultManager` |
| Channel-zero CAN encoding | `CanProtocol` / `CanTelemetry` |
| PA0/PA1 generation | CubeMX, operated by the user |

## Public Bank API

```c
bool AnalogInputBank_Init(
    const AnalogInputBankConfiguration *configuration,
    uint32_t now_ms);

bool AnalogInputBank_SubmitSample(
    uint8_t channel,
    uint16_t raw_value,
    uint32_t now_ms);

void AnalogInputBank_Process(uint32_t now_ms);
uint8_t AnalogInputBank_GetChannelCount(void);

bool AnalogInputBank_GetChannelSnapshot(
    uint8_t channel,
    AnalogInputChannelSnapshot *snapshot);

bool AnalogInputBank_IsChannelNormal(uint8_t channel);
```

String helpers provide stable English unit and state names.

## Data Model

```text
ANALOG_INPUT_BANK_MAX_CHANNELS = 2
ANALOG_INPUT_FILTER_WINDOW_SIZE = 16
```

Each channel owns immutable copied configuration, a 16-entry `uint16_t` ring,
`uint32_t` running sum, filter indices, last accepted timestamp, public and
candidate range states, validity/ever-valid flags, and saturating counters.

Configuration fields are:

```c
typedef struct
{
    AnalogInputUnit unit;
    uint16_t adc_max_raw;
    uint32_t gain_numerator;
    uint32_t gain_denominator;
    int32_t offset;
    int32_t normal_min;
    int32_t normal_max;
    uint32_t confirmation_ms;
    uint32_t stale_timeout_ms;
} AnalogInputChannelConfiguration;
```

Calibration uses 64-bit intermediate arithmetic and saturates to `int32_t`.

## Channel State Machine

```text
INITIALIZING / STALE
  -- 16 fresh samples --> NORMAL + valid

NORMAL
  -- under for confirmation --> UNDER_RANGE
  -- over for confirmation  --> OVER_RANGE
  -- freshness timeout      --> STALE + invalid + filter reset

UNDER_RANGE / OVER_RANGE
  -- normal                 --> NORMAL immediately
  -- opposite abnormal      --> restart confirmation
  -- freshness timeout      --> STALE + invalid + filter reset

STALE
  -- 1..15 samples          --> INITIALIZING + invalid
  -- 16th fresh sample      --> NORMAL + valid
```

An abnormal value at first validity starts a candidate; public state remains
normal until confirmation, preserving existing debounce semantics.

## Sample Flow

`SubmitSample()` performs bounded work:

1. Validate channel and raw range.
2. Move stale recovery to initializing.
3. Update one ring entry and running sum.
4. Publish latest/filtered raw and calibrated engineering value.
5. On a full window, publish validity and update range confirmation.
6. Store timestamp and increment the accepted counter.

Rejected samples do not change the filter or freshness timestamp.

## Freshness Processing

`Process(now_ms)` checks at most two channels with unsigned tick subtraction.
On the first timeout it publishes stale/invalid, resets ring and candidate state,
increments the stale counter once, and preserves `ever_valid` and diagnostics.
Repeated calls while stale are idempotent.

## Development AnalogMonitor Adapter

The current adapter uses channel zero and maps the bank back into the legacy
snapshot. `ANALOG_RANGE_STALE` is added; existing CAN helpers encode both stale
and initializing as not valid.

Current channel configuration:

```text
raw maximum      4095
scale            3300 / 4095 millivolts
normal window    500 .. 2800 mV inclusive
confirmation     100 ms
stale timeout    100 ms
request period   10 ms
```

### Acquisition flow

- When due and idle, set busy before `HAL_ADC_Start_IT()`.
- A rejected start clears busy, increments a counter, and waits one period.
- ADC1 completion copies raw data, publishes the pending flag, and clears busy.
- ADC error clears busy and increments its counter.
- Main atomically takes the pending sample and submits it to the bank.

### Fault policy

Channel zero retains under/over faults. If it was ever valid and then becomes
stale, the adapter requests `FAULT_ANALOG_MEASUREMENT_INVALID`. Startup
invalidity alone does not request that fault. All three faults clear only after
channel zero is valid and normal.

## Custom Two-Channel Adapter

When `INDUSTRIAL_CUSTOM_BOARD=1`, one software-triggered two-rank ADC1 sequence
runs every 10 ms using a fixed two-halfword normal-mode DMA buffer. DMA
completion copies the PA0/PA1 pair into one bounded pending record; main takes
that record in a short interrupt-disabled section and submits both samples with
one timestamp. A pending overwrite, HAL start rejection, wrong sequence length,
or ADC error is counted without filtering or fault work in the ISR.

PA1, ADC scan/ranks, DMA stream/width/mode, and NVIC remain CubeMX-owned. The
application validates the generated handle shape but does not hand-write those
settings. The final review still must inspect the generated `.ioc`, `adc.c`,
`dma.c`, MSP/IRQ code, rank order, and priorities before a custom ARM image is
accepted.

## CAN Compatibility

- Protocol version remains `0x10`.
- GET_ANALOG and periodic analog telemetry remain channel zero.
- Measurement-invalid maps to existing `CAN_PROTOCOL_FAULT_INTERNAL_MONITOR`.
- A channel-one message requires a separate protocol freeze.

## Initialization and Processing Order

```text
MX_ADC1_Init()
FaultManager_Init()
AnalogMonitor_Init()
...
main loop -> AnalogMonitor_Process()
```

Adapter initialization failure activates measurement-invalid as an internal
critical fault. Normal initial filter readiness remains application-specific.

## Concurrency

- ISR-shared flags/sample/counters are `volatile`.
- Main disables interrupts only for bounded pending-record transfer.
- Bank state is main-context only.
- Filtering, 64-bit division, faults, UART, and CAN are forbidden in ISR.

## Resource Limits

Two fixed rings require 64 bytes. All configuration/state is static. There is
no heap or queue and work is bounded by two channels.

## Error Handling

| Error | Response |
|---|---|
| Invalid config | Adapter not ready; initialization failure |
| Invalid raw | Reject/count; freshness unchanged |
| HAL start failure | Clear busy, count, retry later |
| ADC error | Clear busy, count, retry later |
| Pending overwrite | Keep newest, count overrun |
| Stale before ever valid | Invalid diagnostic; no universal fault |
| Stale after ever valid | Measurement-invalid fault |
| Existing fault | Do not overwrite |

## UART Diagnostics

Read-only `a` prints readiness/count, raw, filtered, engineering millivolts,
state, validity, bank counters, HAL start failures, ADC errors, and overruns.
It never changes calibration, fault, state, or outputs.

## Rejected Alternatives

- Manual PA1 configuration: generated hardware configuration belongs to CubeMX.
- ISR filtering/fault handling: increases latency and mixes policy with IRQ.
- Floating-point calibration: integer coefficients are deterministic and
  persistable.
- Universal analog RUN prerequisite: conflicts with current profile decision.
- Implicit channel-one CAN layout: no bytes are frozen for it.
- FreeRTOS for ADC acquisition: bounded periodic processing does not require it.
