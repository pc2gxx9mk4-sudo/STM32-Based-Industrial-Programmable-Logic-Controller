# F-RAM Persistent Configuration Design

## Status and Scope

Status: IMPLEMENTED; SOFTWARE VERIFIED; PHYSICAL HIL OPEN

This design adds a bounded shared SPI owner, an exact-approved-device F-RAM
driver, and a dual-slot persistent configuration store. It does not apply
stored data to runtime modules and does not implement SPI NOR or persistent
fault history. Exact procurement compatibility is extended by
`docs/design/fram-procurement-compatibility.md`.

## Architecture Position

```text
STM32CubeMX SPI2 + PA4/PC4 GPIO
                |
                v
StorageSpiBus
  - sole SPI2 and CS owner
  - one synchronous bounded transaction
  - both CS High on every exit
                |
                v
FramDevice
  - RDID/status gate
  - opcode/address encoding
  - WREN/WEL and bounds enforcement
                |
                v
PersistentConfiguration
  - explicit media serialization
  - CRC32 and two-slot selection
  - verify-before-commit recovery protocol
                |
                +--> CommandHandler read-only status
                +--> future reviewed consumers
```

## Ownership

| Resource/state | Owner |
|---|---|
| SPI2 peripheral and HAL polling calls | `StorageSpiBus` |
| PA4 `FRAM_CS`, PC4 `NOR_CS` | `StorageSpiBus` |
| F-RAM opcodes, address range, identity/status | `FramDevice` |
| Configuration slots, format, CRC, generation | `PersistentConfiguration` |
| Stored payload schema and application policy | Future configuration owner |
| Current RAM fault history | Existing `FaultHistory` |

No ISR accesses SPI2 or persistent state in this profile. All storage work is
main-context only.

## Frozen CubeMX Profile

The user generates all peripheral and GPIO configuration through CubeMX.
Application code does not hand-configure alternate functions or clocks.

SPI2:

- full-duplex master;
- PB13 SCK, PB14 MISO, PB15 MOSI, AF5;
- software NSS;
- 8-bit data, MSB first;
- CPOL Low, first-edge capture (mode 0);
- baud prescaler 8 (5.25 MHz with 42 MHz SPI2 clock);
- CRC calculation disabled;
- TI mode disabled;
- no interrupt and no DMA.

GPIO:

- PA4 output label `FRAM_CS`, push-pull, no internal pull, initial High;
- PC4 output label `NOR_CS`, push-pull, no internal pull, initial High;
- external 10 kOhm pull-up on each future PCB chip select.

`MX_GPIO_Init()` shall precede `MX_SPI2_Init()`. Generated GPIO code shall write
both outputs High before changing them to output mode.

## StorageSpiBus Public API

```c
typedef enum
{
    STORAGE_SPI_DEVICE_NONE = 0,
    STORAGE_SPI_DEVICE_FRAM,
    STORAGE_SPI_DEVICE_NOR
} StorageSpiDevice;

bool StorageSpiBus_Init(void);
bool StorageSpiBus_Begin(StorageSpiDevice device);
bool StorageSpiBus_Transfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length);
void StorageSpiBus_End(void);
bool StorageSpiBus_GetSnapshot(StorageSpiBusSnapshot *snapshot);
```

With no active transaction, `Begin()` validates readiness and the device,
drives both CS High, then drives one selected CS Low. A nested begin is
rejected while the original selection remains unchanged. `Transfer()` maps
transmit-only, receive-only, or full-duplex buffers to the corresponding HAL
SPI polling call with a two-millisecond timeout. `End()` always drives both CS
High and clears ownership.

The initial code uses no retry. A failed transaction returns control promptly
and is retried only by a future explicit higher-level policy.

## FramDevice Interface

The device layer receives copied transaction callbacks so it has no direct HAL
dependency:

```c
typedef struct
{
    bool (*begin_transaction)(void *context);
    bool (*transfer)(
        const uint8_t *transmit_data,
        uint8_t *receive_data,
        size_t length,
        void *context);
    void (*end_transaction)(void *context);
    void *context;
} FramDeviceBus;

bool FramDevice_Init(const FramDeviceBus *bus);
bool FramDevice_Read(uint16_t address, uint8_t *data, size_t length);
bool FramDevice_Write(uint16_t address, const uint8_t *data, size_t length);
bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot);
```

Initialization executes RDID, exact approved-table comparison, and RDSR. Read
and write APIs remain unavailable until the identity/status gate succeeds.

Every opcode uses a distinct CS-low transaction where required by the device.
READ/WRITE send one opcode plus a two-byte big-endian memory address. Stored
record values remain explicitly little-endian; SPI address bit order does not
change media endianness.

If WREN succeeds but a later status, begin, transfer, or verification step
fails, the driver sends best-effort WRDI before returning. This prevents a
transient host-side failure from intentionally leaving the device write-enable
latch set.

## PersistentConfiguration Public API

```c
bool PersistentConfiguration_Init(void);

PersistentConfigurationLoadResult PersistentConfiguration_Load(
    uint16_t expected_schema_version,
    uint8_t *payload,
    size_t payload_capacity,
    size_t *payload_length);

PersistentConfigurationStoreResult PersistentConfiguration_Store(
    uint16_t schema_version,
    const uint8_t *payload,
    size_t payload_length);

uint32_t PersistentConfiguration_CalculateCrc32(
    const uint8_t *data,
    size_t length);

bool PersistentConfiguration_GetSnapshot(
    PersistentConfigurationSnapshot *snapshot);
```

The module is ready when the F-RAM driver is ready, even if neither slot yet
contains a valid record. Load and store return explicit enums rather than
collapsing not-found, schema, conflict, capacity, and transport failures into
one Boolean.

## Slot Validation

For each slot:

1. read header and commit marker;
2. reject an invalid marker without interpreting payload;
3. decode every header field explicitly;
4. verify magic, media version, header length, nonzero schema, and length;
5. verify header CRC;
6. stream the declared payload through CRC in fixed chunks; and
7. mark the slot valid only after payload CRC matches.

No slot data is copied into the caller's output during this phase.

## Selection State Machine

```text
no valid slot
  -> NOT_FOUND

one valid slot
  -> select it

two valid slots
  -> newer modulo generation wins
  -> identical equal generation is accepted deterministically
  -> different equal generation is CONFLICT
  -> half-range generation separation is CONFLICT

selected slot schema mismatch
  -> SCHEMA_MISMATCH

caller capacity sufficient
  -> read into internal staging, revalidate, then copy and return LOADED
```

A fixed 192-byte internal staging array prevents partial caller modification if
a second read fails or media changes between validation and copy. This cost is
accepted because the payload limit is small and deterministic.

## Store State Machine

```text
validate arguments/device
  -> inspect/select existing records
  -> identical current record: UNCHANGED
  -> choose other/older slot and generation + 1
  -> write invalid marker
  -> serialize/write header
  -> write payload
  -> validate header/payload while marker remains invalid
  -> write valid commit marker last
  -> validate complete slot
  -> STORED
```

Pre-commit verification uses the same header/payload validator with an explicit
allow-uncommitted mode. It never treats an invalid marker as a loadable record.

The old slot remains untouched. Power loss at any step before the complete
marker leaves the old slot valid. Power loss during the marker can write only a
prefix; since the marker was first zeroed and all valid-marker bytes are
nonzero, the partial marker is invalid.

## Generation Wrap

Generation zero is valid after `0xFFFFFFFF` wraps. Ordering uses unsigned
subtraction, never wall time or signed overflow. A difference equal to half the
32-bit space is rejected because no deterministic newer record exists.

## CRC Implementation

CRC is updated byte-by-byte using fixed eight-bit inner iterations. Both loop
bounds are controlled by validated maximum lengths. The function supports
incremental internal use, and the public one-shot API rejects a null pointer
when length is nonzero.

## Initialization Order

```text
HAL_Init / clocks
MX_GPIO_Init                 -> both storage CS High
MX_SPI2_Init
existing safety/output owners
StorageSpiBus_Init
FramDevice_Init              -> read only until exact ID/status pass
PersistentConfiguration_Init -> scan only; no application settings applied
CommandHandler_Init
WatchdogManager_Init
```

An absent current-board F-RAM is nonfatal for this foundation because no
existing runtime feature consumes stored values. Diagnostics report not ready.

The verified target follows this order. With no physical F-RAM connected, the
read-only RDID probe returned nine `0xFF` bytes, exact identity gating kept the
device and configuration not ready, and the successful write count remained
zero. UART command `e` only copies cached snapshots and starts no new SPI
transfer.

CubeMX regeneration reinserted a direct `MX_IWDG_Init()` startup call. The
integration review removed that call and retained the established delayed
`WatchdogManager_Init()` ownership so the watchdog starts only after bounded
application startup completes.

## Main-Loop Order

No periodic storage process is required. Load occurs during reviewed startup
integration; store is future maintenance/configuration work. The UART status
command only copies snapshots. Normal CAN, Modbus, safety, output, and watchdog
ordering is unchanged.

## Concurrency and Reentrancy

- Main context is the only caller.
- The bus rejects a nested `Begin()`.
- Device and configuration modules reject calls before initialization.
- No SPI callback, ISR, DMA completion, or console call touches media state.
- Snapshot copies are bounded and contain no pointers.

## Resource Limits

| Resource | Limit |
|---|---:|
| F-RAM | 32,768 bytes |
| Config slot | 256 bytes |
| Payload | 192 bytes |
| Load staging | 192 bytes static |
| Verification chunk | 32 bytes static/stack |
| Active SPI transaction | 1 |
| HAL timeout | 2 ms per call |
| Heap / DMA / SPI IRQ | none |

## Error Handling

| Error | Response |
|---|---|
| Bus not ready or invalid idle request | Reject, both CS High |
| Nested begin | Reject and preserve the original active selection |
| HAL busy/error/timeout | End transaction, count, return failure |
| RDID mismatch | Device not ready, never write |
| Protection/status mismatch | Device not ready, do not modify status |
| Address overflow | Reject before transaction |
| Record format/CRC | Reject slot; consider other slot |
| Commit interrupted | Ignore candidate; load old slot |
| Read-back mismatch | Do not commit; report verification failure |
| Schema mismatch/conflict | Do not copy payload |

## Diagnostics

UART command `e` prints storage bus, F-RAM identity/status, configuration slot,
generation, and error counters. It does not issue a media read or write; it
only copies cached snapshots populated by normal initialization/operations.

## Rejected Alternatives

- One in-place configuration record: cannot recover deterministically from a
  torn header/payload update.
- Direct C-structure persistence: ABI padding, enum width, and endianness are
  not stable media formats.
- Marker first: can make incomplete data appear committed.
- Timestamp ordering: no retained real-time clock exists and tick values reset.
- Silently loading an older compatible schema: can roll back an intentional
  format migration without notice.
- Automatic status-register unlock: hides hardware/software write protection
  faults.
- SPI DMA/interrupt state machine in the first profile: configuration records
  are small and infrequent; bounded polling is simpler to prove. Revisit only
  if measured main-loop latency violates the approved budget.
- Integrating fault history now: it requires a separate append/recovery format
  and would enlarge this module beyond its frozen acceptance matrix.
