/**
 * @file storage_spi_bus.c
 * @brief Implements exclusive, reset-safe SPI2 storage-bus ownership.
 */

#include "storage_spi_bus.h"

#include "main.h"
#include "spi.h"

#include <limits.h>
#include <string.h>

#ifndef STORAGE_SPI_BUS_COUNTER_MAX
#define STORAGE_SPI_BUS_COUNTER_MAX UINT32_MAX
#endif

#define STORAGE_SPI_BUS_HAL_TIMEOUT_MS 2U

static StorageSpiBusSnapshot bus_snapshot;

_Static_assert(
    STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH <= UINT16_MAX,
    "Storage SPI transfer length must fit the HAL API"
);

static void StorageSpiBus_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)STORAGE_SPI_BUS_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void StorageSpiBus_Add(uint32_t *counter, size_t value)
{
    if (counter == NULL)
    {
        return;
    }

    const uint32_t maximum =
        (uint32_t)STORAGE_SPI_BUS_COUNTER_MAX;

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

static void StorageSpiBus_DeselectAll(void)
{
    HAL_GPIO_WritePin(
        FRAM_CS_GPIO_Port,
        FRAM_CS_Pin,
        GPIO_PIN_SET
    );
    HAL_GPIO_WritePin(
        NOR_CS_GPIO_Port,
        NOR_CS_Pin,
        GPIO_PIN_SET
    );
}

static bool StorageSpiBus_ProfileMatches(void)
{
    return (hspi2.Instance == SPI2) &&
           (hspi2.Init.Mode == SPI_MODE_MASTER) &&
           (hspi2.Init.Direction == SPI_DIRECTION_2LINES) &&
           (hspi2.Init.DataSize == SPI_DATASIZE_8BIT) &&
           (hspi2.Init.CLKPolarity == SPI_POLARITY_LOW) &&
           (hspi2.Init.CLKPhase == SPI_PHASE_1EDGE) &&
           (hspi2.Init.NSS == SPI_NSS_SOFT) &&
           (hspi2.Init.BaudRatePrescaler ==
            SPI_BAUDRATEPRESCALER_8) &&
           (hspi2.Init.FirstBit == SPI_FIRSTBIT_MSB) &&
           (hspi2.Init.TIMode == SPI_TIMODE_DISABLE) &&
           (hspi2.Init.CRCCalculation ==
            SPI_CRCCALCULATION_DISABLE) &&
           (HAL_SPI_GetState(&hspi2) == HAL_SPI_STATE_READY);
}

static void StorageSpiBus_AbortActiveTransaction(void)
{
    StorageSpiBus_DeselectAll();

    if (bus_snapshot.transaction_active)
    {
        StorageSpiBus_Increment(
            &bus_snapshot.aborted_transaction_count
        );
    }

    bus_snapshot.transaction_active = false;
    bus_snapshot.active_device = STORAGE_SPI_DEVICE_NONE;
}

bool StorageSpiBus_Init(void)
{
    memset(&bus_snapshot, 0, sizeof(bus_snapshot));
    StorageSpiBus_DeselectAll();
    bus_snapshot.initialized = true;

    if (!StorageSpiBus_ProfileMatches())
    {
        return false;
    }

    bus_snapshot.ready = true;
    return true;
}

bool StorageSpiBus_Begin(StorageSpiDevice device)
{
    if (bus_snapshot.transaction_active)
    {
        StorageSpiBus_Increment(
            &bus_snapshot.nested_begin_count
        );
        return false;
    }

    if (!bus_snapshot.ready ||
        ((device != STORAGE_SPI_DEVICE_FRAM) &&
         (device != STORAGE_SPI_DEVICE_NOR)))
    {
        StorageSpiBus_Increment(
            &bus_snapshot.invalid_argument_count
        );
        StorageSpiBus_DeselectAll();
        return false;
    }

    StorageSpiBus_DeselectAll();

    if (device == STORAGE_SPI_DEVICE_FRAM)
    {
        HAL_GPIO_WritePin(
            FRAM_CS_GPIO_Port,
            FRAM_CS_Pin,
            GPIO_PIN_RESET
        );
    }
    else
    {
        HAL_GPIO_WritePin(
            NOR_CS_GPIO_Port,
            NOR_CS_Pin,
            GPIO_PIN_RESET
        );
    }

    bus_snapshot.transaction_active = true;
    bus_snapshot.active_device = device;
    StorageSpiBus_Increment(&bus_snapshot.begin_count);
    return true;
}

bool StorageSpiBus_Transfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length
)
{
    if (!bus_snapshot.ready ||
        !bus_snapshot.transaction_active ||
        ((transmit_data == NULL) &&
         (receive_data == NULL)) ||
        (length == 0U) ||
        (length > STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH))
    {
        StorageSpiBus_Increment(
            &bus_snapshot.invalid_argument_count
        );

        if (bus_snapshot.transaction_active)
        {
            StorageSpiBus_AbortActiveTransaction();
        }
        else
        {
            StorageSpiBus_DeselectAll();
        }

        return false;
    }

    HAL_StatusTypeDef result;

    if ((transmit_data != NULL) &&
        (receive_data != NULL))
    {
        result = HAL_SPI_TransmitReceive(
            &hspi2,
            (uint8_t *)transmit_data,
            receive_data,
            (uint16_t)length,
            STORAGE_SPI_BUS_HAL_TIMEOUT_MS
        );
    }
    else if (transmit_data != NULL)
    {
        result = HAL_SPI_Transmit(
            &hspi2,
            (uint8_t *)transmit_data,
            (uint16_t)length,
            STORAGE_SPI_BUS_HAL_TIMEOUT_MS
        );
    }
    else
    {
        result = HAL_SPI_Receive(
            &hspi2,
            receive_data,
            (uint16_t)length,
            STORAGE_SPI_BUS_HAL_TIMEOUT_MS
        );
    }

    if (result != HAL_OK)
    {
        StorageSpiBus_Increment(
            &bus_snapshot.hal_failure_count
        );
        StorageSpiBus_AbortActiveTransaction();
        return false;
    }

    StorageSpiBus_Increment(&bus_snapshot.transfer_count);
    StorageSpiBus_Add(
        &bus_snapshot.bytes_transferred,
        length
    );
    return true;
}

void StorageSpiBus_End(void)
{
    const bool transaction_was_active =
        bus_snapshot.transaction_active;

    StorageSpiBus_DeselectAll();
    bus_snapshot.transaction_active = false;
    bus_snapshot.active_device = STORAGE_SPI_DEVICE_NONE;

    if (transaction_was_active)
    {
        StorageSpiBus_Increment(
            &bus_snapshot.completed_transaction_count
        );
    }
}

static bool StorageSpiBus_FramBegin(void *context)
{
    (void)context;
    return StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM);
}

static bool StorageSpiBus_FramTransfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length,
    void *context
)
{
    (void)context;
    return StorageSpiBus_Transfer(
        transmit_data,
        receive_data,
        length
    );
}

static void StorageSpiBus_FramEnd(void *context)
{
    (void)context;
    StorageSpiBus_End();
}

bool StorageSpiBus_GetFramBus(FramDeviceBus *bus)
{
    if (bus == NULL)
    {
        return false;
    }

    bus->begin_transaction = StorageSpiBus_FramBegin;
    bus->transfer = StorageSpiBus_FramTransfer;
    bus->end_transaction = StorageSpiBus_FramEnd;
    bus->context = NULL;
    return true;
}

static bool StorageSpiBus_NorBegin(void *context)
{
    (void)context;
    return StorageSpiBus_Begin(STORAGE_SPI_DEVICE_NOR);
}

static bool StorageSpiBus_NorTransfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length,
    void *context
)
{
    (void)context;
    return StorageSpiBus_Transfer(
        transmit_data,
        receive_data,
        length
    );
}

static void StorageSpiBus_NorEnd(void *context)
{
    (void)context;
    StorageSpiBus_End();
}

bool StorageSpiBus_GetNorBus(NorFlashDeviceBus *bus)
{
    if (bus == NULL)
    {
        return false;
    }

    bus->begin_transaction = StorageSpiBus_NorBegin;
    bus->transfer = StorageSpiBus_NorTransfer;
    bus->end_transaction = StorageSpiBus_NorEnd;
    bus->context = NULL;
    return true;
}

bool StorageSpiBus_GetSnapshot(StorageSpiBusSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = bus_snapshot;
    return true;
}

const char *StorageSpiBus_DeviceToString(StorageSpiDevice device)
{
    switch (device)
    {
        case STORAGE_SPI_DEVICE_FRAM:
            return "FRAM";

        case STORAGE_SPI_DEVICE_NOR:
            return "NOR";

        case STORAGE_SPI_DEVICE_NONE:
        default:
            return "NONE";
    }
}
