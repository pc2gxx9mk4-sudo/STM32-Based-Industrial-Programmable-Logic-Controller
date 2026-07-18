/**
 * @file storage_spi_bus.h
 * @brief Owns the shared SPI2 bus and external-memory chip selects.
 */

#ifndef STORAGE_SPI_BUS_H
#define STORAGE_SPI_BUS_H

#include "fram_device.h"
#include "nor_flash_device.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Maximum bytes accepted by one bounded HAL transfer. */
#define STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH 256U

/** @brief Shared-bus device selection. */
typedef enum
{
    STORAGE_SPI_DEVICE_NONE = 0,
    STORAGE_SPI_DEVICE_FRAM,
    STORAGE_SPI_DEVICE_NOR
} StorageSpiDevice;

/** @brief Read-only shared SPI bus diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    bool transaction_active;
    StorageSpiDevice active_device;
    uint32_t begin_count;
    uint32_t completed_transaction_count;
    uint32_t transfer_count;
    uint32_t bytes_transferred;
    uint32_t invalid_argument_count;
    uint32_t nested_begin_count;
    uint32_t hal_failure_count;
    uint32_t aborted_transaction_count;
} StorageSpiBusSnapshot;

/**
 * @brief Initializes SPI2 ownership and verifies the frozen generated profile.
 *
 * Both chip selects are commanded High before profile validation.
 *
 * @return true when SPI2 matches the approved profile; otherwise false.
 */
bool StorageSpiBus_Init(void);

/**
 * @brief Begins one exclusive device transaction.
 *
 * @param device Device to select.
 * @return true when exactly that device is selected; otherwise false.
 */
bool StorageSpiBus_Begin(StorageSpiDevice device);

/**
 * @brief Performs one bounded polling transfer in the active transaction.
 *
 * A null transmit pointer selects receive-only operation. A null receive
 * pointer selects transmit-only operation. Both pointers cannot be null.
 *
 * @param transmit_data Optional transmit buffer.
 * @param receive_data Optional receive buffer.
 * @param length Transfer length from 1 to 256 bytes.
 * @return true when HAL accepts and completes the transfer; otherwise false.
 */
bool StorageSpiBus_Transfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length
);

/**
 * @brief Ends the current transaction and commands both chip selects High.
 */
void StorageSpiBus_End(void);

/**
 * @brief Provides callbacks that bind FramDevice to this bus owner.
 *
 * @param bus Destination callback structure.
 * @return true for a non-null destination; otherwise false.
 */
bool StorageSpiBus_GetFramBus(FramDeviceBus *bus);

/**
 * @brief Provides callbacks that bind NorFlashDevice to this bus owner.
 *
 * @param bus Destination callback structure.
 * @return true for a non-null destination; otherwise false.
 */
bool StorageSpiBus_GetNorBus(NorFlashDeviceBus *bus);

/**
 * @brief Copies shared-bus diagnostics.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool StorageSpiBus_GetSnapshot(StorageSpiBusSnapshot *snapshot);

/** @brief Converts a device identifier to a diagnostic string. */
const char *StorageSpiBus_DeviceToString(StorageSpiDevice device);

#endif /* STORAGE_SPI_BUS_H */
