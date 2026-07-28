# Modbus RTU Register Map

## Document Information

| Item | Value |
|---|---|
| Map version | 1.0 (`0x0100`) |
| Unit address | Runtime configuration, valid range 1–247; direct default 1 |
| Serial profile | 38400 baud, 8E1 |
| Supported functions | 0x03, 0x04 |
| Write policy | Read-only |
| Register byte order | Big-endian |
| 32-bit word order | High register first |

Addresses in protocol frames are zero-based. Documentation or HMI tools that
display 3xxxx/4xxxx reference notation may add a human-facing offset; the wire
address remains the hexadecimal value below.

## Holding Registers — Function 0x03

These registers describe the fixed communication profile. They are not
writable in map version 1.0.

| Address | Name | Value/encoding |
|---:|---|---|
| 0x0000 | Map version | `0x0100` |
| 0x0001 | Unit address | Active startup value, 1–247 |
| 0x0002 | Baud rate | `38400` |
| 0x0003 | Serial format | `1` = 8E1 |
| 0x0004 | Control policy | `0` = read-only |
| 0x0005 | t1.5 microseconds | `750` |
| 0x0006 | t3.5 microseconds | `1750` |
| 0x0007 | Maximum RTU ADU bytes | `256` |
| 0x0008 | Supported functions | bit 0=0x03, bit 1=0x04 |

Any range outside 0x0000–0x0008 returns exception 0x02.

## Input Registers — Function 0x04

| Address | Name | Encoding |
|---:|---|---|
| 0x0000 | System state | Stable code below |
| 0x0001 | Active fault | Stable code below |
| 0x0002 | Status flags | Bit field below |
| 0x0003 | Reset cause | Stable code below |
| 0x0004 | Safety input active | 0/1; unavailable is active |
| 0x0005 | Digital output ready | 0/1 |
| 0x0006 | Digital output enabled | 0/1 |
| 0x0007 | Analog channel 0 valid | 0/1 |
| 0x0008 | Analog channel 0 range | Stable code below |
| 0x0009 | Analog channel 0 mV high | `voltage_mv[31:16]` |
| 0x000A | Analog channel 0 mV low | `voltage_mv[15:0]` |
| 0x000B | Analog channel 0 latest raw | unsigned |
| 0x000C | Analog channel 0 filtered raw | unsigned |
| 0x0010 | PWM channel 0 requested % | 0–100 |
| 0x0011 | PWM channel 0 applied % | 0–100 |
| 0x0012 | PWM channel 1 requested % | 0–100 |
| 0x0013 | PWM channel 1 applied % | 0–100 |
| 0x0014 | PWM channel 2 requested % | 0–100 |
| 0x0015 | PWM channel 2 applied % | 0–100 |
| 0x0016 | PWM channel 3 requested % | 0–100 |
| 0x0017 | PWM channel 3 applied % | 0–100 |
| 0x0018 | PWM bank ready | 0/1 |
| 0x0019 | PWM channel count | current value 4 |

Two separate contiguous ranges exist: 0x0000–0x000C and 0x0010–0x0019. A
single request may not cross the undefined 0x000D–0x000F gap.

## Stable System-State Codes

| Code | State |
|---:|---|
| 0x0000 | INITIALIZING |
| 0x0001 | STANDBY |
| 0x0002 | RUNNING |
| 0x0003 | FAULT |
| 0xFFFF | UNKNOWN |

## Stable Fault Codes

| Code | Fault |
|---:|---|
| 0x0000 | NONE |
| 0x0001 | DIAGNOSTIC_TEST |
| 0x0002 | SAFETY_INPUT |
| 0x0003 | ANALOG_UNDER_RANGE |
| 0x0004 | ANALOG_OVER_RANGE |
| 0x0007 | INTERNAL_MONITOR_FAILURE |
| 0xFFFE | INTERNAL_UNMAPPED |

`FAULT_OUTPUT_CONTROL` and `FAULT_ANALOG_MEASUREMENT_INVALID` map to
`INTERNAL_MONITOR_FAILURE`. Internal enum ordinals are never transmitted.

## Status Flags at 0x0002

| Bit | Meaning when 1 |
|---:|---|
| 0 | Active fault present |
| 1 | Safety input active or unavailable |
| 2 | Analog channel 0 measurement valid |
| 3 | Digital output bank ready |
| 4 | Digital output currently enabled |
| 5 | PWM bank ready |
| 6 | Modbus map is read-only |
| 7–15 | Reserved, zero |

## Analog Range Codes

| Code | Range |
|---:|---|
| 0x0000 | NOT_VALID / INITIALIZING / STALE |
| 0x0001 | NORMAL |
| 0x0002 | UNDER_RANGE |
| 0x0003 | OVER_RANGE |
| 0xFFFF | UNKNOWN |

## Reset-Cause Codes

| Code | Reset cause |
|---:|---|
| 0x0000 | UNKNOWN |
| 0x0001 | POWER_ON_OR_BROWNOUT |
| 0x0002 | PIN |
| 0x0003 | SOFTWARE |
| 0x0004 | INDEPENDENT_WATCHDOG |
| 0x0005 | MULTIPLE |
| 0xFFFF | INTERNAL_UNMAPPED |

Reset causes are mapped explicitly from `ResetDiagnostics`; internal enum
ordinals are not a wire contract.

## Exception Behavior

| Condition | Exception |
|---|---:|
| Unsupported function | 0x01 |
| Undefined or crossing register range | 0x02 |
| Quantity 0, quantity >125, malformed request | 0x03 |
| Required application snapshot unavailable | 0x04 |

CRC failure, foreign address, broadcast address, and RTU timing violations do
not receive an exception response.
