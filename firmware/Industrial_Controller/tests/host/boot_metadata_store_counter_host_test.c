/**
 * @file boot_metadata_store_counter_host_test.c
 * @brief Verifies boot-journal diagnostic counter saturation.
 */

#include "boot_metadata_store.h"

#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t host_media[FRAM_DEVICE_CAPACITY_BYTES];

bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->initialized = true;
    snapshot->ready = true;
    return true;
}

bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
)
{
    if ((data == NULL) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }
    memcpy(data, &host_media[address], length);
    return true;
}

bool FramDevice_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
)
{
    if ((data == NULL) ||
        ((size_t)address + length > sizeof(host_media)))
    {
        return false;
    }
    memcpy(&host_media[address], data, length);
    return true;
}

int main(void)
{
    memset(host_media, 0xFF, sizeof(host_media));
    for (uint32_t index = 0U; index < 10U; index++)
    {
        if (!BootMetadataStore_Init())
        {
            return 1;
        }
        (void)BootMetadataStore_Load(NULL, NULL);
        (void)BootMetadataStore_Store(NULL);
    }

    BootMetadataStoreSnapshot snapshot;
    if (!BootMetadataStore_GetSnapshot(&snapshot) ||
        (snapshot.initialization_attempts != 2U) ||
        (snapshot.read_operations != 2U) ||
        (snapshot.bytes_read != 2U) ||
        (snapshot.empty_records != 2U) ||
        (snapshot.load_attempts != 1U) ||
        (snapshot.store_attempts != 1U) ||
        (snapshot.invalid_argument_failures != 2U))
    {
        return 1;
    }

    printf("Boot metadata counter saturation: PASS\n");
    return 0;
}
