# Application Runtime Ownership Requirements

## Problem Statement

`Core/Src/main.c` currently contains 1,383 lines and owns application policy,
module configuration, diagnostics, persistent-storage startup, communication
startup, safety callbacks, and the complete cooperative scheduler. This hides
the CubeMX peripheral initialization sequence and makes generated-file review
unnecessarily difficult.

The firmware needs one application-owned runtime boundary while retaining the
CubeMX-shaped `main.c`, the existing bare-metal scheduler, and every reviewed
startup and fail-safe behavior.

## Scope

### In Scope

- retain HAL, clock, `MX_*_Init()`, infinite-loop, `Error_Handler()`, and USER
  CODE regions in `Core/Src/main.c`;
- move application includes, configurations, callbacks, readiness state,
  diagnostics, module initialization, and bounded loop processing to
  `app/application_runtime`;
- preserve the exact peripheral, module, and main-loop order;
- preserve reset-cause capture before `HAL_Init()`;
- add structural regression coverage for the ownership boundary;
- support both NUCLEO and `INDUSTRIAL_CUSTOM_BOARD` builds.

### Out of Scope

- changing any pin, clock, peripheral parameter, protocol byte, timeout,
  diagnostic command, safe-state policy, or module public API;
- introducing FreeRTOS, interrupts for business policy, dynamic allocation, or
  blocking delays;
- regenerating the `.ioc` or any CubeMX source;
- changing the immutable bootloader runtime;
- merging to `main`.

## Functional Requirements

| ID | Requirement |
|---|---|
| ART-FR-001 | `main.c` shall expose the HAL/CubeMX startup sequence without application-module implementation details. |
| ART-FR-002 | `ApplicationRuntime_CaptureResetCause()` shall capture and clear reset flags before `HAL_Init()`. |
| ART-FR-003 | `ApplicationRuntime_Init()` shall run once after all required `MX_*_Init()` calls. |
| ART-FR-004 | `ApplicationRuntime_Process()` shall execute one bounded cooperative application iteration. |
| ART-FR-005 | The runtime shall retain the current safety/input-first, communication, output, persistence, indication, watchdog, and trial-monitor order. |
| ART-FR-006 | `CanDispatcher` shall remain the only production caller of `CanService_TryReceive()`. |
| ART-FR-007 | Both board profiles shall use the same application-runtime implementation. |
| ART-FR-008 | `main.c` shall contain no direct application-module initialization or processing other than the three runtime API calls. |
| ART-FR-009 | `main.c` shall remain at or below 450 lines after the refactor. |

## Safety Requirements

| ID | Requirement |
|---|---|
| ART-SR-001 | GPIO safe levels and all `MX_*_Init()` calls shall complete before application initialization. |
| ART-SR-002 | State machine, fault manager, and output safe-state initialization shall precede command processing. |
| ART-SR-003 | Each runtime iteration shall process safety and analog inputs before any command path. |
| ART-SR-004 | Output enforcement shall precede persistent-storage work and watchdog refresh. |
| ART-SR-005 | Calling `ApplicationRuntime_Process()` before successful initialization shall perform no work. |
| ART-SR-006 | The refactor shall not automatically enter RUNNING, clear a fault, set nonzero PWM, enable the output driver, or write optional media during diagnostic startup. |
| ART-SR-007 | Initialization failures shall retain the existing fail-closed module behavior and startup hold. |

## Timing and Resource Requirements

- No new blocking call, `HAL_Delay()`, heap allocation, recursion, or unbounded
  loop is permitted.
- One `ApplicationRuntime_Process()` call performs exactly one existing main
  loop iteration.
- Static runtime state shall be fixed-size and initialized deterministically.
- Tick arithmetic remains owned by the existing modules and uses
  `HAL_GetTick()` as before.

## Interfaces

```c
void ApplicationRuntime_CaptureResetCause(void);
bool ApplicationRuntime_Init(void);
void ApplicationRuntime_Process(void);
```

`ApplicationRuntime_Init()` reports whether the runtime API accepted startup;
individual optional-module readiness continues to be reported through existing
diagnostics and fail-closed state.

## Failure Behavior

- Duplicate initialization returns the existing initialized result without
  restarting modules or outputs.
- Processing before initialization returns immediately.
- A required-module failure keeps the state machine in INITIALIZING exactly as
  before.
- Optional communication or storage failures remain locally disabled and are
  reported without weakening output safety.

## Acceptance Criteria

1. The structural test proves the CubeMX-shaped `main.c` ownership and call
   ordering.
2. `main.c` is no more than 450 lines.
3. `git diff --check`, the complete host suite, factory tests, both board
   profiles, and direct/relocated/bootloader regression builds pass.
4. Every ELF remains inside its exact frozen partition.
5. CAN receive ownership search remains unchanged.
6. Hardware tests are not rerun unless a uniquely identified safe target is
   available; unavailable tests are recorded honestly.

## Assumptions and Open Questions

- The direct HAL peripheral files remain checked-in and are not regenerated.
- This is an ownership refactor, not a behavior redesign.
- No open protocol or electrical decision is introduced.
