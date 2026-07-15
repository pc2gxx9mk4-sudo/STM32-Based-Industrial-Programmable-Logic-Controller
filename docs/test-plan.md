## Manual Test: System State Transitions

**Test ID:** TC-STATE-001  
**Requirement:** SYS-STATE-002, SYS-STATE-003, SYS-STATE-004  
**Hardware:** NUCLEO-F446RE  
**Interface:** USART2, 115200 baud

| Initial state | Command | Expected state | Result |
|---|---|---|---|
| STANDBY | `r` | RUNNING | PASS |
| RUNNING | `r` | RUNNING, request rejected | PASS |
| RUNNING | `s` | STANDBY | PASS |
| STANDBY | `s` | STANDBY, request rejected | PASS |
| Any valid state | `p` | Current state displayed | PASS |

**Conclusion:** Valid transitions were accepted and invalid transitions were rejected.

---------------------------------------------------------------------------------------------------------

## Manual Test: State-Driven Status Indicator

**Test ID:** TC-LED-001  
**Requirements:** SYS-LED-001 to SYS-LED-004  
**Hardware:** NUCLEO-F446RE  

| System state | Expected LED behavior | Result |
|---|---|---|
| STANDBY | Toggle every 1000 ms | PASS |
| RUNNING | Continuously on | PASS |
| RUNNING → STANDBY | Immediately return to slow blinking | PASS |

**Additional checks:**

- UART commands continued to operate: PASS
- UART heartbeat continued to operate: PASS
- No blocking delay was used: PASS

**Conclusion:** The status LED correctly followed the system state, and LED ownership was successfully moved from `SystemMonitor` to `StatusIndicator`.

---------------------------------------------------------------------------------------------------------

## Manual Test: Diagnostic Fault Management

**Test ID:** TC-FAULT-001  
**Requirements:** SYS-FAULT-001 to SYS-FAULT-006  
**Hardware:** NUCLEO-F446RE  
**Interface:** USART2, 115200 baud

| Initial condition | Command | Expected result | Result |
|---|---|---|---|
| STANDBY, no fault | `f` | Enter FAULT and record DIAGNOSTIC_TEST | PASS |
| FAULT active | `r` | Run request rejected | PASS |
| FAULT active | `f` | Second fault activation rejected | PASS |
| FAULT active | `d` | Display DIAGNOSTIC_TEST | PASS |
| FAULT active | `c` | Clear fault and enter STANDBY | PASS |
| STANDBY, no fault | `c` | Clear request rejected | PASS |

**Hardware observations:**

- STANDBY LED pattern: PASS
- FAULT fast-blink pattern: PASS
- UART diagnostics remained operational: PASS
- Controller did not automatically return to RUNNING after fault clearing: PASS

**Conclusion:** The diagnostic fault followed the complete safety path through `FaultManager`, `SystemStateMachine`, `StatusIndicator`, and the UART diagnostic interface.

---------------------------------------------------------------------------------------------------------

## Manual Test: Independent Watchdog and Reset Diagnostics

**Test ID:** TC-WDG-001  
**Requirements:** SYS-WDG-001 to SYS-WDG-005, SYS-RESET-001 to SYS-RESET-005  
**Hardware:** NUCLEO-F446RE  
**Watchdog configuration:** IWDG prescaler 16, reload 4095  
**Expected timeout:** Approximately 2 seconds  
**Interface:** USART2, 115200 baud

| Test condition | Action      | Expected result                                 | Result                                  |
| Normal application execution | Allow main loop to run for more than 10 seconds | Heartbeat continues and no reset occurs | PASS |
| STANDBY state | Continue normal operation | Watchdog is refreshed and controller remains in STANDBY | PASS |
| RUNNING state | Enter RUNNING and wait more than watchdog timeout | Controller remains in RUNNING without an unintended reset | PASS |
| Diagnostic watchdog test | Enter command `w` | Watchdog refresh is permanently disabled for the current boot | PASS |
| Refresh disabled | Wait for watchdog timeout | MCU resets automatically | PASS |
| Startup after watchdog reset | Observe UART output | Reset cause reports `INDEPENDENT_WATCHDOG` | PASS |
| Startup after reset | Observe application state | Controller starts safely in STANDBY with no active fault | PASS |

**Observed diagnostic output:**

```text
RESULT: watchdog reset armed
BOOT: Industrial Controller initialized
RESET_CAUSE: INDEPENDENT_WATCHDOG
STATE: STANDBY
FAULT: NONE

---------------------------------------------------------------------------------------------------------

## Manual Test: Debounced Safety Input

**Test ID:** TC-SAFE-001  
**Requirements:** SYS-SAFE-001 to SYS-SAFE-009  
**Hardware:** NUCLEO-F446RE  
**Input:** B1 USER button on PC13, active-low  
**Debounce interval:** 30 ms  
**Test repetitions:** 10

| Test condition | Action | Expected result | Result |
|---|---|---|---|
| STANDBY, no active fault | Press USER button for more than 30 ms | Enter FAULT and record SAFETY_INPUT | PASS — 10/10 |
| Safety fault active | Release USER button | Fault remains latched | PASS — 10/10 |
| Safety fault active | Enter `r` | RUN request rejected | PASS — 10/10 |
| Safety fault active | Enter `d` | Report `FAULT: SAFETY_INPUT` | PASS — 10/10 |
| Safety fault active | Enter `p` | Report `STATE: FAULT` | PASS — 10/10 |
| Button released | Enter `c` | Clear fault and return to STANDBY | PASS — 10/10 |
| Fault cleared | Observe status LED | Restore STANDBY slow-blink pattern | PASS — 10/10 |

**Observed diagnostic output:**

```text
FAULT: SAFETY_INPUT
STATE: FAULT
RESULT: state transition rejected
STATE: FAULT
RESULT: fault cleared
FAULT: NONE
STATE: STANDBY

---------------------------------------------------------------------------------------------------------

## Manual Test: RAM Fault History

**Test ID:** TC-HIST-001  
**Requirements:** SYS-HIST-001 to SYS-HIST-012  
**Hardware:** NUCLEO-F446RE  
**Storage:** 16-record static RAM ring buffer  
**Interface:** USART2, 115200 baud

### Basic event recording

| Test condition | Action | Expected result | Result |
|---|---|---|---|
| System startup | Enter `h` | Report `HISTORY: EMPTY` | PASS |
| No active fault | Activate safety input | Record one `ACTIVATED` event | PASS |
| Safety fault active | Enter `c` after releasing input | Record one `CLEARED` event | PASS |
| Two records stored | Enter `h` | Display records oldest to newest | PASS |
| Records stored | Enter `x` | Clear retained history | PASS |
| History cleared | Enter `h` | Report `HISTORY: EMPTY` | PASS |

**Observed output:**

```text
HISTORY: OLDEST_TO_NEWEST
#1 time=<value> ms fault=SAFETY_INPUT event=ACTIVATED state=FAULT
#2 time=<value> ms fault=SAFETY_INPUT event=CLEARED state=STANDBY

Ring-buffer overwrite test

Test repetitions: 9 fault activation and clear cycles
Total generated records: 18
Buffer capacity: 16

| Verification             | Expected result                               | Result |
| ------------------------ | --------------------------------------------- | ------ |
| Retained record count    | 16 records                                    | PASS   |
| Oldest retained sequence | `#3`                                          | PASS   |
| Newest retained sequence | `#18`                                         | PASS   |
| Retrieval order          | Continuous sequence from `#3` to `#18`        | PASS   |
| Event order              | `ACTIVATED` and `CLEARED` alternate correctly | PASS   |
| Watchdog operation       | No unintended reset during testing            | PASS   |

Conclusion:

The RAM-based fault-history module correctly records accepted activation and
clear events, preserves chronological retrieval order, clears records through
the public interface, and overwrites the oldest entries when the fixed
16-record capacity is exceeded.