# F-RAM Procurement Compatibility Design

## Architecture Position

```text
Persistent owners
  -> FramDevice exact model gate
  -> StorageSpiBus
  -> SPI2 / selected F-RAM
```

The compatibility change remains inside `FramDevice`. Higher-level persistent
configuration, counters, fault history, and boot metadata continue to see the
same 32 KiB byte-addressed media.

## Device Table

The implementation uses a fixed compile-time table:

| Model | Exact RDID | Capacity | SPI mode |
|---|---|---:|---|
| `CY15B256Q_SXE` | `7F 7F 7F 7F 7F 7F C2 22 88` | 32 KiB | 0 |
| `FM25V02A_G` | `7F 7F 7F 7F 7F 7F C2 22 08` | 32 KiB | 0 |

Each complete nine-byte value is compared. No byte is ignored and no density,
manufacturer, family, or revision mask is used. This prevents an unreviewed
part revision from silently becoming writable.

## Public API

```c
typedef enum
{
    FRAM_DEVICE_MODEL_UNKNOWN = 0,
    FRAM_DEVICE_MODEL_CY15B256Q_SXE,
    FRAM_DEVICE_MODEL_FM25V02A_G
} FramDeviceModel;

const char *FramDevice_ModelToString(FramDeviceModel model);
```

`FramDeviceSnapshot.model` is initialized to `UNKNOWN`, set only after an
exact match, and copied through the existing bounded snapshot API.

## Initialization Flow

```text
validate bus callbacks
  -> RDID exactly 9 bytes
  -> scan fixed supported-device table
  -> no match: count identity failure and stop
  -> exact match: cache model
  -> RDSR
  -> require status 0x00
  -> ready
```

Initialization remains read-only. Model matching does not alter WEL,
protection, media, state, or outputs.

## Diagnostics

Startup obtains the device snapshot and prints the model helper result only
when initialization succeeded. UART command `e` prints both the model and raw
RDID. The raw bytes remain available for failure analysis when model is
`UNKNOWN`.

## Concurrency and Resources

- main-context only;
- no ISR or DMA changes;
- two fixed nine-byte identities in read-only program storage;
- one enum added to the static snapshot;
- no heap and no added loops with external timing; and
- the maximum table scan is two entries.

## Error Handling

An unsupported ID stops before RDSR and before any write-capable command. A
transport or status failure follows the existing cleanup path. Unknown enum
values stringify as `UNKNOWN`, which also makes corrupted diagnostic state
fail visibly.

## Initialization and Main-Loop Order

The existing order is unchanged: GPIO safe levels, SPI2, shared bus,
`FramDevice_Init()`, then persistent consumers. No periodic function is added.

## Rejected Alternatives

- Masking the revision/subcode byte: rejected because it would authorize an
  unreviewed device.
- Compile-time selection of only one ID: rejected because it creates separate
  firmware artifacts for otherwise compatible stocked parts.
- Removing identity validation: rejected because a wrong SPI device could be
  modified with persistence opcodes.
- Migrating to SPI NOR for high-frequency records: rejected because erase and
  endurance behavior do not meet the current persistent architecture.

## References

- [Infineon FM25V02A datasheet](https://www.infineon.com/assets/row/public/documents/10/49/infineon-fm25v02a-256-kbit-32k-8-serial-spi-f-ram-datasheet-en.pdf)
- [Infineon CY15B256Q datasheet](https://www.infineon.com/assets/row/public/documents/10/49/infineon-cy15b256q-256-kbit-32k-x-8-automotive-e-serial-spi-f-ram-datasheet-en-09018a90808bc6bf.pdf)
- [DigiKey Canada FM25V02A-GTR](https://www.digikey.ca/en/products/detail/infineon-technologies/FM25V02A-GTR/5977808)
