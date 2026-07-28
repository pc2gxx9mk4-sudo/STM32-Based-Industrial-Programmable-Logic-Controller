/**
 * @file fram_device.h
 * @brief Provides bounded access to approved 32 KiB SPI F-RAM devices.
 */

#ifndef FRAM_DEVICE_H
#define FRAM_DEVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Supported F-RAM storage capacity in bytes. */
#define FRAM_DEVICE_CAPACITY_BYTES 32768U

/** @brief Number of bytes returned by each supported RDID command. */
#define FRAM_DEVICE_ID_LENGTH 9U

/** @brief Exact F-RAM models approved for persistent storage. */
typedef enum
{
    FRAM_DEVICE_MODEL_UNKNOWN = 0,
    FRAM_DEVICE_MODEL_CY15B256Q_SXE,
    FRAM_DEVICE_MODEL_FM25V02A_G
} FramDeviceModel;

/**
 * @brief Synchronous transaction callbacks supplied by the SPI bus owner.
 *
 * The implementation copies this structure during initialization. A
 * successful begin call must be paired with exactly one end call.
 */
typedef struct
{
    bool (*begin_transaction)(void *context);
    bool (*transfer)(
        const uint8_t *transmit_data,
        uint8_t *receive_data,
        size_t length,
        void *context
    );
    void (*end_transaction)(void *context);
    void *context;
} FramDeviceBus;

/** @brief Read-only F-RAM device diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    FramDeviceModel model;
    uint8_t device_id[FRAM_DEVICE_ID_LENGTH];
    uint8_t status_register;
    uint32_t initialization_attempts;
    uint32_t successful_reads;
    uint32_t successful_writes;
    uint32_t bytes_read;
    uint32_t bytes_written;
    uint32_t identity_failures;
    uint32_t status_failures;
    uint32_t bounds_failures;
    uint32_t transport_failures;
    uint32_t write_enable_failures;
} FramDeviceSnapshot;

/**
 * @brief Initializes the F-RAM driver and verifies exact device identity.
 *
 * Initialization performs RDID and RDSR only. No write command is issued.
 *
 * @param bus Transaction callbacks owned by the shared SPI service.
 * @return true when the exact supported device is ready; otherwise false.
 */
bool FramDevice_Init(const FramDeviceBus *bus);

/**
 * @brief Reads a bounded byte range from F-RAM.
 *
 * @param address First F-RAM byte address.
 * @param data Destination buffer.
 * @param length Number of bytes to read.
 * @return true when the complete read succeeds; otherwise false.
 */
bool FramDevice_Read(
    uint16_t address,
    uint8_t *data,
    size_t length
);

/**
 * @brief Writes a bounded byte range after verified write enable.
 *
 * @param address First F-RAM byte address.
 * @param data Source buffer.
 * @param length Number of bytes to write.
 * @return true when the complete write and status checks succeed; otherwise
 * false.
 */
bool FramDevice_Write(
    uint16_t address,
    const uint8_t *data,
    size_t length
);

/**
 * @brief Copies the current device diagnostics.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool FramDevice_GetSnapshot(FramDeviceSnapshot *snapshot);

/**
 * @brief Returns a stable English diagnostic name for a device model.
 *
 * @param model Model value to convert.
 * @return Static string valid for the lifetime of the firmware.
 */
const char *FramDevice_ModelToString(FramDeviceModel model);

#endif /* FRAM_DEVICE_H */
