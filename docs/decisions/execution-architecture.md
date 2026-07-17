# Decision: Cooperative Bare-Metal Execution Architecture

## Status

Status: APPROVED FOR THE CURRENT FIRMWARE ROADMAP

Date: 2026-07-17

## Decision

Continue the cooperative bare-metal main loop. FreeRTOS is not planned for the
remaining analog, Modbus RTU, persistent storage, staged-image, or boot/recovery
modules unless a formal review proves that cooperative execution cannot meet an
approved requirement safely.

## Rationale

- Current work is periodic/event-driven and uses bounded state machines.
- CAN queues, leases, PWM ramps, debounce, telemetry and ADC scheduling already
  have explicit ownership and host-testable timing.
- RAM and Flash use remain small relative to STM32F446RET6 capacity.
- One execution context simplifies safe ordering, faults, watchdog refresh and
  peripheral ownership.
- Tasks, priorities, stacks, synchronization, RTOS tick and priority inversion
  would expand verification without solving a demonstrated problem.
- The bootloader should remain minimal and RTOS-independent even if a future
  application changes architecture.

## Mandatory Cooperative Rules

- No runtime `HAL_Delay()` or unbounded wait.
- Every `Process()` call has bounded work and fixed resources.
- ISR code only transfers bounded data or flags/counters.
- UART, CAN, Modbus, storage and update use non-blocking state machines.
- Each peripheral and queue has one owner.
- Flash/NOR work is sliced so watchdog and safe-output processing continue.
- Main-loop worst-case service intervals are measured before completion.

## Re-evaluation Triggers

A formal RTOS review occurs only if an approved blocking third-party stack
cannot be adapted, measured main-loop latency violates a frozen deadline after
bounded refactoring, multiple domains require proven preemption, crypto cannot
be safely time-sliced, task isolation becomes a product requirement, or a
customer/certification strategy explicitly requires an RTOS.

## Requirements If Later Approved

A dedicated architecture branch shall define static tasks, priorities, periods,
stack budgets, overflow handling, static IPC, ISR priority rules, watchdog
health voting, inversion/deadlock analysis, scheduler-failure safe outputs,
HAL timebase ownership, and a complete migration/regression plan.

No module may privately introduce FreeRTOS merely to wrap blocking code.

## Consequence

Remaining modules stay bounded services/state machines with explicit ownership.
This preserves a possible future migration without an unnecessary rewrite now.
