# Industrial Controller CAN Application Protocol

## 1. Document Information

| Item | Value |
|---|---|
| Document | Industrial Controller CAN Application Protocol |
| Protocol version | 1.0 |
| Transport | Classic CAN 2.0B |
| Identifier format | 11-bit standard identifier |
| Maximum payload | 8 bytes |
| Default bitrate | 500 kbit/s |
| Byte order | Little-endian for multi-byte values |
| Controller platform | STM32F446RE prototype |
| Status | Initial production-oriented protocol specification |

---

## 2. Purpose

This document defines the application-level CAN protocol used between the
industrial controller and an external supervisory device.

Possible supervisory devices include:

- PC-based configuration software
- industrial gateway
- HMI
- PLC supervisory controller
- CAN-to-Ethernet gateway
- production test fixture

The protocol provides:

- controller discovery and version reporting
- exclusive remote-control ownership
- communication watchdog supervision
- RUN and STANDBY control
- fail-safe PWM duty-cycle control
- fault clearing
- status monitoring
- analog measurement reporting
- diagnostic information
- fault event reporting
- protocol versioning
- duplicate-frame handling
- explicit ACK and NACK responses
- future bootloader and firmware-update separation

This protocol is not responsible for direct CAN peripheral access.
Hardware-level CAN transmission and reception remain owned by `CanService`.

---

## 3. Architectural Position

The intended software architecture is:

```text
Application
├── CanProtocol
├── SystemStateMachine
├── FaultManager
├── AnalogMonitor
├── PwmControl
└── SystemMonitor
        │
        ▼
Service
└── CanService
        │
        ▼
STM32 HAL CAN Driver
        │
        ▼
CAN1 Peripheral

Responsibilities are separated as follows.

3.1 CanService

CanService shall only:

configure the CAN peripheral and receive filters
start and stop CAN hardware
send raw CAN frames
receive raw CAN frames
report CAN hardware readiness
report CAN hardware error state
recover from supported CAN hardware errors
maintain transport-level statistics

CanService shall not:

interpret application command opcodes
change the system state
set PWM duty cycle
clear controller faults
enforce remote-control ownership
implement command timeout behavior
3.2 CanProtocol

CanProtocol shall:

validate application frame identifiers
validate protocol version
validate payload length
validate reserved fields
validate command parameters
detect duplicate requests
enforce remote-control ownership
enforce communication lease timeout
dispatch valid commands to application modules
create ACK and NACK responses
maintain protocol diagnostic counters
provide stable wire encoders used by responses and telemetry
3.3 CanTelemetry

CanTelemetry shall:

publish periodic status, analog, and diagnostic frames
publish best-effort fault events
rate-limit its own periodic traffic
observe internal-loopback telemetry frames routed by CanDispatcher
defer transmission while command responses or diagnostics have priority

CanTelemetry shall not read the CAN receive FIFO, modify controller state, or
perform local safety actions.

3.4 Application modules

Application modules remain the authority for their own behavior.

Examples:

SystemStateMachine decides whether a RUN request is legal.
FaultManager decides whether a fault can be cleared.
PwmControl validates and applies a requested duty cycle.
AnalogMonitor owns analog filtering and measurement validity.

CanProtocol shall not bypass these APIs or directly modify private module
state.

4. Design Principles

The protocol shall follow these principles:

All processing shall be non-blocking.
Every command request shall receive exactly one response.
Invalid commands shall never modify controller state.
Output-changing commands require valid remote-control ownership.
Communication loss shall result in a defined safe state.
Duplicate requests shall not execute a command more than once.
External protocol values shall remain stable even if internal enum values
change.
Reserved fields shall be transmitted as zero and validated on reception.
All multi-byte values shall use little-endian byte order.
Bootloader traffic shall use a separate identifier range and protocol.
Diagnostic behavior shall be observable through counters and status flags.
Safety shutdown shall not depend on successful CAN transmission.
5. Network Assumptions

Protocol version 1.0 assumes:

one industrial controller node
one active supervisory master at a time
a trusted physical CAN network
classic CAN with an 8-byte payload
a default bitrate of 500 kbit/s
standard 11-bit identifiers

Multiple supervisory devices may be physically present, but only one client
may own the remote-control lease at a time.

Classic CAN does not provide authentication, confidentiality, or encryption.
The control lease prevents accidental multi-master control conflicts, but it
is not a cybersecurity mechanism.

6. Node Addressing

Each industrial controller shall have a configurable node identifier.

Valid node ID: 1 through 31
Reserved node ID: 0

The direct development profile defaults to:

Node ID = 1

Runtime-configuration schema 1 supplies the node ID from validated F-RAM
configuration during startup. The direct development image uses the reviewed
node-1 default when persistence is optional and unavailable. The relocated
production image requires one valid provisioned record and otherwise remains
in INITIALIZING with safe outputs. The selected node is immutable until reset;
there is no live node-change command in protocol 1.0.

7. CAN Identifier Allocation

Each identifier block reserves 32 identifiers so the lower five bits can hold
the node ID.

Direction	Base ID	Actual ID	Purpose
Master → controller	0x200	0x200 + node_id	Command request
Controller → master	0x220	0x220 + node_id	Command response
Controller → bus	0x240	0x240 + node_id	Periodic status
Controller → bus	0x260	0x260 + node_id	Analog telemetry
Controller → bus	0x280	0x280 + node_id	Fault event
Controller → bus	0x2A0	0x2A0 + node_id	Diagnostic telemetry

For node ID 1:

Purpose	Identifier
Command request	0x201
Command response	0x221
Periodic status	0x241
Analog telemetry	0x261
Fault event	0x281
Diagnostic telemetry	0x2A1

The identifier range 0x600 through 0x67F is reserved for the future
bootloader protocol.

The application firmware shall not process bootloader identifiers as normal
control commands.

Application-side candidate staging uses a separate, maintenance-authorized
protocol on node-specific IDs `0x300`, `0x320`, and `0x340`. Its layouts are
defined in `docs/protocols/can-firmware-update.md`. It does not add opcodes to
this control protocol and does not consume the bootloader-reserved range.

8. Protocol Version Encoding

Byte 0 of every application frame contains the protocol version.

Bits 7:4 = major version
Bits 3:0 = minor version

Protocol version 1.0 is encoded as:

0x10

Compatibility rules:

A different major version shall be rejected.
A newer minor version may be accepted only if all received reserved fields
are zero and the command format is known.
Unknown commands shall return UNSUPPORTED_COMMAND.
The controller shall never guess the meaning of unknown fields.
9. Command Request Frame

Command requests use:

CAN ID = 0x200 + node_id
DLC = 8
9.1 Request payload
Byte	Field	Description
0	Protocol version	0x10 for version 1.0
1	Sequence number	Request sequence, 0–255
2	Command opcode	Command being requested
3	Client ID	Supervisory client identifier
4	Session token	Required for protected control commands
5	Parameter 0	Command-specific
6	Parameter 1	Command-specific
7	Parameter 2	Command-specific
9.2 Request rules
DLC shall be exactly 8.
Client ID 0 is reserved and shall be rejected.
Reserved command parameters shall be zero.
The sequence number wraps naturally from 255 to 0.
The controller shall validate the entire request before changing state.
Only one request frame shall be processed per CanProtocol_Process() call.
The receive path shall never block waiting for another frame.
10. Command Response Frame

Command responses use:

CAN ID = 0x220 + node_id
DLC = 8
### 10.1 Response payload

| Byte | Field | Description |
|---:|---|---|
| 0 | Protocol version | Controller protocol version |
| 1 | Sequence number | Echo of request sequence |
| 2 | Command opcode | Echo of request command |
| 3 | Result code | ACK or NACK reason |
| 4 | Client ID | Echo of request client ID |
| 5 | Response data 0 | Command-specific |
| 6 | Response data 1 | Command-specific |
| 7 | Response data 2 | Command-specific |

A result code of `0x00` means the command was accepted.

Any nonzero result code means the command was rejected or could not be
completed.

Response bytes 5 through 7 are defined separately for each command.

When a command does not use one or more response-data bytes, those bytes
shall be transmitted as zero.

The session token is not a permanent field in every response. Commands that
create, validate, or report a control session shall explicitly define the
session token in their command-specific response data.

11. Result Codes
Code	Name	Meaning
0x00	OK	Command completed successfully
0x01	INVALID_VERSION	Unsupported protocol version
0x02	INVALID_LENGTH	Incorrect DLC
0x03	UNSUPPORTED_COMMAND	Unknown opcode
0x04	INVALID_PARAMETER	Parameter outside allowed range
0x05	RESERVED_FIELD_NONZERO	Reserved field was not zero
0x06	INVALID_STATE	Command not permitted in current state
0x07	ACTIVE_FAULT	Active fault prevents command
0x08	CONTROL_NOT_OWNED	Client does not own control lease
0x09	INVALID_SESSION	Session token is incorrect
0x0A	CONTROL_BUSY	Another client owns control
0x0B	NOT_READY	Required subsystem is not initialized
0x0C	TX_BUSY	Response could not be queued immediately
0x0D	INTERNAL_ERROR	Internal operation failed
0x0E	DUPLICATE_CONFLICT	Sequence reused with different content
0x0F	RATE_LIMITED	Command rate exceeded allowed limit

Result codes are part of the external protocol and shall not directly expose
STM32 HAL return values.

12. Client and Control-Lease Model

Output-changing commands require exclusive control ownership.

12.1 Client ID

The supervisory application chooses a nonzero client ID:

Valid client ID: 1 through 255
Reserved: 0

The client ID identifies a supervisory application instance. It is not a
security credential.

12.2 Control acquisition

The client acquires control using ACQUIRE_CONTROL.

When accepted, the controller returns a nonzero session token.

12.3 Session token

The session token shall:

be nonzero
change whenever a new control lease is granted
be required by all protected commands
become invalid when the lease expires
become invalid when control is released
become invalid after controller reset
not be treated as cryptographic authentication
12.4 Lease timeout

The control lease shall have a finite timeout.

Initial limits:

Minimum lease: 100 ms
Maximum lease: 5000 ms
Default lease: 1000 ms

A valid KEEPALIVE command renews the lease.

When the lease expires while remote control is active:

PWM output shall be forced immediately to 0%.
The state machine shall receive a STANDBY request.
A communication-timeout diagnostic shall be recorded.
The session token shall become invalid.
A fault event or diagnostic event shall be transmitted when possible.
Safe shutdown shall occur even if CAN transmission is unavailable.

The timeout shall be checked using unsigned tick subtraction so timer
wraparound does not break the timeout logic.

13. Command Definitions
13.1 PING
Opcode: 0x01
Protection: None

Request parameters:

Byte	Value
4	0x00
5	0x00
6	0x00
7	0x00

Response:

Byte	Meaning
5	Firmware major version
6	Firmware minor version
7	Firmware patch version

Purpose:

verify communication
identify firmware version
detect incompatible software
13.2 ACQUIRE_CONTROL
Opcode: 0x10
Protection: None

Request:

Byte	Meaning
4	Must be 0x00
5	Requested lease, low byte
6	Requested lease, high byte
7	Options, currently 0x00

The lease value is expressed in milliseconds and is little-endian.

Example for 1000 ms:

Byte 5 = 0xE8
Byte 6 = 0x03

Response on success:

Byte	Meaning
5	New session token
6	Effective lease duration in milliseconds, low byte
7	Effective lease duration in milliseconds, high byte

The effective lease duration is an unsigned 16-bit little-endian value. This
layout supports the complete 100 through 5000 millisecond range without
quantization or saturation.

The control-active condition is reported by the GET_STATUS control-active flag.

The command shall return CONTROL_BUSY if another client owns an active
lease.

13.3 KEEPALIVE
Opcode: 0x11
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5–7	Reserved, must be zero

The command renews the existing control lease.

It shall not:

start the controller
clear faults
change PWM duty
create a new session

Response on success:

Byte	Meaning
5	Current session token
6	Remaining lease duration in milliseconds, low byte
7	Remaining lease duration in milliseconds, high byte

The remaining duration is an unsigned 16-bit little-endian value.
13.4 RELEASE_CONTROL
Opcode: 0x12
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5–7	Reserved, must be zero

On acceptance:

PWM output shall immediately become 0%.
The controller shall request STANDBY.
The control lease shall be cleared.
The session token shall become invalid.

Response bytes 5 through 7 shall be zero.
13.5 RUN
Opcode: 0x20
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5–7	Reserved, must be zero

The protocol shall call:

SystemStateMachine_HandleEvent(
    SYSTEM_EVENT_RUN_REQUEST
);

The command shall be rejected when:

an active fault prevents RUN
the safety input is not valid
required monitoring data is invalid
the state machine rejects the transition
control ownership is invalid

The protocol shall never directly write the state-machine state variable.

The debounced safety interlock shall be inactive before RUN is accepted.

The current application requirements do not define analog-filter
initialization as a universal RUN interlock. An initializing analog measurement
shall therefore not, by itself, reject RUN. A confirmed analog fault remains an
active fault and shall reject RUN.

Response on success:

Byte	Meaning
5	Resulting protocol state code
6–7	Reserved, zero

13.6 STANDBY
Opcode: 0x21
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5–7	Reserved, must be zero

The protocol shall request a controlled transition to STANDBY.

PWM shutdown shall not wait for a successful response transmission.

Response on success:

Byte	Meaning
5	Resulting protocol state code
6–7	Reserved, zero

13.7 CLEAR_FAULT
Opcode: 0x22
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5–7	Reserved, must be zero

The protocol shall call the public fault-manager clear API.

The command shall be rejected when:

the physical fault condition remains active
the fault is not remotely clearable
the system state does not permit clearing
the session is invalid

A successful fault clear shall not automatically enter RUNNING state.

Response on success:

Byte	Meaning
5	Resulting protocol state code
6	Resulting protocol fault code
7	Reserved, zero

13.8 SET_PWM_DUTY
Opcode: 0x30
Protection: Active session required

Request:

Byte	Meaning
4	Active session token
5	Requested duty cycle, 0–100
6–7	Reserved, must be zero

The command shall call:

PwmControl_SetDutyPercent(
    requested_duty
);

The command changes the requested duty target.

The physical output remains controlled by PwmControl_Process() and its:

ramp behavior
state-machine permission
active-fault permission
immediate fail-safe shutdown

Response on success:

Byte	Meaning
5	Reserved, zero
6	Accepted requested duty
7	Current applied duty

A successful response means the target was accepted. It does not mean the
ramp has already reached the requested duty.

13.9 GET_STATUS
Opcode: 0x31
Protection: None

Request:

Byte	Meaning
4–7	Reserved, must be zero

Response:

Byte	Meaning
5	Current protocol state code
6	Active protocol fault code
7	Status flags

This command provides an immediate snapshot. Periodic status frames are still
published independently.

13.10 GET_ANALOG
Opcode: 0x32
Protection: None

Request:

Byte	Meaning
4–7	Reserved, must be zero

Response:

Byte	Meaning
5	Voltage low byte
6	Voltage high byte
7	Analog quality flags

Voltage is reported in millivolts using little-endian byte order.

Response byte 7 uses the same analog quality flags as periodic analog
telemetry. Voltage values above `UINT16_MAX` saturate before encoding.

13.11 GET_DIAGNOSTICS
Opcode: 0x33
Protection: None

Request:

Byte	Meaning
4	Diagnostic page
5–7	Reserved, must be zero

Diagnostic information is divided into pages because classic CAN provides
only eight data bytes.

On success, response byte 5 echoes the requested page. Except for page 13,
response bytes 6 and 7 contain one saturating 16-bit little-endian value:

| Page | Bytes 6–7 |
|---:|---|
| 0 | Received protocol requests |
| 1 | Accepted protocol requests |
| 2 | Rejected protocol requests |
| 3 | Duplicate requests |
| 4 | Duplicate conflicts |
| 5 | Protocol response transmit failures |
| 6 | Communication timeouts |
| 7 | Internal protocol errors |
| 8 | Successful CAN transmissions |
| 9 | Successful CAN receptions |
| 10 | CAN transmit-mailbox unavailable events |
| 11 | CAN HAL transmit failures |
| 12 | CAN HAL receive failures |

Page 13 returns the live CAN receive error counter in byte 6 and transmit error
counter in byte 7. Page values above 13 return `INVALID_PARAMETER`.

14. Protocol State Codes

External protocol state codes shall remain stable.

Code	Name
0x00	INITIALIZING
0x01	STANDBY
0x02	RUNNING
0x03	FAULT
0x04	MAINTENANCE
0x05	BOOTLOADER
0xFF	UNKNOWN

The implementation shall explicitly map internal SystemState values to
these protocol values.

It shall not transmit the raw internal enum value.

15. Protocol Fault Codes

External protocol fault values shall be explicitly mapped from internal
fault-manager values.

Initial allocation:

Code	Name
0x00	NONE
0x01	DIAGNOSTIC_TEST
0x02	SAFETY_INPUT
0x03	ANALOG_UNDER_RANGE
0x04	ANALOG_OVER_RANGE
0x05	COMMUNICATION_TIMEOUT
0x06	WATCHDOG_RESET
0x07	INTERNAL_MONITOR_FAILURE
0x08	CAN_BUS_OFF
0xFE	INTERNAL_UNMAPPED
0xFF	UNKNOWN

The final mapping shall be updated when the internal fault enumeration is
reviewed.

Unknown internal fault values shall be transmitted as INTERNAL_UNMAPPED
rather than cast directly.

The local `FAULT_ANALOG_MEASUREMENT_INVALID` condition maps to
`INTERNAL_MONITOR_FAILURE`. This mapping reports that a previously valid
measurement became unavailable without changing any protocol 1.0 frame
layout or the `0x10` protocol-version byte.

16. Periodic Status Frame

Periodic status uses:

CAN ID = 0x240 + node_id
DLC = 8
Default period = 100 ms

Payload:

Byte	Field
0	Protocol version
1	Status rolling counter
2	Protocol state code
3	Protocol fault code
4	Requested PWM duty
5	Applied PWM duty
6	Status flags
7	Control lease remaining in units of 10 ms, saturated at 255

Status rolling counter increments for each transmitted status frame and wraps
from 255 to 0.

An active nonzero lease remainder uses ceiling division, so 1 through 10 ms
encode as one unit. An inactive lease encodes zero.

16.1 Status flags
Bit	Meaning
0	PWM subsystem ready
1	Physical controlled output currently enabled
2	Remote-control lease active
3	Analog measurement valid
4	CAN error-warning state
5	CAN error-passive state
6	CAN bus-off occurred or is active
7	Watchdog reset detected at boot

Status publication shall be non-blocking.

If no CAN transmit mailbox is available, the status frame may be skipped and
a diagnostic counter shall increment.

The application shall not block waiting to send telemetry.

Protocol 1.0 reports logical PWM compatibility channel 0 in bytes 4 and 5.

17. Analog Telemetry Frame

Analog telemetry uses:

CAN ID = 0x260 + node_id
DLC = 8
Default period = 500 ms

Payload:

Byte	Field
0	Protocol version
1	Analog rolling counter
2	Filtered ADC raw value, low byte
3	Filtered ADC raw value, high byte
4	Voltage in mV, low byte
5	Voltage in mV, high byte
6	Analog range status
7	Analog quality flags

Analog range status:

Code	Meaning
0x00	NORMAL
0x01	UNDER_RANGE
0x02	OVER_RANGE
0x03	NOT_VALID
0xFF	UNKNOWN

Analog quality flags:

Bit	Meaning
0	Measurement valid
1	Moving-average filter initialized
2	Under-range condition persistent
3	Over-range condition persistent
4–7	Reserved

Voltage values above `UINT16_MAX` saturate before encoding.
18. Fault Event Frame

Fault events use:

CAN ID = 0x280 + node_id
DLC = 8

Payload:

Byte	Field
0	Protocol version
1	Telemetry fault-event sequence
2	Event type
3	Protocol fault code
4	Protocol state after event
5	Timestamp byte 0
6	Timestamp byte 1
7	Timestamp byte 2

Timestamp is the lower 24 bits of system uptime in milliseconds, little-endian.

The sequence is assigned when an event enters the fixed telemetry queue and
wraps naturally from 255 to 0. Fault-history records that predate telemetry
initialization are not replayed.

Event type:

Code	Meaning
0x01	FAULT_ACTIVATED
0x02	FAULT_CLEARED
0x03	COMMUNICATION_TIMEOUT
0x04	CAN_BUS_OFF
0x05	WATCHDOG_RESET_DETECTED

Fault events are best-effort telemetry.

A failure to transmit a fault event shall not delay local fault handling.

The implementation retains at most eight pending events. A failed event is
retried no more than three times with at least 10 ms between attempts, then may
be dropped with diagnostic evidence retained.

19. Diagnostic Telemetry Frame

Diagnostic telemetry uses:

CAN ID = 0x2A0 + node_id
DLC = 8
Default period = 1000 ms

Initial payload:

Byte	Field
0	Protocol version
1	Diagnostic rolling counter
2	CAN receive error counter
3	CAN transmit error counter
4	Rejected request count, low byte
5	Rejected request count, high byte
6	Duplicate request count
7	Diagnostic flags

Diagnostic flags:

Bit	Meaning
0	CAN hardware ready
1	Protocol initialized
2	Remote control active
3	Communication timeout occurred
4	Response transmit failure occurred
5	Invalid frame received
6	Duplicate conflict detected
7	Internal protocol error detected

Rejected-request count saturates at `UINT16_MAX`; duplicate-request count
saturates at 255. Occurrence flags remain asserted for the current boot once
their corresponding counter becomes nonzero.

20. Duplicate Request Handling

CAN retransmission, gateway retries, or application retries may cause the same
request to be received more than once.

The controller shall store at least:

last accepted client ID
last accepted sequence number
last accepted opcode
last complete request payload
last generated response
response cache timestamp

If an identical request is repeated within the duplicate-cache interval:

The controller shall not execute the command again.
The controller shall resend the cached response.
The duplicate counter shall increment.

If the same client ID and sequence number are reused with different request
content within the cache interval:

The command shall not execute.
The response shall contain DUPLICATE_CONFLICT.
The duplicate-conflict counter shall increment.

Initial duplicate-cache interval:

1000 ms

This behavior is especially important for:

fault clearing
control acquisition
state transitions
future parameter writes
future nonvolatile configuration changes
21. CAN Receive Ownership

Only one application module shall remove frames from the CAN receive FIFO.

The preferred ownership model is:

CanProtocol_Process()
    └── CanService_TryReceive()

CommandHandler shall not independently consume arbitrary frames from the
same FIFO once CanProtocol is active.

The existing CAN loopback diagnostic shall be migrated to one of:

a dedicated CanService self-test executed before protocol startup, or
a protocol-aware diagnostic request handled by CanProtocol, or
an internal receive-dispatch mechanism owned by one CAN manager.

Two unrelated modules shall never race to call CanService_TryReceive().

22. Receive Filters

The current accept-all filter is allowed only during early development and
internal loopback testing.

Production application firmware shall configure filters for:

its command request identifier
explicitly supported service identifiers
future commissioning identifiers when enabled
future bootloader identifiers only when the bootloader owns CAN

Irrelevant bus traffic shall not consume application processing time.

Filter configuration shall be derived from the configured node ID.

23. CAN Error Handling

The CAN service and protocol shall distinguish at least:

error warning
error passive
bus off
transmit-mailbox unavailable
receive FIFO overrun
HAL transmit failure
HAL receive failure
automatic bus-off recovery
repeated bus-off condition
23.1 Bus-off behavior

When bus off occurs while a remote-control lease is active:

PWM shall immediately become 0%.
The controller shall request STANDBY.
Remote-control ownership shall be invalidated.
A CAN bus-off diagnostic shall be latched.
Recovery shall not automatically resume RUNNING.
A new control lease shall be required after recovery.

Automatic bus-off recovery may be enabled at the CAN peripheral level, but
automatic communication recovery shall not imply automatic actuator restart.

23.2 Receive FIFO overrun

Receive FIFO overrun shall:

increment a diagnostic counter
set a diagnostic flag
never silently overwrite safety-critical command history
not directly place the controller into RUNNING state

Repeated overrun may cause remote control to be rejected until the
communication condition is considered stable.

24. Rate Limiting

To prevent bus flooding or accidental command storms:

no more than one request shall be processed per main-loop iteration
repeated telemetry requests may be rate-limited
control commands shall remain responsive
diagnostic requests may be lower priority
invalid command floods shall not starve watchdog or safety processing

Initial recommended limits:

Operation	Maximum rate
SET_PWM_DUTY	50 requests/s
RUN or STANDBY	10 requests/s
CLEAR_FAULT	5 requests/s
GET_STATUS	50 requests/s
GET_ANALOG	20 requests/s
GET_DIAGNOSTICS	10 requests/s

The controller may return RATE_LIMITED when limits are exceeded.

Phase 3 enforces the telemetry-query subset: GET_STATUS at 50 requests/s,
GET_ANALOG at 20 requests/s, and GET_DIAGNOSTICS at 10 requests/s. Each limiter
accepts the first valid request and uses 20 ms, 50 ms, and 100 ms minimum
intervals respectively. Identical duplicate requests replay the cached response
without consuming another rate-limit decision. Limits for state-changing
commands remain a future hardening item.

24.1 Periodic bus-load budget

The default periodic schedule sends 10 status, 2 analog, and 1 diagnostic frame
per second. Using a conservative 160 bits for a complete standard 8-byte CAN
frame including framing, stuffing allowance, and inter-frame spacing, periodic
telemetry consumes at most 2080 bit/s, or 0.416% of the 500 kbit/s bus. Commands,
responses, and event-driven fault traffic are additional to this nominal load.

25. Fail-Safe Requirements

The following conditions shall immediately force PWM output to 0%:

controller leaves RUNNING state
active fault is present
control lease expires
control is explicitly released
CAN bus-off occurs while remote control is active
PWM subsystem reports not ready
required safety input becomes invalid
system-monitor critical failure occurs

Immediate shutdown means the PWM module clears the requested duty, applied
duty, and timer compare register through its dedicated safe-off API in the
same bounded call. Shutdown shall not wait for the next ordinary PWM ramp
processing call.

Fail-safe output shutdown shall occur locally.

It shall not depend on:

response transmission
status publication
master acknowledgement
successful fault-event transmission

A failed CAN response shall never prevent safe shutdown.

26. Reset Behavior

After any reset:

the controller shall start with no active remote-control lease
the session token shall be zero or invalid
requested PWM shall initialize to 0%
applied PWM shall initialize to 0%
the controller shall not automatically enter RUNNING
the first status frame shall report the detected reset cause
a watchdog reset shall be exposed in status or diagnostics
the master shall reacquire control before issuing protected commands
27. Bootloader Separation

The future bootloader shall use a separate protocol and identifier range:

Reserved bootloader range: 0x600 through 0x67F

The application protocol shall not implement firmware transfer inside normal
control-command frames.

The future bootloader design shall include:

signed firmware images
firmware image length validation
cryptographic image hash
anti-rollback policy
version validation
interrupted-update recovery
active and candidate image state
rollback after failed boot confirmation
update timeout
block sequence validation
duplicate block handling
final image verification before activation
safe outputs throughout update mode

A control-lease session token is not sufficient authentication for firmware
updates.

28. Security Considerations

Classic CAN does not provide:

encryption
sender authentication
confidentiality
replay protection
network access control

Protocol sequence handling and session tokens are intended for correctness and
coordination, not cybersecurity.

A production system requiring hostile-network protection shall use additional
controls such as:

authenticated gateway
physically protected bus
secure commissioning
signed firmware
secure boot
hardware root of trust
message authentication at a higher layer
segmented industrial networks
29. Implementation Requirements

The protocol implementation shall:

use fixed-width integer types
avoid dynamic memory allocation
avoid blocking delays
avoid unbounded loops
validate all external input
use explicit enum-to-protocol mapping functions
keep protocol state private to can_protocol.c
expose only required public APIs
document every public interface
handle tick-counter wraparound
avoid direct access to another module's private data
avoid transmitting uninitialized bytes
zero-initialize every outbound frame
check all send return values
maintain diagnostic counters
preserve fail-safe behavior when CAN is unavailable

Suggested APIs:

bool CanProtocol_Init(void);
void CanProtocol_Process(void);
bool CanProtocol_IsReady(void);
void CanProtocol_NotifyFaultEvent(void);

Additional APIs may be introduced after reviewing event ownership and module
coupling.

30. Planned Internal Data Structures

The implementation will likely require private state similar to:

typedef struct
{
    bool active;
    uint8_t client_id;
    uint8_t session_token;
    uint16_t lease_duration_ms;
    uint32_t lease_expiry_tick_ms;
} CanControlLease;

typedef struct
{
    bool valid;
    uint8_t client_id;
    uint8_t sequence;
    uint8_t opcode;
    uint8_t request_data[8];
    CanFrame response;
    uint32_t timestamp_ms;
} CanDuplicateCache;

typedef struct
{
    uint32_t received_requests;
    uint32_t accepted_requests;
    uint32_t rejected_requests;
    uint32_t duplicate_requests;
    uint32_t duplicate_conflicts;
    uint32_t response_send_failures;
    uint32_t communication_timeouts;
    uint32_t invalid_frames;
} CanProtocolDiagnostics;

These structures are design guidance. Their final form shall be reviewed before
implementation.

31. Test Requirements
31.1 Frame validation tests
Test	Expected result
Correct ID and DLC	Frame processed
Incorrect request ID	Frame ignored or counted
DLC less than 8	INVALID_LENGTH
DLC greater than 8	Rejected by transport
Wrong major version	INVALID_VERSION
Unknown opcode	UNSUPPORTED_COMMAND
Nonzero reserved field	RESERVED_FIELD_NONZERO
Client ID zero	INVALID_PARAMETER
PWM duty 100	Accepted
PWM duty 101	INVALID_PARAMETER
31.2 Ownership tests
Test	Expected result
First client acquires lease	Accepted
Same client renews lease	Accepted
Second client requests active lease	CONTROL_BUSY
Wrong session token	INVALID_SESSION
Protected command without lease	CONTROL_NOT_OWNED
Release with correct token	Accepted
Old token after release	Rejected
31.3 Safety tests
Test	Expected result
RUN with active fault	Rejected
PWM command in STANDBY	Target may be stored; physical output remains 0%
Fault during PWM ramp	Immediate applied duty 0%
Communication timeout in RUNNING	Immediate PWM 0%, transition to STANDBY
CAN bus-off during remote control	Immediate PWM 0%, lease invalidated
Controller reset	PWM 0%, no active lease
31.4 Duplicate tests
Test	Expected result
Identical duplicate request	Cached response resent
Duplicate RUN request	Transition executed only once
Same sequence with changed data	DUPLICATE_CONFLICT
Sequence reused after cache expiry	Treated as new request
31.5 Telemetry tests
Test	Expected result
Status period	Approximately 100 ms
Analog period	Approximately 500 ms
Counter rollover	255 to 0
Invalid analog sample	Validity flag cleared
TX mailbox unavailable	No blocking; failure counter increments
31.6 Robustness tests
CAN receive flood
repeated invalid opcodes
repeated incorrect DLC
sequence-number rollover
HAL tick rollover
transmit-mailbox exhaustion
receive FIFO overrun
error-warning transition
error-passive transition
bus-off and recovery
watchdog reset during active lease
interrupted supervisory connection
32. Initial Implementation Phases
Phase 1: Protocol foundation
introduce CanProtocol
establish single CAN receive owner
implement frame validation
implement PING
implement GET_STATUS
implement ACK and NACK responses
add protocol diagnostics
Phase 2: Remote-control lease
implement ACQUIRE_CONTROL
implement KEEPALIVE
implement RELEASE_CONTROL
implement session-token validation
implement communication timeout
implement duplicate request cache
enforce ownership for RUN, STANDBY, CLEAR_FAULT, and SET_PWM_DUTY
add immediate safe-output handling
preserve the Phase-1 diagnostic and add safe lease diagnostics
Phase 3: Telemetry
periodic status
analog telemetry
fault-event telemetry
diagnostic telemetry
rate limiting
bus-load budget
Phase 4: Controller-command HIL and host validation
verify RUN and interlock behavior with controlled dependencies
verify fault clearing against physical clear conditions
verify nonzero SET_PWM_DUTY and immediate safe shutdown
complete mocked host tests or controlled HIL evidence
Phase 5: CAN robustness
restrictive hardware filters
bus-off management
error counters
FIFO-overrun handling
recovery testing
hardware CAN transceiver testing
Phase 6: Production hardware
isolated CAN transceiver
switchable 120-ohm termination
common-mode choke where justified
ESD protection
surge protection
reverse-polarity protection
connector and shield strategy
EMC validation
hardware-in-the-loop test fixture
33. Open Design Decisions

The following items require explicit review before production release:

exact firmware-version encoding
final internal-to-external fault mapping
whether communication timeout is a latched fault or diagnostic event
exact automatic bus-off recovery policy
final product-specific telemetry period defaults
diagnostic counter saturation behavior
CAN transceiver and isolation selection
physical-layer grounding and shielding
authenticated maintenance protocol
bootloader image-signing architecture
required industrial safety and EMC standards
34. Current Prototype Limitations

The current prototype uses CAN internal loopback and does not yet validate:

external CAN transceiver operation
differential bus signal integrity
termination behavior
multi-node arbitration
physical disconnection
CAN error-passive behavior
bus-off recovery
EMC immunity
ESD tolerance
industrial surge tolerance

Software loopback success shall not be presented as complete physical CAN
validation.

35. Revision History
Version	Date	Description
1.0-draft	2026-07	Initial production-oriented CAN application protocol specification
1.0-draft	2026-07-16	Freeze Phase 2 lease duration as little-endian 16-bit milliseconds and align protected-command responses
