/**
 * @file nor_flash_device.h
 * @brief Provides bounded cooperative access to W25Q128JV SPI NOR flash.
 */

#ifndef NOR_FLASH_DEVICE_H
#define NOR_FLASH_DEVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief W25Q128JV capacity in bytes. */
#define NOR_FLASH_DEVICE_CAPACITY_BYTES 16777216UL

/** @brief W25Q128JV programmable page size in bytes. */
#define NOR_FLASH_DEVICE_PAGE_SIZE 256U

/** @brief W25Q128JV smallest erase sector in bytes. */
#define NOR_FLASH_DEVICE_SECTOR_SIZE 4096U

/** @brief Number of bytes in the supported JEDEC identity. */
#define NOR_FLASH_DEVICE_ID_LENGTH 3U

/** @brief Synchronous transaction callbacks supplied by the SPI bus owner. */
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
} NorFlashDeviceBus;

/** @brief Modifying operation currently owned by the driver. */
typedef enum
{
    NOR_FLASH_OPERATION_NONE = 0,
    NOR_FLASH_OPERATION_PAGE_PROGRAM,
    NOR_FLASH_OPERATION_SECTOR_ERASE
} NorFlashOperation;

/** @brief Cooperative operation phase. */
typedef enum
{
    NOR_FLASH_PHASE_IDLE = 0,
    NOR_FLASH_PHASE_PROGRAM_PRECHECK,
    NOR_FLASH_PHASE_WRITE_ENABLE,
    NOR_FLASH_PHASE_VERIFY_WRITE_ENABLE,
    NOR_FLASH_PHASE_ISSUE_PROGRAM,
    NOR_FLASH_PHASE_ISSUE_ERASE,
    NOR_FLASH_PHASE_POLL_BUSY,
    NOR_FLASH_PHASE_VERIFY_PROGRAM,
    NOR_FLASH_PHASE_VERIFY_ERASE
} NorFlashPhase;

/** @brief Result retained for the most recent start request or operation. */
typedef enum
{
    NOR_FLASH_RESULT_NONE = 0,
    NOR_FLASH_RESULT_IN_PROGRESS,
    NOR_FLASH_RESULT_SUCCESS,
    NOR_FLASH_RESULT_INVALID_ARGUMENT,
    NOR_FLASH_RESULT_NOT_READY,
    NOR_FLASH_RESULT_BUSY,
    NOR_FLASH_RESULT_PRECONDITION_FAILED,
    NOR_FLASH_RESULT_TRANSPORT_ERROR,
    NOR_FLASH_RESULT_WRITE_ENABLE_FAILED,
    NOR_FLASH_RESULT_TIMEOUT,
    NOR_FLASH_RESULT_VERIFY_FAILED
} NorFlashResult;

/** @brief Cached read-only SPI NOR diagnostic snapshot. */
typedef struct
{
    bool initialized;
    bool ready;
    uint8_t device_id[NOR_FLASH_DEVICE_ID_LENGTH];
    uint8_t status_register_1;
    uint8_t status_register_2;
    NorFlashOperation operation;
    NorFlashPhase phase;
    NorFlashResult last_result;
    uint32_t operation_address;
    uint16_t operation_length;
    uint16_t erase_verify_offset;
    uint32_t initialization_attempts;
    uint32_t successful_reads;
    uint32_t successful_page_programs;
    uint32_t successful_sector_erases;
    uint32_t bytes_read;
    uint32_t bytes_programmed;
    uint32_t page_program_requests;
    uint32_t sector_erase_requests;
    uint32_t write_enable_command_count;
    uint32_t page_program_command_count;
    uint32_t sector_erase_command_count;
    uint32_t identity_failures;
    uint32_t status_failures;
    uint32_t bounds_failures;
    uint32_t busy_rejections;
    uint32_t precondition_failures;
    uint32_t transport_failures;
    uint32_t write_enable_failures;
    uint32_t timeout_failures;
    uint32_t verification_failures;
} NorFlashDeviceSnapshot;

/**
 * @brief Initializes and read-only probes the exact supported device family.
 *
 * @param bus Transaction callbacks owned by the shared SPI service.
 * @return true when identity and safe status are accepted; otherwise false.
 */
bool NorFlashDevice_Init(const NorFlashDeviceBus *bus);

/**
 * @brief Reads one bounded range while no modifying operation is active.
 *
 * @param address First byte address.
 * @param data Destination buffer.
 * @param length Number of bytes from 1 to 256.
 * @return true when the complete read succeeds; otherwise false.
 */
bool NorFlashDevice_Read(
    uint32_t address,
    uint8_t *data,
    size_t length
);

/**
 * @brief Enqueues one page-bounded program operation.
 *
 * The source bytes are copied before this function returns. No SPI transaction
 * occurs until NorFlashDevice_Process() is called.
 *
 * @param address First byte address.
 * @param data Source bytes.
 * @param length Number of bytes from 1 to 256 within one page.
 * @param now_ms Current monotonic millisecond tick.
 * @return true when the request is accepted; otherwise false.
 */
bool NorFlashDevice_StartPageProgram(
    uint32_t address,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
);

/**
 * @brief Enqueues one aligned 4 KiB sector erase operation.
 *
 * @param address First byte of the sector.
 * @param now_ms Current monotonic millisecond tick.
 * @return true when the request is accepted; otherwise false.
 */
bool NorFlashDevice_StartSectorErase(
    uint32_t address,
    uint32_t now_ms
);

/**
 * @brief Advances at most one complete SPI transaction.
 *
 * @param now_ms Current monotonic millisecond tick.
 */
void NorFlashDevice_Process(uint32_t now_ms);

/** @brief Returns true while one modifying operation is active. */
bool NorFlashDevice_IsBusy(void);

/**
 * @brief Copies cached diagnostics without accessing the device.
 *
 * @param snapshot Destination snapshot.
 * @return true for a non-null destination; otherwise false.
 */
bool NorFlashDevice_GetSnapshot(NorFlashDeviceSnapshot *snapshot);

/** @brief Converts an operation identifier to a diagnostic string. */
const char *NorFlashDevice_OperationToString(NorFlashOperation operation);

/** @brief Converts a phase identifier to a diagnostic string. */
const char *NorFlashDevice_PhaseToString(NorFlashPhase phase);

/** @brief Converts a result identifier to a diagnostic string. */
const char *NorFlashDevice_ResultToString(NorFlashResult result);

#endif /* NOR_FLASH_DEVICE_H */
