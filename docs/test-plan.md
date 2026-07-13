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