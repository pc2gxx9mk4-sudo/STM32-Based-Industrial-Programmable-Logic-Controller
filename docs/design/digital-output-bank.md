# Digital Output Bank Design

## Design Status

Status: IMPLEMENTED; FUTURE PROTECTED OUTPUT HIL OPEN

## Architecture Position

```text
Current board
System state/fault policy -> OutputControl PB5 adapter
                                      |
                                      v
                              DigitalOutputBank
                                      |
                                      v
                                  PB5 GPIO

Future custom PCB
request owners -> OutputControl policy -> DigitalOutputBank
                                            |     |     |
                                            |     |     +-> PB4 nFAULT latch
                                            |     +--------> PB5 nENBL
                                            +--------------> PB6/PB7 IN1/IN2
                                                            |
                                                            v
                                                        DRV8803
                                                            |
                                                            v
                                                   24 V sinking outputs
```

`DigitalOutputBank` owns bounded requested/applied state, callback ordering,
rollback, and diagnostics. It has no STM32, state-machine, or fault-manager
dependency. `OutputControl` owns board adaptation and the policy that outputs
are allowed only in RUNNING without an active fault.

## Repository Audit Findings

The original `OutputControl` is a single PB5 active-high GPIO. It changes state
only when `OutputControl_Process()` runs near the end of the main loop. The
state machine directly invokes `PwmControl_ForceSafeOff()` on STOP and critical
fault, but has no equivalent digital-output call. The redesign adds that
missing synchronous path without changing the normal non-blocking main-loop
model.

PB6 and PB7 are bonded LQFP64 GPIOs and do not conflict with the frozen CAN,
UART, SPI, ADC, PWM, debug, oscillator, or reset assignments. PB4 and PB5 are
also available for future driver fault/enable use. Current CubeMX configures
only PB5; PB4, PB6, and PB7 remain unconfigured.

## Hardware Baseline

The preliminary output stage is one DRV8803PWP:

- 8.2 V to 60 V VM operating range;
- four protected low-side NMOS channels with parallel logic inputs;
- 3.3 V-compatible Schmitt-trigger logic;
- overcurrent, thermal-shutdown, and undervoltage protection;
- integrated clamp diodes connected to VCLAMP;
- active-high channel inputs, active-high global disable through `nENBL`;
- open-drain common `nFAULT` for overcurrent and overtemperature.

Only OUT1 and OUT2 are populated as product outputs. IN3 and IN4 are tied low;
OUT3 and OUT4 are not routed to field connectors. This preserves the two-output
product scope while using an active, available device with a simple parallel
interface.

The initial product design target is 24 V nominal and 500 mA continuous per
channel. This is a schematic target, not a verified rating. The final limit is
the lowest value allowed by the driver at temperature, PCB copper/thermal
model, connector and trace ratings, branch protection, power supply, and load.

### Future signal mapping

| MCU pin | Driver signal | Reset/default policy |
|---|---|---|
| PB4 | `nFAULT` | External 3.3 V pull-up; falling-edge EXTI |
| PB5 | `nENBL` | External pull-up; high disables all outputs |
| PB6 | IN1 | External pull-down; low keeps OUT1 off |
| PB7 | IN2 | External pull-down; low keeps OUT2 off |

RESET is held inactive low. The DRV8803 internal power-on reset remains
available. The external PB5 pull-up overrides the device's internal `nENBL`
pull-down during MCU reset so loss of MCU drive disables the output stage.

DRV8803 overcurrent can clear and retry automatically after approximately
1.2 ms. PB4 therefore uses a falling-edge EXTI latch rather than relying only
on main-loop polling. The ISR records a flag; normal main-loop processing owns
fault activation and output shutdown.

## Public Bank API

```c
#define DIGITAL_OUTPUT_BANK_MAX_CHANNELS 2U

typedef bool (*DigitalOutputWriteCallback)(
    void *context,
    uint8_t channel,
    bool active
);

typedef bool (*DigitalOutputDriverEnableCallback)(
    void *context,
    bool enabled
);

typedef bool (*DigitalOutputDriverFaultCallback)(
    void *context,
    bool *fault_active
);

typedef struct
{
    uint8_t channel_count;
    DigitalOutputWriteCallback write_channel;
    DigitalOutputDriverEnableCallback set_driver_enabled;
    DigitalOutputDriverFaultCallback read_driver_fault;
    void *context;
} DigitalOutputBankConfiguration;

bool DigitalOutputBank_Init(
    const DigitalOutputBankConfiguration *configuration
);
bool DigitalOutputBank_SetRequested(
    uint8_t channel,
    bool active
);
bool DigitalOutputBank_Process(bool outputs_permitted);
bool DigitalOutputBank_ForceSafeOff(
    DigitalOutputSafeOffReason reason
);
bool DigitalOutputBank_IsReady(void);
bool DigitalOutputBank_GetSnapshot(
    DigitalOutputBankSnapshot *snapshot
);
```

The optional callbacks are `NULL` in the current profile. In the future
profile, `set_driver_enabled(true)` drives physical `nENBL` low, while
`set_driver_enabled(false)` drives it high. This polarity conversion belongs
to the board adapter, not the generic bank.

## State Model

The bank has these conceptual states:

```text
UNCONFIGURED
  -> Init validates/copies callbacks
  -> disable driver, command all channels off
     success -> READY_SAFE
     failure -> FAILED_SAFE

READY_SAFE
  -> request changes remain software-only
  -> Process(permitted=true) with active request -> APPLYING

APPLYING
  -> prepare channel commands while globally disabled
  -> enable driver after all writes succeed
     success -> ACTIVE_OR_SAFE
     failure -> FAILED_SAFE

ACTIVE_OR_SAFE
  -> normal updates remain bounded
  -> permission loss/fault/explicit force -> READY_SAFE
  -> callback failure -> FAILED_SAFE
```

`FAILED_SAFE` retains the copied callbacks so `ForceSafeOff()` can keep
attempting bounded physical shutdown. Reinitialization is required before
normal activation after a write or enable failure.

## Activation Ordering

When at least one output is requested and outputs are permitted:

```text
read fault status when supported
  -> invalid/active: safe-off and fail

if global driver is disabled:
  -> write requested state to channel 0..N-1
  -> enable only after every write succeeds

if global driver is already enabled:
  -> write only changed channel states without globally blanking an
     unrelated active output

any write/enable failure:
  -> disable, write all off, clear software state, fail

publish applied=requested
```

Preparing all initial channel levels while disabled avoids a partial startup
activation window on the future driver. Later independent updates do not pulse
the common disable because that would interrupt an unrelated active load; a
callback failure still causes immediate common shutdown. The current PB5
development profile has no separate global enable, so its one write directly
changes the GPIO.

## Immediate Safe-Off Ordering

```text
OutputControl_ForceSafeOff(reason)
  -> DigitalOutputBank_ForceSafeOff(reason)
       1. global driver disable callback(false), when configured
       2. clear every requested state
       3. command channel 0..N-1 inactive, attempting all channels
       4. clear every applied state
       5. update bounded counters and last reason
```

The global disable is first because it is the fastest common hardware inhibit.
Every channel command is then returned low to preserve safe state even if the
driver is later enabled by an external condition.

## Current-Board Adapter

`OutputControl_Init()` configures:

```text
channel_count = 1
write_channel(0, active) = HAL_GPIO_WritePin(PB5, active)
set_driver_enabled = NULL
read_driver_fault = NULL
```

`OutputControl_Process()` evaluates RUNNING and `!FaultManager_IsActive()`.
When permitted it requests channel zero active and processes the bank. Every
other condition processes false permission, which clears the request and
keeps PB5 low. A bank failure requests `FAULT_OUTPUT_CONTROL`.

`OutputControl_IsEnabled()` remains as a compatibility API for current CAN
status encoding. It returns the applied state of channel zero.

## State-Machine Integration

`SystemStateMachine_HandleEvent()` calls both immediate APIs before publishing
a safe transition:

```text
STOP or CRITICAL_FAULT
  -> OutputControl_ForceSafeOff(...)
  -> PwmControl_ForceSafeOff()
  -> update state to STANDBY or FAULT
```

This covers UART/CAN stop, lease release/timeout, CAN bus-off paths that issue
stop, and FaultManager critical-fault handling. No caller waits for the later
normal `Process()` functions.

## Fault Ownership and Wire Compatibility

The local fault manager adds `FAULT_OUTPUT_CONTROL`. Clear is permitted only
when the output bank is ready and any configured driver-fault observation is
valid and inactive. Release of the condition does not clear the latched fault.

CAN protocol version remains `0x10`; no frame layout or result code changes.
The local output fault encodes as the already-defined
`CAN_PROTOCOL_FAULT_INTERNAL_MONITOR` value. UART and fault history retain the
more precise `OUTPUT_CONTROL` name.

## Main Initialization and Processing Order

```text
MX_GPIO_Init                         current PB5 starts low
SystemStateMachine_Init
FaultHistory_Init
FaultManager_Init
OutputControl_Init                  bank commands safe-off
input/analog/PWM/CAN initialization
...

main loop:
  safety and analog inputs
  CAN service/dispatcher/protocol
  UART commands
  OutputControl_Process
  PwmControl_Process
  indicators/watchdog
```

Input and communication safety events occur before normal output application.
Their state transitions now call immediate output safe-off synchronously.

## UART Diagnostics

Command `o` prints a read-only bounded snapshot, for example:

```text
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=1 reason=INITIALIZATION
DO0: requested=0 applied=0 on=0 off=0 failures=0
```

It never submits a request or changes a GPIO.

## Concurrency and ISR Considerations

- Bank state and GPIO callbacks run only in the cooperative main loop.
- Current firmware adds no EXTI or future-pin reference.
- The future PB4 ISR only sets a `volatile bool` fault latch.
- Main-loop fault observation consumes the latch but does not automatically
  clear it while an output-control fault is active.
- If atomicity requirements grow beyond one Boolean latch, the concurrency
  design must be reopened rather than adding business logic to the ISR.

## Resource Limits

- Two channels maximum.
- At most one fault read, one global-disable/enable action, and two channel
  writes in a normal apply.
- Safe-off is bounded to one disable plus two channel-off attempts.
- Fixed structs and counters; no queue, heap, delay, or retry loop.

## Error Handling

- Invalid configuration leaves the bank unconfigured and safe.
- Failed initialization keeps callbacks available for safe-off attempts but
  reports not ready.
- Invalid request changes no state and increments a saturating counter.
- Failed output operation rolls all channels back to safe and makes the bank
  not ready.
- Driver fault/read failure causes immediate safe-off and an adapter-level
  latched controller fault.
- Diagnostic formatting errors never change output state.

## CubeMX Boundary

No CubeMX change is required for this implementation. After the custom driver
schematic is reviewed, the user will configure:

1. PB4: `DIGITAL_OUTPUT_FAULT_N`, GPIO EXTI falling edge, no internal pull.
2. PB5: `DIGITAL_OUTPUT_ENABLE_N`, GPIO output, initial high, no internal pull.
3. PB6: `DIGITAL_OUTPUT_0`, GPIO output, initial low, no internal pull.
4. PB7: `DIGITAL_OUTPUT_1`, GPIO output, initial low, no internal pull.

External pulls remain authoritative during reset. Codex will then audit the
`.ioc`, generated `main.h`, `gpio.c`, EXTI/NVIC code, and initial levels before
integrating the future adapter.

## Rejected Alternatives

### Keep the one-channel `OutputControl_Process()` implementation

Rejected because it cannot represent independent outputs and does not provide
an immediate state-transition shutdown path.

### Hand-configure PB4–PB7 in application code

Rejected because CubeMX owns generated GPIO and EXTI setup.

### Poll DRV8803 `nFAULT` only in the main loop

Rejected because overcurrent can automatically retry after a short interval;
an EXTI latch avoids losing a transient fault assertion.

### Use the obsolete TLE8102SG

Rejected despite its stronger per-channel diagnostics because the manufacturer
marks it end-of-life.

### Treat DRV8803 current limit as branch protection

Rejected because the device OCP threshold and thermal behavior protect the IC,
not necessarily the connector, wire, load, or product current specification.
