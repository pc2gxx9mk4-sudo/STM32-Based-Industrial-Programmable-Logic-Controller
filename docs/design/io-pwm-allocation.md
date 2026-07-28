# I/O and Multi-Channel PWM Allocation Design

## Design Status

Status: IMPLEMENTED; FOUR-CHANNEL WAVEFORM HIL PASSED; FINAL HARDWARE HIL OPEN

This design defines the application boundary and pin allocation. The user has
generated the current TIM8_CH1–CH4/PC6–PC9 configuration through STM32CubeMX;
the generated diff and application integration are being verified against this
frozen design.

## Architecture Position

```text
CAN/UART command source
        |
        v
  PwmControl indexed API
        |
        +--> requested duty[channel]
        |
System state + FaultManager
        |
        v
 PwmControl_Process / PwmControl_ForceSafeOff
        |
        +--> TIM8 CCR1..CCR4  (current board and future PCB)
        |
        +--> TIM1 CCR1..CCR4  (future PCB only)
```

STM32CubeMX owns timer instances, alternate-function GPIO configuration, and
generated initialization. `PwmControl` owns application policy, per-channel
state, ramping, compare writes, and fail-safe shutdown.

## Hardware Profiles

### Current development board

Profile name: `NUCLEO_F446RE_DAMAGED_PA8`

| Logical channel | Timer | Pin | Nucleo access |
|---:|---|---|---|
| 0 | TIM8_CH1 | PC6 | CN10 pin 4 |
| 1 | TIM8_CH2 | PC7 | Arduino D9 / CN10 pin 19 |
| 2 | TIM8_CH3 | PC8 | CN10 pin 2 |
| 3 | TIM8_CH4 | PC9 | CN10 pin 1 |

TIM1 is disabled. PA8 is left unassigned and must not be configured as an
output. The prototype `OUTPUT_ENABLE` GPIO moves from PC7 to PB5/Arduino D4.

### Future custom PCB

Profile name: `STM32F446RE_CUSTOM_PCB`

| Bank | Logical channel | Timer | Pin | Alternate function |
|---|---:|---|---|---:|
| A | 0 | TIM8_CH1 | PC6 | AF3 |
| A | 1 | TIM8_CH2 | PC7 | AF3 |
| A | 2 | TIM8_CH3 | PC8 | AF3 |
| A | 3 | TIM8_CH4 | PC9 | AF3 |
| B | 4 | TIM1_CH1 | PA8 | AF1 |
| B | 5 | TIM1_CH2 | PA9 | AF1 |
| B | 6 | TIM1_CH3 | PA10 | AF1 |
| B | 7 | TIM1_CH4 | PA11 | AF1 |

TIM1 and TIM8 are advanced-control timers. Each contains four independently
controlled capture/compare channels. Channels within one bank share PSC, ARR,
counter mode, and timer start/stop state; the two banks may use different
frequencies.

## Ownership

- STM32CubeMX owns `.ioc`, `Core/Src/tim.c`, timer MSP GPIO setup,
  `Core/Inc/tim.h`, generated pin labels, and timer initialization calls.
- `PwmControl` is the only application module allowed to start PWM channels or
  write their compare registers.
- `SystemStateMachine` and `FaultManager` own permission inputs; they do not
  write timer registers directly.
- CAN protocol 1.0 continues to address only logical channel 0.
- Diagnostics may observe state, but default target diagnostics may not request
  nonzero duty.

## Public API

The existing compatibility API remains available while indexed operations are
added:

```c
typedef uint8_t PwmControlChannel;

uint8_t PwmControl_GetChannelCount(void);
bool PwmControl_IsChannelAvailable(PwmControlChannel channel);
bool PwmControl_SetChannelDutyPercent(
    PwmControlChannel channel,
    uint8_t duty_percent
);
uint8_t PwmControl_GetChannelRequestedDutyPercent(
    PwmControlChannel channel
);
uint8_t PwmControl_GetChannelAppliedDutyPercent(
    PwmControlChannel channel
);
void PwmControl_ForceSafeOff(void);
```

Legacy functions map to logical channel 0:

```c
bool PwmControl_SetDutyPercent(uint8_t duty_percent);
uint8_t PwmControl_GetRequestedDutyPercent(void);
uint8_t PwmControl_GetAppliedDutyPercent(void);
```

The UART console keeps a separate manual selection that defaults to channel 0.
Command `n` advances the selection with wraparound. Existing `0`–`4` presets
and `u0`–`u100` input apply to that selected channel, while `v` reports all
requested/applied values. Selecting a channel never changes an output.

An invalid getter returns zero and increments a saturating diagnostic counter.
An invalid setter returns false and leaves all channels unchanged.

## Data Structures

The implementation uses a fixed descriptor table and fixed per-channel state:

```c
typedef struct
{
    TIM_HandleTypeDef *timer;
    uint32_t timer_channel;
} PwmControlChannelDescriptor;

typedef struct
{
    uint8_t requested_percent;
    uint8_t applied_percent;
    uint32_t last_ramp_update_ms;
    bool started;
} PwmControlChannelState;
```

No heap allocation is used. Compile-time assertions bind the descriptor count,
state count, and maximum public channel count.

The current profile contains four descriptors for TIM8. The future profile
contains those same four descriptors followed by four TIM1 descriptors, so CAN
channel 0 retains the same identity.

## Initialization Flow

```text
HAL_Init / clock setup
  -> MX_GPIO_Init
  -> existing communication and ADC initialization
  -> MX_TIM8_Init
  -> MX_TIM1_Init only in the future-PCB profile
  -> SystemStateMachine_Init
  -> FaultManager_Init
  -> OutputControl_Init
  -> PwmControl_Init
       -> clear all requested/applied values
       -> write every CCR to zero
       -> start each configured channel
       -> on any failure, stop/zero all channels and remain not ready
```

All compare values are written to zero before any channel start. The application
does not enter RUNNING during initialization.

## Main-Loop Processing

`PwmControl_Process()` remains after input, fault, communication, command, and
state processing. It performs bounded work for each configured channel:

1. Return if the module is not ready.
2. If RUNNING/no-fault permission is absent, call the internal all-channel
   zeroing path immediately.
3. For each channel, calculate elapsed ramp intervals using unsigned tick
   subtraction.
4. Move the applied value toward the requested value by the available number of
   one-percent steps.
5. Write the new compare value only when the applied value changes.

No blocking delay, interrupt wait, or dynamic allocation is introduced.

## Immediate Safe-Off Call Flow

```text
Fault / STOP / release / lease expiration
  -> owning state or lease module
  -> PwmControl_ForceSafeOff
       -> requested[channel] = 0 for all channels
       -> applied[channel] = 0 for all channels
       -> CCR[channel] = 0 for all initialized channels
       -> reset every ramp timestamp
```

The public all-channel safe-off API preserves the Phase 2 guarantee that the
physical compare registers are cleared within the event-handling call rather
than a later main-loop iteration.

## Timer Configuration

For the current 84 MHz APB2 timer clock:

```text
PWM frequency = timer clock / ((PSC + 1) * (ARR + 1))
              = 84,000,000 / (1 * 4,200)
              = 20,000 Hz
```

Both TIM8 and future TIM1 use:

- prescaler: 0;
- up counter;
- period: 4199;
- auto-reload preload: enabled;
- PWM mode 1;
- active-high polarity;
- pulse: 0 at initialization;
- fast mode: disabled;
- break/dead-time: disabled on the current board.

The future PCB reserves TIM8_BKIN/PA6 and TIM1_BKIN/PB12. Their electrical
polarity, digital filter, pull, lock level, and automatic-output behavior are
defined only after the external driver/fault circuit is reviewed.

## Complete Future-PCB Pin Allocation

The detailed allocation and conflicts are controlled by `docs/io-plan.md`.
The key peripheral choices are:

- ADC1_IN0/PA0 and ADC1_IN1/PA1 for the two analog front ends;
- PC0–PC3 for four protected digital inputs;
- PB6/PB7 for two protected low-side outputs;
- CAN1 on PB8/PB9;
- USART2 on PA2/PA3 for diagnostic UART;
- USART3 on PC10/PC11 with PC12 direction control for RS-485;
- SPI2 on PB13/PB14/PB15 shared by FRAM and NOR;
- PA4 and PC4 as independent storage chip selects;
- PA5 and PC5 as status and fault LEDs;
- PC13 as the service button;
- PA13/PA14 and PB3 reserved for SWD/SWO;
- PA6/PB12 reserved for future hardware BREAK inputs.

This allocation intentionally gives up native USB FS because PA11 is used by
TIM1_CH4. Diagnostic USB shall be provided by an external UART-to-USB bridge.

## Power and Electrical Constraints

- PA11, PB14, and PB15 are in the VDDUSB-powered I/O group. VDDUSB must be
  powered and decoupled on the custom PCB even when native USB is unused.
- No industrial voltage or load connects directly to an MCU pin.
- Every PWM buffer defaults off during reset and before firmware startup.
- Storage chip selects require external inactive-level bias where needed to
  prevent startup writes.
- BOOT0, NRST, SWDIO, SWCLK, and supply/decoupling pins are not repurposed.

## Concurrency and ISR Considerations

PWM compare writes occur in the cooperative main-loop context. No PWM ISR is
required for the baseline ramp. If future DMA or update interrupts are added,
they shall not own requested/application state and shall not print diagnostics.

The safe-off operation is bounded by at most eight channels. If it is ever
called from both main and interrupt contexts, access rules and critical sections
must be explicitly redesigned; that is not part of this implementation.

## Error Handling and Diagnostics

The diagnostic snapshot shall include at least:

- configured channel count;
- ready/not-ready state;
- initialization/start failure count;
- invalid-channel request count;
- requested and applied duty per channel;
- optional last-safe-off reason in a future extension.

Counters saturate rather than wrap. A channel-start failure causes the entire
module to remain not ready.

## Resource Limits

| Resource | Baseline use | Remaining intent |
|---|---|---|
| TIM1 | Future PWM bank B | Current board disabled |
| TIM8 | PWM bank A | Four channels consumed |
| TIM4 | Pins PB6/PB7 used as digital outputs | Optional low-side PWM deferred |
| TIM2 | Modbus RTU 1 MHz time base | 32-bit counter consumed; no channel pins used |
| TIM3/5/9–14 | Unallocated | Available for future capture, timing, or PWM |
| ADC1 | Two planned channels | Additional ADC1 channels remain available |
| ADC2/ADC3 | Unallocated | Reserved |
| USART2 | Diagnostic console | Fixed |
| USART3 | RS-485 | Configured on PC10/PC11 with PC12 direction |
| SPI2 | Shared FRAM/NOR | Planned |
| CAN1 | CAN protocol | Fixed |
| DMA | Not required by baseline PWM | Available for later waveform features |

The current firmware uses approximately 43 KiB Flash and 2.9 KiB RAM. The
multi-channel state is small, but final bootloader and storage budgets remain a
separate design gate.

## CubeMX Checklist for the User

Do not perform this checklist while a powered load is connected.

1. Open `firmware/Industrial_Controller/Industrial_Controller.ioc` in
   STM32CubeMX. Do not migrate the firmware package as part of this change.
2. Remove `TIM1_CH1` from PA8 and disable TIM1 when CubeMX no longer shows an
   active channel.
3. Leave PA8 unassigned/reset state for the current damaged board. Do not label
   it as a GPIO output.
4. Move GPIO label `OUTPUT_ENABLE` from PC7 to PB5. Configure PB5 as output
   push-pull, no pull, low speed, with initial output level Low.
5. Enable TIM8 PWM Generation CH1, CH2, CH3, and CH4.
6. Select PC6/PC7/PC8/PC9 for TIM8_CH1/CH2/CH3/CH4 respectively.
7. Configure TIM8 with prescaler 0, up counting, period 4199, auto-reload
   preload enabled, and clock division 1.
8. Configure every TIM8 channel as PWM mode 1, pulse 0, high polarity, and fast
   mode disabled.
9. Keep TIM8 BREAK disabled on this board; no reliable BREAK source is wired.
10. Confirm PA2/PA3 USART2, PB8/PB9 CAN1, PA0 ADC1_IN0, PA5 status LED, PC13
    safety input, PA13/PA14 SWD, PB3 SWO, CAN loopback mode, and all clock values
    are unchanged.
11. Keep `Keep User Code when re-generating` enabled and the toolchain set to
    CMake.
12. Run CubeMX conflict checking, then generate code.
13. Do not hand-edit the generated result and do not flash it yet. Return the
    generated working tree to Codex for diff review, application integration,
    clean build, and safe pre-flash checks.

## Rejected Alternatives

### Keep PA8 active at zero duty

Rejected for the current board. Although zero compare normally drives an
inactive level, retaining an output-capable PA8 path permits a later command or
software defect to create contention against the hard ground.

### Use unrelated single-channel timers for every development PWM

Rejected as the primary architecture. It gives independent frequencies but
creates many timer-specific code paths and does not map cleanly to the future
PCB. TIM8 provides four coherent channels on PC6–PC9 and preserves other timers.

### Allocate every timer-capable pin

Rejected. Maximum theoretical PWM count would consume pins needed for analog,
communications, storage, debug, safety inputs, and protected outputs. Eight
dedicated channels plus preserved timer alternatives is a better system-level
resource allocation.

### Hand-edit generated GPIO and timer code

Rejected because it makes `.ioc` disagree with generated sources and causes
later CubeMX regeneration to silently remove or duplicate configuration.

### Extend CAN protocol 1.0 in the same module

Rejected because new channel addressing requires an explicit wire-protocol
design and compatibility decision. The existing command remains bound to
logical channel 0.
