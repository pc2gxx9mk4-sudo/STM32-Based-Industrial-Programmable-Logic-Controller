# Runtime Configuration Design

## Architecture Position

```text
FramDevice -> PersistentConfiguration_Load(schema=1)
                         |
                         v
              RuntimeConfiguration
              - parse + validate
              - persistent/default source
              - one immutable value snapshot
                 |       |       |        |
                 v       v       v        v
           CanAddressing Modbus telemetry AnalogMonitor
                 |
        CanService/protocol/diagnostic/update
```

The low-level persistent store remains format-agnostic. This module owns only
application schema and startup policy. It performs no media write and no
peripheral access.

## Public Data and Policy

`RuntimeConfigurationValues` contains the two communication addresses, three
periods, and an `AnalogInputBankConfiguration`. A target policy supplies:

- whether a persistent record is mandatory;
- reviewed defaults;
- exact supported analog channel count; and
- per-channel minimum/maximum bounds for every configurable analog scalar.

The current direct profile defaults are node 1, Modbus unit 1, 100/500/1000 ms
telemetry, and the existing one-channel PA0 3300/4095 mV profile. Its analog
limits admit bounded calibration while retaining the reviewed ADC/unit and
plausible thresholds. The relocated application sets `persistent_required`.

## Initialization State Machine

```text
validate policy/defaults
  -> invalid: NOT_READY / INVALID_POLICY
  -> call PersistentConfiguration_Load(schema 1, 84 bytes)
       -> LOADED or RECOVERED
            -> decode exact payload
            -> validate common and profile bounds
                 -> valid: READY / PERSISTENT
                 -> invalid: fallback or REQUIRED_FAILURE
       -> other load result
            -> fallback or REQUIRED_FAILURE
```

Defaults are copied before load. Therefore diagnostics can start safely even
when production readiness fails. `ready` alone controls whether the main state
machine may leave INITIALIZING. Values never change after `Init()`.

## CAN Addressing

`CanAddressing` is a small startup singleton initialized with the selected node
ID. It exposes functions for all six application IDs and three staging IDs.
The existing compile-time macros remain the node-1 protocol baseline and
documentation constants; runtime code uses getters.

All consumers are changed together:

- main constructs the exact three-ID normal receive filter list;
- `CanProtocol` matches request and builds response IDs;
- `CanProtocolDiagnostic` generates requests and correlates responses;
- `CanTelemetry` builds and observes four telemetry/event IDs;
- `CanUpdateTransport` builds and routes control/data/response IDs.

Dispatcher ownership does not change. It continues to call each handler and is
still the sole application caller of `CanService_TryReceive()`.

## Consumer APIs

Backward-compatible default wrappers remain for existing host tests:

- `AnalogMonitor_Init()` uses its compile-time channel; new
  `AnalogMonitor_InitWithConfiguration()` accepts one validated channel.
- `CanTelemetry_Init()` uses protocol defaults; new
  `CanTelemetry_InitWithConfiguration()` accepts three periods.
- `ModbusApplication_Init()` uses unit 1; new
  `ModbusApplication_InitWithUnitAddress()` applies one unit and configures the
  register map to report it.

The target main calls configured APIs. Consumers validate again so a caller
cannot bypass their local invariants.

## Processing and Concurrency

All work occurs during startup in main context. No ISR sees configuration while
it is mutable. Once ADC/CAN/Modbus initialization begins, runtime values are
read-only. No lock, heap, queue, DMA, RTOS object, or blocking delay is added.

## Initialization Order

```text
state/fault/output/PWM safe initialization
-> StorageSpiBus / FramDevice / PersistentConfiguration
-> RuntimeConfiguration
-> CanAddressing
-> AnalogMonitor configured init
-> remaining persistent owners
-> Modbus configured init
-> CanService exact filters
-> protocol / telemetry configured init / update / dispatcher
-> INITIALIZATION_COMPLETE only when runtime config is ready
```

On the current board the absent F-RAM yields optional defaults. On relocated
production, the same absence retains INITIALIZING and safe outputs.

## Diagnostics

The UART `e` page adds one compact line containing required/ready/source/result,
addresses, periods, analog count, schema/load result, and counters. CAN and
Modbus diagnostics naturally expose active IDs/unit through their normal
behavior. No diagnostic reloads or stores configuration.

## Failure Handling

- Invalid policy/default: not ready; values remain zeroed; startup held.
- Optional load failure: complete reviewed defaults, degraded diagnostic.
- Required load failure: safe defaults only for diagnostics, not ready, remain
  INITIALIZING.
- Invalid persistent payload: never partially applied.
- Consumer rejection: that consumer remains disabled; production readiness is
  false and startup remains safe.
- Node change cannot strand mixed consumers because one address owner is
  initialized before all of them.

## Resource Bounds

- payload buffer: 84 bytes;
- values and policy: fixed structs for at most two analog channels;
- no retained duplicate media buffer after initialization;
- parser loop: exactly two channel records;
- counters: saturated `uint32_t`.

## Rejected Alternatives

- Applying opaque bytes directly in `main.c`: duplicates validation and makes
  schema evolution untestable.
- Runtime mutable settings: unsafe while filters, queues, and ADC state are
  active; reset-bound application is deterministic.
- Persisting safety debounce/PWM/update-security values: a corrupted or
  operator-selected record must not weaken these controls.
- Falling back to defaults in production without a visible readiness gate:
  this can create address/calibration ambiguity between commissioned devices.
- Encoding configuration in C structure layout: padding, alignment, and host
  endianness are not a stable media format.
