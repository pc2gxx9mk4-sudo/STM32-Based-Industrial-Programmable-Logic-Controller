# Application Runtime Ownership Design

## Architecture Position

```text
Core/Src/main.c
    HAL_Init / clock / MX_*_Init
        -> ApplicationRuntime_Init()
        -> while (1)
               ApplicationRuntime_Process()

app/src/application_runtime.c
    startup orchestration
    readiness ownership
    diagnostic startup text
    cooperative process order
        -> existing app and service modules
```

The CubeMX-shaped file owns only the MCU bootstrap. The application runtime is
the composition root for firmware policy and dependency ordering.

## Public API

`ApplicationRuntime_CaptureResetCause()` is the single permitted pre-HAL call.
It preserves the existing reset-flag timing.

`ApplicationRuntime_Init()` is called after SPI2, timers, ADC, CAN, UART, DMA,
and GPIO initialization. It initializes every application and service module,
prints the same diagnostic lines, and returns true after completing the
startup attempt.

`ApplicationRuntime_Process()` runs one bounded scheduler pass. It returns
immediately until initialization has completed.

## Ownership and Data Structures

The runtime owns one file-local fixed-size context:

```c
typedef struct
{
    bool initialized;
    bool update_stack_initialized;
    bool trial_required_modules_ready;
} ApplicationRuntimeContext;
```

Most readiness values are startup-local variables. Only values consumed by
later process iterations remain in the static context. No context pointer is
exposed and no heap is used.

## Initialization Decomposition

The implementation is divided into bounded static sections rather than one
replacement thousand-line function:

1. `ApplicationRuntime_InitCoreSafety()` initializes state, fault, inputs,
   outputs, PWM, indicators, and maintenance authorization.
2. `ApplicationRuntime_InitConfigurationAndStorage()` initializes the shared
   SPI bus, F-RAM, boot metadata, runtime configuration, analog acquisition,
   persistent records, NOR, staged storage, trust, and update coordinator.
3. `ApplicationRuntime_InitCommunications()` initializes Modbus, diagnostic
   endpoints, CAN service/protocol/telemetry/update transport, and finally the
   dispatcher.
4. `ApplicationRuntime_CompleteStartup()` performs the required-module gate,
   reset report, command handler, watchdog, and trial monitor setup.

Small logging helpers preserve the exact UART content while keeping policy
functions readable.

## Required MCU Initialization Order

The following stays visible in `main.c`:

```text
MX_GPIO_Init
MX_DMA_Init (custom only)
MX_USART2_UART_Init
MX_CAN1_Init
MX_ADC1_Init
MX_TIM8_Init
MX_TIM1_Init (custom only)
MX_USART3_UART_Init
MX_TIM2_Init
MX_SPI2_Init
ApplicationRuntime_Init
```

The independent watchdog remains intentionally absent from this list because
`WatchdogManager_Init()` starts it after application startup.

## Cooperative Processing Order

```text
SystemMonitor / SafetyInput / AnalogMonitor
-> MaintenanceAuthorization
-> Modbus
-> CanService / CanDispatcher
-> CAN diagnostics / protocol / update / telemetry
-> UART CommandHandler
-> OutputControl / PwmControl
-> verifier / update coordinator / persistent scheduler
-> StatusIndicator / Watchdog / ApplicationTrialMonitor
```

This order is copied without semantic changes. Dispatcher remains the sole CAN
RX owner.

## Concurrency and ISR Considerations

The runtime executes only in main context. Peripheral ISR ownership remains in
the existing HAL/service modules. It does not print from an ISR, alter IRQ
priorities, or add shared mutable interrupt state.

## Error Handling

- Required readiness failures keep INITIALIZING and preserve existing faults.
- Optional storage and communication modules remain disabled on failure.
- The runtime marks itself initialized only after the complete startup attempt.
- A premature process call is a safe no-op.
- Repeated initialization does not repeat media probes, module initialization,
  or output transitions.

## Diagnostics

Startup UART text remains byte-for-byte equivalent except where compiler layout
does not affect text. On-target diagnostics retain their non-actuating policy.
The runtime module does not add a diagnostic command.

## Rejected Alternatives

- Keeping all policy in `main.c`: obscures CubeMX ownership and makes review
  harder.
- Splitting each startup line into a new manager module: creates artificial
  modules and a larger dependency graph.
- Function-pointer scheduler tables: add indirection without changing the
  fixed safety-critical ordering.
- FreeRTOS: does not solve source ownership and expands timing/failure modes.
- Regenerating CubeMX files: would risk overwriting the reviewed direct HAL
  custom-board configuration.
