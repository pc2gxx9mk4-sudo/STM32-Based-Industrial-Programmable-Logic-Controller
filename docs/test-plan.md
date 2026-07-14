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