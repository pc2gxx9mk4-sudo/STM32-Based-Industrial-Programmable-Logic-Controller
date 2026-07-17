# Digital Input Bank Design

## Design Status

Status: IMPLEMENTED; FUTURE PC0-PC3 GPIO ADAPTER DEFERRED UNTIL USER-GENERATED CUBEMX PROFILE

## Architecture Position

```text
Current board
PC13/B1 -> SafetyInput GPIO adapter
                         |
                         v
                 DigitalInputBank
                         |
                         v
SafetyInput fail-safe policy -> FaultManager -> SystemStateMachine
                                         -> PwmControl_ForceSafeOff

Future custom PCB
24 V terminals -> protection/ISO1212 -> PC0..PC3
                                      -> future GPIO adapter
                                      -> same DigitalInputBank
```

`DigitalInputBank` owns interpretation, debounce, validity, and diagnostics. It
does not include STM32 headers, know GPIO names, activate faults, or own system
state. `SafetyInput` remains the safety-policy adapter and the only module that
turns bank channel zero into `FAULT_SAFETY_INPUT`.

## Hardware Baseline

The preliminary four-channel front end uses two ISO1212 dual-channel isolated
digital input receivers. The device family supports IEC 61131-2 Type 1, 2, and
3 characteristics, controller supplies from 2.25 V to 5.5 V, external
current-limit/threshold selection, and no field-side supply.

The final schematic must still select input type and calculate `RSENSE`,
`RTHR`, `CIN`, protection, and field-reference details. ISO1212 selection does
not itself establish surge compliance or functional-safety certification.

Controller-side receiver outputs use external defined bias. The intended
future interlock signal is healthy-high and trip-low so receiver disable,
unpowered output, or an open normally-closed loop tends toward the trip state.
General inputs remain active-high.

## Profile Mapping

| Logical index | Current board | Future PCB | Application polarity |
|---:|---|---|---|
| 0 | PC13/B1 | PC0/interlock | Active-low |
| 1 | Not configured | PC1/general input | Active-high |
| 2 | Not configured | PC2/general input | Active-high |
| 3 | Not configured | PC3/general input | Active-high |

Only index zero is configured in the current firmware profile. This prevents
software from reading floating or CubeMX-unconfigured future pins.

## Public API

```c
#define DIGITAL_INPUT_BANK_MAX_CHANNELS 4U
#define DIGITAL_INPUT_BANK_MIN_DEBOUNCE_MS 1U
#define DIGITAL_INPUT_BANK_MAX_DEBOUNCE_MS 60000U

typedef enum
{
    DIGITAL_INPUT_ACTIVE_HIGH = 0,
    DIGITAL_INPUT_ACTIVE_LOW
} DigitalInputPolarity;

typedef bool (*DigitalInputReadCallback)(
    void *context,
    uint8_t channel,
    bool *level_high
);

typedef struct
{
    DigitalInputPolarity polarity;
    uint32_t activation_debounce_ms;
    uint32_t deactivation_debounce_ms;
} DigitalInputChannelConfiguration;

typedef struct
{
    uint8_t channel_count;
    DigitalInputReadCallback read;
    void *read_context;
    DigitalInputChannelConfiguration
        channels[DIGITAL_INPUT_BANK_MAX_CHANNELS];
} DigitalInputBankConfiguration;

bool DigitalInputBank_Init(
    const DigitalInputBankConfiguration *configuration,
    uint32_t current_tick_ms
);
bool DigitalInputBank_Process(uint32_t current_tick_ms);
bool DigitalInputBank_IsReady(void);
bool DigitalInputBank_GetSnapshot(DigitalInputBankSnapshot *snapshot);
bool DigitalInputBank_GetChannelSnapshot(
    uint8_t channel,
    DigitalInputChannelSnapshot *snapshot
);
```

The module copies the complete configuration into static storage. The callback
and optional context must remain valid while the module is active.

## Channel State

Each configured channel stores:

- latest physical logic level;
- latest interpreted raw active state;
- candidate active state and candidate-start tick;
- confirmed debounced state;
- sample-valid state;
- recovery-candidate state after read failure;
- activation and deactivation counts;
- read-failure and recovery counts.

Counters saturate. No state or queue grows with runtime.

## Initialization Flow

```text
validate complete configuration
  -> clear all internal state
  -> sample channel 0..count-1
       any failure -> initialized=false, return false
  -> save raw/candidate state for each channel
  -> debounced state starts inactive
  -> sample_valid=true
  -> initialized=true
```

An initially active input therefore receives the same full activation debounce
as a later transition. An initially healthy inactive input is immediately valid
but remains inactive.

## Normal Debounce Flow

For each channel on every process call:

```text
read callback
  -> failure: mark invalid, reset recovery candidate, count failure
  -> success:
       interpret polarity
       if raw != candidate:
           candidate = raw
           candidate_since = now
       if candidate != debounced and interval elapsed:
           debounced = candidate
           count activation or deactivation
```

The selected interval is activation time when the candidate is active and
deactivation time when inactive. Unsigned `now - candidate_since` comparisons
handle tick wraparound.

## Failure Recovery Flow

```text
runtime read failure
  -> sample_valid=false immediately
  -> preserve last confirmed state for diagnostics only
  -> SafetyInput treats invalid channel zero as active

first successful sample
  -> start recovery candidate and timer
  -> remain invalid

stable candidate reaches its interval
  -> publish candidate as debounced state
  -> sample_valid=true
  -> increment recovery counter
```

A value change during recovery restarts the recovery interval. A further read
failure clears the recovery candidate. Other channels continue normally.

## Safety Adapter

`SafetyInput_Init()` builds the current profile:

```text
count = 1
channel 0 = active-low, assert 30 ms, release 30 ms
read callback = HAL_GPIO_ReadPin(PC13)
```

It returns false if the bank cannot initialize. Main records the failure and
requests `FAULT_SAFETY_INPUT` while still in INITIALIZING.

`SafetyInput_IsActive()` returns true if:

- the adapter is not initialized;
- the channel snapshot cannot be copied;
- channel zero is invalid; or
- channel zero is debounced active.

`SafetyInput_Process()` processes the bank and requests the safety fault when
that fail-safe result is active. FaultManager retains fault ownership and clear
precondition checks.

## Main-Loop Order

```text
SystemMonitor_Process
SafetyInput_Process
  -> DigitalInputBank_Process
  -> possible FaultManager_Activate
     -> immediate PWM safe-off/state FAULT
AnalogMonitor_Process
CAN service/dispatcher/protocol/telemetry
UART commands
output defense and watchdog
```

Input processing remains ahead of CAN and UART RUN requests.

## UART Diagnostics

Command `i` prints:

```text
DIGITAL_INPUTS: ready=YES count=1 valid_mask=0x01 active_mask=0x00
DI0: valid=1 level=1 raw=0 candidate=0 active=0 on=0 off=0 failures=0 recoveries=0
```

The command reads a snapshot only. It cannot override the callback or write a
GPIO.

## CubeMX Boundary

No CubeMX change is required for the current board. When custom-PCB input
hardware exists, the user-generated profile shall:

1. Keep PC13 as the service button, not the safety input.
2. Configure PC0, PC1, PC2, and PC3 as GPIO inputs.
3. Use external schematic bias as the primary defined level; select CubeMX pull
   settings only after the receiver-output circuit is reviewed.
4. Label the pins `DIGITAL_INPUT_0` through `DIGITAL_INPUT_3`.
5. Generate code and return the `.ioc`, `main.h`, and `gpio.c` diff for audit.

Application integration for that future profile will be performed only after
generation. No manual `HAL_GPIO_Init()` code is added by this module.

## Concurrency and Resource Limits

- Cooperative main-loop ownership; no EXTI or ISR processing.
- Maximum four callback calls per process invocation.
- Fixed configuration and channel arrays.
- No heap allocation, delays, blocking waits, or input event queue.
- Snapshot copies are read-only and bounded.

## Rejected Alternatives

### Expand `SafetyInput` into four hardware-specific GPIO reads

Rejected because it would mix reusable debounce with one board profile and
would require references to unconfigured PC0–PC3 pins.

### Configure future GPIO in application code

Rejected because CubeMX owns GPIO mode and pin generation.

### Use EXTI interrupts for mechanical and slow industrial inputs

Rejected for this module because polling is deterministic, bounded, simpler to
debounce, and does not move business logic into ISR context.

### Treat invalid sampling as inactive

Rejected for the interlock because a missing or invalid safety observation must
not permit RUN or fault clear.

### Claim ISO1212 makes the controller safety-certified

Rejected. Component capability does not certify the complete sensing,
diagnostic, software, output, wiring, and machinery safety chain.
