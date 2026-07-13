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