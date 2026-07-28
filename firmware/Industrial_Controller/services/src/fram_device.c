/**
 * @file fram_device.c
 * @brief Implements bounded access to approved 32 KiB SPI F-RAM devices.
 */

#include "fram_device.h"

#include <limits.h>
#include <string.h>

#ifndef FRAM_DEVICE_COUNTER_MAX
#define FRAM_DEVICE_COUNTER_MAX UINT32_MAX
#endif

#define FRAM_DEVICE_OPCODE_WREN  0x06U
#define FRAM_DEVICE_OPCODE_WRDI  0x04U
#define FRAM_DEVICE_OPCODE_RDSR  0x05U
#define FRAM_DEVICE_OPCODE_READ  0x03U
#define FRAM_DEVICE_OPCODE_WRITE 0x02U
#define FRAM_DEVICE_OPCODE_RDID  0x9FU

#define FRAM_DEVICE_STATUS_WEL_MASK        0x02U
#define FRAM_DEVICE_STATUS_PROTECTION_MASK 0x8CU

#define FRAM_DEVICE_COMMAND_LENGTH 1U
#define FRAM_DEVICE_ADDRESS_LENGTH 2U
#define FRAM_DEVICE_HEADER_LENGTH \
    (FRAM_DEVICE_COMMAND_LENGTH + FRAM_DEVICE_ADDRESS_LENGTH)

typedef struct
{
    FramDeviceModel model;
    uint8_t device_id[FRAM_DEVICE_ID_LENGTH];
} FramDeviceIdentity;

static const FramDeviceIdentity supported_devices[] =
{
    {
        .model = FRAM_DEVICE_MODEL_CY15B256Q_SXE,
        .device_id =
        {
            0x7FU, 0x7FU, 0x7FU, 0x7FU, 0x7FU,
            0x7FU, 0xC2U, 0x22U, 0x88U
        }
    },
    {
        .model = FRAM_DEVICE_MODEL_FM25V02A_G,
        .device_id =
        {
            0x7FU, 0x7FU, 0x7FU, 0x7FU, 0x7FU,
            0x7FU, 0xC2U, 0x22U, 0x08U
        }
    }
};

static FramDeviceBus device_bus;
static FramDeviceSnapshot device_snapshot;

_Static_assert(
    FRAM_DEVICE_CAPACITY_BYTES == 0x8000U,
    "Supported F-RAM capacity must match its 15-bit address space"
);

_Static_assert(
    sizeof(supported_devices[0].device_id) == FRAM_DEVICE_ID_LENGTH,
    "Supported F-RAM identity length must match the public definition"
);

_Static_assert(
    (sizeof(supported_devices) / sizeof(supported_devices[0])) == 2U,
    "The approved F-RAM model table must remain explicit"
);

static void FramDevice_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)FRAM_DEVICE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void FramDevice_Add(uint32_t *counter, size_t value)
{
    if (counter == NULL)
    {
        return;
    }

    const uint32_t maximum =
        (uint32_t)FRAM_DEVICE_COUNTER_MAX;

    if (*counter >= maximum)
    {
        return;
    }

    if ((value > (size_t)maximum) ||
        ((uint32_t)value > (maximum - *counter)))
    {
        *counter = maximum;
        return;
    }

    *counter += (uint32_t)value;
}

static bool FramDevice_IsRangeValid(
    uint16_t address,
    const void *data,
    size_t length
)
{
    if ((data == NULL) ||
        (length == 0U) ||
        (length > (size_t)FRAM_DEVICE_CAPACITY_BYTES) ||
        ((size_t)address >=
         (size_t)FRAM_DEVICE_CAPACITY_BYTES) ||
        (length >
         ((size_t)FRAM_DEVICE_CAPACITY_BYTES -
          (size_t)address)))
    {
        FramDevice_Increment(
            &device_snapshot.bounds_failures
        );
        return false;
    }

    return true;
}

static bool FramDevice_Begin(void)
{
    if (!device_bus.begin_transaction(
            device_bus.context))
    {
        FramDevice_Increment(
            &device_snapshot.transport_failures
        );
        return false;
    }

    return true;
}

static bool FramDevice_Transfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length
)
{
    if (!device_bus.transfer(
            transmit_data,
            receive_data,
            length,
            device_bus.context))
    {
        FramDevice_Increment(
            &device_snapshot.transport_failures
        );
        return false;
    }

    return true;
}

static bool FramDevice_ReadStatus(uint8_t *status_register)
{
    const uint8_t opcode = FRAM_DEVICE_OPCODE_RDSR;
    uint8_t status = 0U;

    if ((status_register == NULL) ||
        !FramDevice_Begin())
    {
        return false;
    }

    const bool transfer_succeeded =
        FramDevice_Transfer(
            &opcode,
            NULL,
            FRAM_DEVICE_COMMAND_LENGTH
        ) &&
        FramDevice_Transfer(
            NULL,
            &status,
            1U
        );

    device_bus.end_transaction(device_bus.context);

    if (!transfer_succeeded)
    {
        return false;
    }

    device_snapshot.status_register = status;
    *status_register = status;
    return true;
}

static bool FramDevice_SendCommand(uint8_t opcode)
{
    if (!FramDevice_Begin())
    {
        return false;
    }

    const bool transfer_succeeded =
        FramDevice_Transfer(
            &opcode,
            NULL,
            FRAM_DEVICE_COMMAND_LENGTH
        );

    device_bus.end_transaction(device_bus.context);
    return transfer_succeeded;
}

static void FramDevice_DisableWriteBestEffort(void)
{
    (void)FramDevice_SendCommand(
        FRAM_DEVICE_OPCODE_WRDI
    );
}

static FramDeviceModel FramDevice_DetectModel(
    const uint8_t device_id[FRAM_DEVICE_ID_LENGTH]
)
{
    if (device_id == NULL)
    {
        return FRAM_DEVICE_MODEL_UNKNOWN;
    }

    for (size_t index = 0U;
         index < (sizeof(supported_devices) /
                  sizeof(supported_devices[0]));
         index++)
    {
        if (memcmp(
                device_id,
                supported_devices[index].device_id,
                FRAM_DEVICE_ID_LENGTH) == 0)
        {
            return supported_devices[index].model;
        }
    }

    return FRAM_DEVICE_MODEL_UNKNOWN;
}

bool FramDevice_Init(const FramDeviceBus *bus)
{
    memset(&device_bus, 0, sizeof(device_bus));
    memset(&device_snapshot, 0, sizeof(device_snapshot));

    if ((bus == NULL) ||
        (bus->begin_transaction == NULL) ||
        (bus->transfer == NULL) ||
        (bus->end_transaction == NULL))
    {
        return false;
    }

    device_bus = *bus;
    device_snapshot.initialized = true;
    FramDevice_Increment(
        &device_snapshot.initialization_attempts
    );

    const uint8_t opcode = FRAM_DEVICE_OPCODE_RDID;

    if (!FramDevice_Begin())
    {
        return false;
    }

    const bool identity_read_succeeded =
        FramDevice_Transfer(
            &opcode,
            NULL,
            FRAM_DEVICE_COMMAND_LENGTH
        ) &&
        FramDevice_Transfer(
            NULL,
            device_snapshot.device_id,
            FRAM_DEVICE_ID_LENGTH
        );

    device_bus.end_transaction(device_bus.context);

    if (!identity_read_succeeded)
    {
        return false;
    }

    device_snapshot.model = FramDevice_DetectModel(
        device_snapshot.device_id
    );

    if (device_snapshot.model == FRAM_DEVICE_MODEL_UNKNOWN)
    {
        FramDevice_Increment(
            &device_snapshot.identity_failures
        );
        return false;
    }

    uint8_t status_register = 0U;

    if (!FramDevice_ReadStatus(&status_register))
    {
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    if (status_register != 0U)
    {
        FramDevice_Increment(
            &device_snapshot.status_failures
        );
        return false;
    }

    device_snapshot.ready = true;
    return true;
}

bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    if (!device_snapshot.ready ||
        !FramDevice_IsRangeValid(
            address,
            data,
            length))
    {
        return false;
    }

    const uint8_t header[FRAM_DEVICE_HEADER_LENGTH] =
    {
        FRAM_DEVICE_OPCODE_READ,
        (uint8_t)(address >> 8U),
        (uint8_t)(address & 0xFFU)
    };

    if (!FramDevice_Begin())
    {
        return false;
    }

    const bool transfer_succeeded =
        FramDevice_Transfer(
            header,
            NULL,
            sizeof(header)
        ) &&
        FramDevice_Transfer(
            NULL,
            data,
            length
        );

    device_bus.end_transaction(device_bus.context);

    if (!transfer_succeeded)
    {
        return false;
    }

    FramDevice_Increment(
        &device_snapshot.successful_reads
    );
    FramDevice_Add(
        &device_snapshot.bytes_read,
        length
    );
    return true;
}

bool FramDevice_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
)
{
    if (!device_snapshot.ready ||
        !FramDevice_IsRangeValid(
            address,
            data,
            length))
    {
        return false;
    }

    if (!FramDevice_SendCommand(
            FRAM_DEVICE_OPCODE_WREN))
    {
        return false;
    }

    uint8_t status_register = 0U;

    if (!FramDevice_ReadStatus(&status_register))
    {
        return false;
    }

    if ((status_register &
         FRAM_DEVICE_STATUS_PROTECTION_MASK) != 0U ||
        (status_register &
         FRAM_DEVICE_STATUS_WEL_MASK) == 0U ||
        (status_register &
         (uint8_t)~(FRAM_DEVICE_STATUS_PROTECTION_MASK |
                    FRAM_DEVICE_STATUS_WEL_MASK)) != 0U)
    {
        FramDevice_Increment(
            &device_snapshot.write_enable_failures
        );
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    const uint8_t header[FRAM_DEVICE_HEADER_LENGTH] =
    {
        FRAM_DEVICE_OPCODE_WRITE,
        (uint8_t)(address >> 8U),
        (uint8_t)(address & 0xFFU)
    };

    if (!FramDevice_Begin())
    {
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    const bool write_succeeded =
        FramDevice_Transfer(
            header,
            NULL,
            sizeof(header)
        ) &&
        FramDevice_Transfer(
            data,
            NULL,
            length
        );

    device_bus.end_transaction(device_bus.context);

    if (!write_succeeded)
    {
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    if (!FramDevice_ReadStatus(&status_register))
    {
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    if (status_register != 0U)
    {
        FramDevice_Increment(
            &device_snapshot.write_enable_failures
        );
        FramDevice_DisableWriteBestEffort();
        return false;
    }

    FramDevice_Increment(
        &device_snapshot.successful_writes
    );
    FramDevice_Add(
        &device_snapshot.bytes_written,
        length
    );
    return true;
}

bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = device_snapshot;
    return true;
}

const char *FramDevice_ModelToString(FramDeviceModel model)
{
    switch (model)
    {
        case FRAM_DEVICE_MODEL_CY15B256Q_SXE:
            return "CY15B256Q-SXE";

        case FRAM_DEVICE_MODEL_FM25V02A_G:
            return "FM25V02A-G";

        case FRAM_DEVICE_MODEL_UNKNOWN:
        default:
            return "UNKNOWN";
    }
}
