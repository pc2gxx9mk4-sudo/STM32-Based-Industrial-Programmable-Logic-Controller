# Custom-Board Firmware Profile Design

## Status

Status: FROZEN FOR DIRECT HAL IMPLEMENTATION

## Architecture Position

```text
Compile-time-selected shared HAL peripheral/GPIO layer
                 |
                 v
ControllerHardwareProfile (single board boundary)
  +--> SafetyInput / DigitalInputBank
  +--> OutputControl / DigitalOutputBank
  +--> StatusIndicator
  +--> maintenance raw service request

ADC1 + DMA2 -> AnalogMonitor -> AnalogInputBank
TIM8 + TIM1 -> PwmControl
CAN1 normal -> CanService -> CanDispatcher
```

Application protocols, state/fault managers, persistence, boot/recovery, UART,
Modbus, and storage remain board-independent. No RTOS is introduced.

## Profile Selection and Ownership

CMake defines `INDUSTRIAL_CUSTOM_BOARD` as exactly `0` or `1`.
`controller_hardware_profile.h` derives stable channel counts and profile
identity from that definition. The default remains the NUCLEO profile so the
existing board and tests stay usable.

There is one checked-in `firmware/Industrial_Controller/Core` tree. Its board-
dependent pin definitions and HAL initialization values use
`INDUSTRIAL_CUSTOM_BOARD` conditionals. Custom CMake builds compile the same
headers, startup, shared `main.c`, HAL/CMSIS version, and peripheral source
files as the development build, with `dma.c` added only for the custom ADC
path. No second `.ioc`, `Core`, or `Drivers` tree exists.

`controller_hardware_profile.c` remains the only application source that maps
logical GPIO functions to board symbols. The shared `Core/Src` HAL files own
register-facing initialization and the profile validates their peripheral
shape after every `MX_*_Init()` call. Application modules still do not
initialize GPIOs or alter alternate functions, clocks, timer shape, or CAN bit
timing.

## Public API

```c
const char *ControllerHardwareProfile_GetName(void);
bool ControllerHardwareProfile_IsCustomBoard(void);
bool ControllerHardwareProfile_ValidateGeneratedConfiguration(void);

bool ControllerHardwareProfile_GetDigitalInputConfiguration(
    DigitalInputBankConfiguration *configuration);
bool ControllerHardwareProfile_GetDigitalOutputConfiguration(
    DigitalOutputBankConfiguration *configuration);

bool ControllerHardwareProfile_HasServiceInput(void);
bool ControllerHardwareProfile_ReadServiceRequest(bool *asserted);
void ControllerHardwareProfile_WriteStatusIndicator(bool active);
void ControllerHardwareProfile_WriteFaultIndicator(bool active);
bool ControllerHardwareProfile_UsesAutomaticOutputRequest(void);
```

All callbacks are static inside the profile source. Returned configurations are
copied by their bank owners, so the profile exposes no mutable shared object.

## Shared Pin Symbol Contract

The custom branch of `Core/Inc/main.h` supplies these labels:

```text
INTERLOCK_INPUT       PC0 input
DIGITAL_INPUT_2       PC1 input
DIGITAL_INPUT_3       PC2 input
DIGITAL_INPUT_4       PC3 input
SERVICE_INPUT         PC13 input

OUTPUT_DRIVER_NFAULT  PB4 input
OUTPUT_DRIVER_NENBL   PB5 output, initial high
LOW_SIDE_OUTPUT_1     PB6 output, initial low
LOW_SIDE_OUTPUT_2     PB7 output, initial low

STATUS_LED            PA5 output, initial low
FAULT_LED             PC5 output, initial low
FRAM_CS               PA4 output, initial high
NOR_CS                PC4 output, initial high
RS485_DE_RE            PC12 output, initial low
```

Missing labels cause a compile error only in the custom build. The development
build continues to use its existing `SAFETY_INPUT`, `OUTPUT_ENABLE`, and `LD2`
symbols.

## Direct HAL Configuration Ownership

| Resource | Single-tree owner | Custom-board responsibility |
|---|---|---|
| Pin macros | `Core/Inc/main.h` | exact VET6 labels and ports |
| Safe discrete GPIO | `Core/Src/gpio.c` | input modes, output-first levels, unused analog pins |
| ADC1 and DMA link | `Core/Src/adc.c`, `Core/Src/dma.c` | PA0/PA1 ranks and DMA2 Stream0 Channel0 |
| PWM timers | `Core/Src/tim.c` | TIM8 PC6-PC9 and TIM1 PA8-PA11 |
| CAN1 | `Core/Src/can.c` | normal mode, 500 kbit/s, recovery policy |
| UARTs and IRQ | `Core/Src/usart.c` | USART2 console and USART3 Modbus priority |
| SPI2 and IWDG | `Core/Src/spi.c`, `Core/Src/iwdg.c` | frozen storage bus and watchdog settings |
| IRQ vectors | `Core/Src/stm32f4xx_it.c` | bounded ADC DMA and USART3 HAL handoff |
| Clock/NVIC base | shared `main.c`, `stm32f4xx_hal_msp.c`, HAL config | HSI/LSI 84 MHz and reviewed priorities |

The detailed constants and all 100 package-pin dispositions are frozen in
`docs/io/stm32f446ve-cubemx-checklist.md`; despite the compatibility filename,
that document is now the direct HAL configuration specification.

## Digital Inputs

The profile creates one four-channel bank configuration:

| Logical channel | Pin | Polarity | Meaning |
|---:|---|---|---|
| 0 | PC0 | active low | dedicated interlock trip |
| 1 | PC1 | active high | general digital input 2 |
| 2 | PC2 | active high | general digital input 3 |
| 3 | PC3 | active high | general digital input 4 |

All channels use the existing 30 ms non-blocking activation/deactivation
debounce. `SafetyInput_IsActive()` reads channel zero and treats missing or
invalid data as active. Existing diagnostics can inspect the complete bank.

## Digital Outputs

The profile creates a two-channel `DigitalOutputBank` configuration. A channel
write maps false/true to PB6/PB7 low/high. Global enable maps false to PB5 high
and true to PB5 low because DRV8803 `nENBL` is active low. Driver fault maps PB4
low to active.

`OutputControl_SetChannelRequested()` changes only the selected requested
state. `OutputControl_Process()` supplies the existing system permission:

```text
RUNNING && no active system fault
```

The bank orders physical work transactionally. Fault/STOP/maintenance calls
`ForceSafeOff()`, which attempts global disable and both low commands in the
same bounded call and clears requested/applied state. The custom profile never
automatically requests an output when RUNNING. The development profile retains
its one-channel automatic prototype behavior for regression compatibility.

## Analog Acquisition

Custom ADC1 configuration is a two-rank sequence:

```text
rank 1: ADC1_IN0 / PA0 / 0-10 V
rank 2: ADC1_IN1 / PA1 / 4-20 mA
software trigger, 12 bit, right aligned, 84-cycle sampling
DMA2 Stream0 Channel0, peripheral-to-memory, halfword, memory increment,
normal mode, low priority
```

Every 10 ms, main calls `HAL_ADC_Start_DMA()` for exactly two samples. DMA
completion copies the already bounded pair into a volatile pending record and
clears busy state. Main atomically consumes the pair and submits both values to
the bank with one timestamp. A pending pair overwritten before consumption
increments the saturating overrun counter.

Default engineering profiles are:

- channel 0: `raw * 13200 / 4095` mV, normal 0..10500 mV;
- channel 1: `raw * 27500 / 4095` uA, normal 3600..21000 uA.

The channel-one numerator follows `ADC_voltage_mV * 1000 / 120 ohm`:
`3300 * 1000 / 120 = 27500 uA` full scale. The integer representation therefore
uses `27500 / 4095` because one raw count is scaled directly to microamps.

Channel zero alone retains existing latched analog fault IDs and CAN 1.0
compatibility. This is a deliberate profile decision: both inputs are useful
measurements, but neither startup filter readiness nor channel-one validity is
a universal RUN interlock.

## PWM Allocation

```text
logical 0..3 -> TIM8 CH1..4 -> PC6..PC9
logical 4..7 -> TIM1 CH1..4 -> PA8..PA11
```

Both timers run 20 kHz from the same 84 MHz APB2 timer clock with prescaler 0
and period 4199. Every CCR is zero before PWM start. Bank initialization succeeds
only if all eight descriptors are valid and start successfully; otherwise all
compares are zeroed and all started channels are stopped. Existing immediate
safe-off, 1%/20 ms non-blocking ramping, and protocol channel-zero wrapper are
unchanged.

## Indicators and Maintenance

The status LED follows the existing state pattern on PA5. The PC5 fault LED is
off outside FAULT and on continuously in FAULT. Indicator writes are bounded
and performed only in main context.

PC13 is externally pulled high and the service button shorts it low. The
custom profile reports the maintenance input available and reads low as an
asserted raw request. The existing debounce, qualification, safe-standby, and
authorization-window state machine remains the only authority owner.

## CAN and Communication

The custom static CAN1 mode is NORMAL at 500 kbit/s:

```text
PCLK1 42 MHz, prescaler 6, BS1 11 TQ, BS2 2 TQ, SJW 1 TQ
AutoBusOff ENABLE
AutoRetransmission ENABLE
AutoWakeUp DISABLE
ReceiveFifoLocked DISABLE
TransmitFifoPriority DISABLE
```

`CanService` validates this policy and owns recovery. `CanDispatcher` remains
the sole receive consumer. Internal-loopback diagnostics inspect the service
mode and refuse execution in NORMAL mode. USART2, USART3/TIM2, SPI2, watchdog,
and storage settings remain as already reviewed.

## Initialization Order

```text
HAL_Init / clock
MX_GPIO_Init
MX_DMA_Init (custom only)
MX_USART2 / CAN1 / ADC1 / TIM8 / TIM1(custom) / USART3 / TIM2 / SPI2
ControllerHardwareProfile_ValidateGeneratedConfiguration
state/fault modules
OutputControl safe initialization
SafetyInput initialization
indicators, PWM, maintenance, storage, runtime config, analog, buses
```

The bootloader uses the same shared safe GPIO levels but does not start PWM,
ADC acquisition, CAN application control, or outputs.

## Main-Loop Order and Concurrency

No new task or blocking call is added. The existing loop order is retained so
inputs/faults are processed before requested outputs. ISR-shared ADC fields are
volatile and copied with a short interrupt-disabled critical section. GPIO
fault sampling and all business policy occur in main context.

## Error Handling and Resource Limits

- All arrays use compile-time maxima: 4 DI, 2 DO, 2 analog, 8 PWM.
- Invalid indices/configuration fail without partial mutation.
- Counters saturate; tick math is wrap-safe.
- Custom startup validation returns false on wrong frozen GPIO label/port/pin,
  ADC rank/DMA shape, timer instance/period, CAN mode/policy, or CAN bit timing.
  Main records the failure and does not claim board-profile readiness.
- No heap, recursion, semaphore, RTOS object, or unbounded work is introduced.

## Diagnostics

Startup and read-only UART output include selected profile and actual channel
counts. HIL tests that would assert outputs or nonzero PWM are never automatic.
Factory tooling records the final MCU/profile but does not open a programmer.

## Rejected Alternatives

- A second CubeMX custom project: duplicates the complete generated tree and
  creates two sources of truth for shared startup and peripheral code.
- Regenerating the shared tree after direct configuration: could overwrite the
  audited board conditionals and is prohibited without reopening this design.
- Replacing the development profile: removes the only currently available HIL
  platform and weakens regression coverage.
- FreeRTOS: the bounded cooperative workload does not justify scheduler,
  synchronization, stack, and failure-mode expansion.
- Automatically asserting both digital outputs in RUNNING: unsafe and not an
  application requirement.
- Making both analog inputs universal RUN prerequisites: conflicts with the
  frozen analog safety scope.
- Extending CAN 1.0 opportunistically: would create an unfrozen public wire
  interface.
