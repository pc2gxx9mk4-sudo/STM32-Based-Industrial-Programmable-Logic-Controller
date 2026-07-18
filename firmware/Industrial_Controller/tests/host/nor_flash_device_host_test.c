/**
 * @file nor_flash_device_host_test.c
 * @brief Host state-machine and fault-injection tests for SPI NOR access.
 */

#include "nor_flash_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_OPCODE_LOG_CAPACITY 256U

#define HOST_OPCODE_PAGE_PROGRAM 0x02U
#define HOST_OPCODE_READ_DATA 0x03U
#define HOST_OPCODE_READ_STATUS_1 0x05U
#define HOST_OPCODE_WRITE_ENABLE 0x06U
#define HOST_OPCODE_SECTOR_ERASE 0x20U
#define HOST_OPCODE_READ_STATUS_2 0x35U
#define HOST_OPCODE_READ_JEDEC_ID 0x9FU

static uint8_t host_memory[NOR_FLASH_DEVICE_CAPACITY_BYTES];
static uint8_t host_identity[NOR_FLASH_DEVICE_ID_LENGTH];
static uint8_t host_status_1_base;
static uint8_t host_status_2;
static bool host_wel;
static bool host_wren_sets_wel;
static bool host_busy;
static bool host_busy_forever;
static uint32_t host_busy_polls_remaining;
static uint32_t host_configured_busy_polls;
static bool host_corrupt_program;
static bool host_corrupt_erase;

static bool host_transaction_active;
static uint8_t host_transaction_opcode;
static uint32_t host_transaction_address;
static uint8_t host_transaction_payload[NOR_FLASH_DEVICE_PAGE_SIZE];
static size_t host_transaction_payload_length;
static size_t host_begin_attempt_count;
static size_t host_transaction_count;
static size_t host_transfer_index;
static size_t host_fail_begin_transaction;
static size_t host_fail_transfer_transaction;
static size_t host_fail_transfer_index;
static uint8_t host_opcode_log[HOST_OPCODE_LOG_CAPACITY];
static size_t host_opcode_log_count;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static bool HostBusBegin(void *context)
{
    (void)context;
    host_begin_attempt_count++;

    if (host_begin_attempt_count ==
        host_fail_begin_transaction)
    {
        return false;
    }

    HOST_EXPECT(!host_transaction_active);
    host_transaction_active = true;
    host_transaction_opcode = 0U;
    host_transaction_address = 0U;
    host_transaction_payload_length = 0U;
    host_transfer_index = 0U;
    return true;
}

static uint8_t HostGetStatus1(void)
{
    uint8_t status = host_status_1_base;

    if (host_busy)
    {
        if (host_busy_forever)
        {
            status |= 0x01U;
        }
        else if (host_busy_polls_remaining > 0U)
        {
            status |= 0x01U;
            host_busy_polls_remaining--;
        }
        else
        {
            host_busy = false;
            host_wel = false;
        }
    }

    if (host_wel)
    {
        status |= 0x02U;
    }

    return status;
}

static bool HostBusTransfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length,
    void *context
)
{
    (void)context;
    HOST_EXPECT(host_transaction_active);
    HOST_EXPECT(length > 0U);
    HOST_EXPECT(length <= NOR_FLASH_DEVICE_PAGE_SIZE);
    host_transfer_index++;

    const size_t current_transaction =
        host_transaction_count + 1U;

    if ((current_transaction ==
         host_fail_transfer_transaction) &&
        (host_transfer_index == host_fail_transfer_index))
    {
        return false;
    }

    if (transmit_data != NULL)
    {
        if (host_transaction_opcode == 0U)
        {
            host_transaction_opcode = transmit_data[0];
            HOST_EXPECT(
                host_opcode_log_count <
                HOST_OPCODE_LOG_CAPACITY
            );

            if (host_opcode_log_count <
                HOST_OPCODE_LOG_CAPACITY)
            {
                host_opcode_log[host_opcode_log_count] =
                    host_transaction_opcode;
                host_opcode_log_count++;
            }

            if (length >= 4U)
            {
                host_transaction_address =
                    ((uint32_t)transmit_data[1] << 16U) |
                    ((uint32_t)transmit_data[2] << 8U) |
                    (uint32_t)transmit_data[3];
            }
        }
        else if (host_transaction_opcode ==
                 HOST_OPCODE_PAGE_PROGRAM)
        {
            HOST_EXPECT(length <=
                        sizeof(host_transaction_payload));
            memcpy(
                host_transaction_payload,
                transmit_data,
                length
            );
            host_transaction_payload_length = length;
        }
    }

    if (receive_data != NULL)
    {
        switch (host_transaction_opcode)
        {
            case HOST_OPCODE_READ_JEDEC_ID:
                HOST_EXPECT(length ==
                            NOR_FLASH_DEVICE_ID_LENGTH);
                memcpy(receive_data, host_identity, length);
                break;

            case HOST_OPCODE_READ_STATUS_1:
                HOST_EXPECT(length == 1U);
                receive_data[0] = HostGetStatus1();
                break;

            case HOST_OPCODE_READ_STATUS_2:
                HOST_EXPECT(length == 1U);
                receive_data[0] = host_status_2;
                break;

            case HOST_OPCODE_READ_DATA:
                HOST_EXPECT(
                    host_transaction_address <
                    NOR_FLASH_DEVICE_CAPACITY_BYTES
                );
                HOST_EXPECT(
                    length <=
                    (NOR_FLASH_DEVICE_CAPACITY_BYTES -
                     host_transaction_address)
                );
                memcpy(
                    receive_data,
                    &host_memory[host_transaction_address],
                    length
                );
                break;

            default:
                memset(receive_data, 0U, length);
                HOST_EXPECT(false);
                break;
        }
    }

    return true;
}

static void HostBusEnd(void *context)
{
    (void)context;
    HOST_EXPECT(host_transaction_active);

    if (host_transaction_opcode ==
        HOST_OPCODE_WRITE_ENABLE)
    {
        if (host_wren_sets_wel)
        {
            host_wel = true;
        }
    }
    else if ((host_transaction_opcode ==
              HOST_OPCODE_PAGE_PROGRAM) &&
             host_wel &&
             (host_transaction_payload_length > 0U))
    {
        for (size_t index = 0U;
             index < host_transaction_payload_length;
             index++)
        {
            host_memory[host_transaction_address + index] &=
                host_transaction_payload[index];
        }

        if (host_corrupt_program)
        {
            host_memory[host_transaction_address] ^=
                0x01U;
        }

        host_busy = true;
        host_busy_polls_remaining =
            host_configured_busy_polls;
    }
    else if ((host_transaction_opcode ==
              HOST_OPCODE_SECTOR_ERASE) &&
             host_wel)
    {
        memset(
            &host_memory[host_transaction_address],
            0xFF,
            NOR_FLASH_DEVICE_SECTOR_SIZE
        );

        if (host_corrupt_erase)
        {
            host_memory[host_transaction_address] = 0U;
        }

        host_busy = true;
        host_busy_polls_remaining =
            host_configured_busy_polls;
    }

    host_transaction_active = false;
    host_transaction_count++;
}

static const NorFlashDeviceBus host_bus =
{
    .begin_transaction = HostBusBegin,
    .transfer = HostBusTransfer,
    .end_transaction = HostBusEnd,
    .context = NULL
};

static void HostReset(void)
{
    memset(host_memory, 0xFF, sizeof(host_memory));
    host_identity[0] = 0xEFU;
    host_identity[1] = 0x40U;
    host_identity[2] = 0x18U;
    host_status_1_base = 0U;
    host_status_2 = 0U;
    host_wel = false;
    host_wren_sets_wel = true;
    host_busy = false;
    host_busy_forever = false;
    host_busy_polls_remaining = 0U;
    host_configured_busy_polls = 1U;
    host_corrupt_program = false;
    host_corrupt_erase = false;
    host_transaction_active = false;
    host_transaction_opcode = 0U;
    host_transaction_address = 0U;
    memset(
        host_transaction_payload,
        0,
        sizeof(host_transaction_payload)
    );
    host_transaction_payload_length = 0U;
    host_begin_attempt_count = 0U;
    host_transaction_count = 0U;
    host_transfer_index = 0U;
    host_fail_begin_transaction = 0U;
    host_fail_transfer_transaction = 0U;
    host_fail_transfer_index = 0U;
    memset(host_opcode_log, 0, sizeof(host_opcode_log));
    host_opcode_log_count = 0U;
}

static void HostInitialize(void)
{
    NorFlashDeviceSnapshot snapshot;

    HostReset();
    HOST_EXPECT(NorFlashDevice_Init(&host_bus));
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.device_id[0] == 0xEFU);
    HOST_EXPECT(snapshot.device_id[1] == 0x40U);
    HOST_EXPECT(snapshot.device_id[2] == 0x18U);
    HOST_EXPECT(host_transaction_count == 3U);
    HOST_EXPECT(host_opcode_log_count == 3U);
    HOST_EXPECT(host_opcode_log[0] ==
                HOST_OPCODE_READ_JEDEC_ID);
    HOST_EXPECT(host_opcode_log[1] ==
                HOST_OPCODE_READ_STATUS_1);
    HOST_EXPECT(host_opcode_log[2] ==
                HOST_OPCODE_READ_STATUS_2);
}

static void HostProcessOnce(uint32_t now_ms)
{
    const size_t begin_before = host_begin_attempt_count;
    const size_t complete_before = host_transaction_count;

    NorFlashDevice_Process(now_ms);

    HOST_EXPECT(
        (host_begin_attempt_count - begin_before) <= 1U
    );
    HOST_EXPECT(
        (host_transaction_count - complete_before) <= 1U
    );
}

static void HostCompleteOperation(uint32_t start_tick)
{
    for (uint32_t iteration = 0U;
         (iteration < 64U) && NorFlashDevice_IsBusy();
         iteration++)
    {
        HostProcessOnce(start_tick + iteration);
    }

    HOST_EXPECT(!NorFlashDevice_IsBusy());
}

static bool HostOpcodeWasUsed(uint8_t opcode)
{
    for (size_t index = 0U;
         index < host_opcode_log_count;
         index++)
    {
        if (host_opcode_log[index] == opcode)
        {
            return true;
        }
    }

    return false;
}

static void HostExpectNoDestructiveGlobalCommand(void)
{
    HOST_EXPECT(!HostOpcodeWasUsed(0x01U));
    HOST_EXPECT(!HostOpcodeWasUsed(0x31U));
    HOST_EXPECT(!HostOpcodeWasUsed(0x60U));
    HOST_EXPECT(!HostOpcodeWasUsed(0xC7U));
}

static void TestInitializationGate(void)
{
    NorFlashDeviceBus invalid_bus = host_bus;
    NorFlashDeviceSnapshot snapshot;
    const uint8_t unsafe_status_1[] =
    {
        0x01U, 0x02U, 0x04U, 0x08U, 0x10U
    };
    const uint8_t unsafe_status_2[] = {0x40U, 0x80U};

    HostReset();
    HOST_EXPECT(!NorFlashDevice_Init(NULL));
    invalid_bus.transfer = NULL;
    HOST_EXPECT(!NorFlashDevice_Init(&invalid_bus));
    HOST_EXPECT(!NorFlashDevice_GetSnapshot(NULL));

    HostInitialize();
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialization_attempts == 1U);
    HOST_EXPECT(snapshot.write_enable_command_count == 0U);
    HOST_EXPECT(snapshot.page_program_command_count == 0U);
    HOST_EXPECT(snapshot.sector_erase_command_count == 0U);
    HostExpectNoDestructiveGlobalCommand();

    HostReset();
    memset(host_identity, 0xFF, sizeof(host_identity));
    HOST_EXPECT(!NorFlashDevice_Init(&host_bus));
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.identity_failures == 1U);
    HOST_EXPECT(host_opcode_log_count == 1U);
    HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));

    HostReset();
    memset(host_identity, 0x00, sizeof(host_identity));
    HOST_EXPECT(!NorFlashDevice_Init(&host_bus));
    HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));

    HostReset();
    host_fail_transfer_transaction = 1U;
    host_fail_transfer_index = 2U;
    HOST_EXPECT(!NorFlashDevice_Init(&host_bus));
    HOST_EXPECT(!host_transaction_active);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.transport_failures == 1U);

    for (size_t index = 0U;
         index < sizeof(unsafe_status_1);
         index++)
    {
        HostReset();
        host_status_1_base = unsafe_status_1[index];
        HOST_EXPECT(!NorFlashDevice_Init(&host_bus));
        HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(snapshot.status_failures == 1U);
        HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));
    }

    for (size_t index = 0U;
         index < sizeof(unsafe_status_2);
         index++)
    {
        HostReset();
        host_status_2 = unsafe_status_2[index];
        HOST_EXPECT(!NorFlashDevice_Init(&host_bus));
        HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(snapshot.status_failures == 1U);
        HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));
    }
}

static void TestBoundedReads(void)
{
    uint8_t data[NOR_FLASH_DEVICE_PAGE_SIZE];
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();
    host_memory[0] = 0x12U;
    host_memory[NOR_FLASH_DEVICE_CAPACITY_BYTES - 1U] =
        0x34U;

    HOST_EXPECT(NorFlashDevice_Read(0U, data, 1U));
    HOST_EXPECT(data[0] == 0x12U);
    HOST_EXPECT(
        NorFlashDevice_Read(
            NOR_FLASH_DEVICE_CAPACITY_BYTES -
                NOR_FLASH_DEVICE_PAGE_SIZE,
            data,
            sizeof(data))
    );
    HOST_EXPECT(data[sizeof(data) - 1U] == 0x34U);
    HOST_EXPECT(!NorFlashDevice_Read(0U, NULL, 1U));
    HOST_EXPECT(!NorFlashDevice_Read(0U, data, 0U));
    HOST_EXPECT(
        !NorFlashDevice_Read(
            0U,
            data,
            NOR_FLASH_DEVICE_PAGE_SIZE + 1U)
    );
    HOST_EXPECT(
        !NorFlashDevice_Read(
            NOR_FLASH_DEVICE_CAPACITY_BYTES,
            data,
            1U)
    );
    HOST_EXPECT(!NorFlashDevice_Read(UINT32_MAX, data, 1U));
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.successful_reads == 2U);
    HOST_EXPECT(snapshot.bytes_read == 2U);
    HOST_EXPECT(snapshot.bounds_failures == 2U);
    HOST_EXPECT(snapshot.page_program_command_count == 0U);
    HOST_EXPECT(snapshot.sector_erase_command_count == 0U);
}

static void TestPageProgramAndCopy(void)
{
    uint8_t source[16];
    uint8_t expected[sizeof(source)];
    uint8_t read_byte = 0U;
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();
    memset(source, 0xA5, sizeof(source));
    memcpy(expected, source, sizeof(expected));

    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            0U,
            NULL,
            1U,
            0U)
    );
    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            0U,
            source,
            0U,
            0U)
    );
    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            0U,
            source,
            NOR_FLASH_DEVICE_PAGE_SIZE + 1U,
            0U)
    );
    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            250U,
            source,
            sizeof(source),
            0U)
    );
    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            NOR_FLASH_DEVICE_CAPACITY_BYTES,
            source,
            1U,
            0U)
    );
    HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));

    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0x01F0U,
            source,
            sizeof(source),
            100U)
    );
    memset(source, 0x5AU, sizeof(source));
    HOST_EXPECT(
        !NorFlashDevice_StartPageProgram(
            0U,
            source,
            1U,
            100U)
    );
    HOST_EXPECT(!NorFlashDevice_Read(0U, &read_byte, 1U));
    HostCompleteOperation(100U);

    HOST_EXPECT(
        memcmp(
            &host_memory[0x01F0U],
            expected,
            sizeof(expected)) == 0
    );
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_SUCCESS);
    HOST_EXPECT(snapshot.successful_page_programs == 1U);
    HOST_EXPECT(snapshot.bytes_programmed == 2U);
    HOST_EXPECT(snapshot.page_program_requests == 1U);
    HOST_EXPECT(snapshot.write_enable_command_count == 1U);
    HOST_EXPECT(snapshot.page_program_command_count == 1U);
    HOST_EXPECT(snapshot.busy_rejections == 2U);
    HostExpectNoDestructiveGlobalCommand();
}

static void TestProgramFailures(void)
{
    const uint8_t value = 0xA4U;
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();
    host_memory[0] = 0U;
    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0U,
            &value,
            1U,
            0U)
    );
    HostProcessOnce(0U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_PRECONDITION_FAILED);
    HOST_EXPECT(snapshot.precondition_failures == 1U);
    HOST_EXPECT(snapshot.write_enable_command_count == 0U);

    HostInitialize();
    host_wren_sets_wel = false;
    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0U,
            &value,
            1U,
            0U)
    );
    HostProcessOnce(0U);
    HostProcessOnce(0U);
    HostProcessOnce(0U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_WRITE_ENABLE_FAILED);
    HOST_EXPECT(snapshot.write_enable_failures == 1U);
    HOST_EXPECT(snapshot.page_program_command_count == 0U);

    HostInitialize();
    host_corrupt_program = true;
    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0U,
            &value,
            1U,
            0U)
    );
    HostCompleteOperation(0U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_VERIFY_FAILED);
    HOST_EXPECT(snapshot.verification_failures == 1U);
}

static void TestProgramTransportFailures(void)
{
    const uint8_t value = 0x55U;
    NorFlashDeviceSnapshot snapshot;

    for (size_t failed_transaction = 4U;
         failed_transaction <= 9U;
         failed_transaction++)
    {
        HostInitialize();
        host_configured_busy_polls = 0U;
        host_fail_begin_transaction = failed_transaction;
        HOST_EXPECT(
            NorFlashDevice_StartPageProgram(
                0U,
                &value,
                1U,
                0U)
        );
        HostCompleteOperation(0U);
        HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.last_result ==
                    NOR_FLASH_RESULT_TRANSPORT_ERROR);
        HOST_EXPECT(snapshot.transport_failures == 1U);
        HOST_EXPECT(!host_transaction_active);
    }

    HostInitialize();
    host_fail_transfer_transaction = 7U;
    host_fail_transfer_index = 2U;
    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0U,
            &value,
            1U,
            0U)
    );
    HostCompleteOperation(0U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_TRANSPORT_ERROR);
    HOST_EXPECT(snapshot.page_program_command_count == 1U);
    HOST_EXPECT(!host_transaction_active);
}

static void TestSectorErase(void)
{
    const uint32_t sector_address =
        NOR_FLASH_DEVICE_CAPACITY_BYTES -
        NOR_FLASH_DEVICE_SECTOR_SIZE;
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();
    memset(
        &host_memory[sector_address],
        0U,
        NOR_FLASH_DEVICE_SECTOR_SIZE
    );
    HOST_EXPECT(!NorFlashDevice_StartSectorErase(1U, 0U));
    HOST_EXPECT(
        !NorFlashDevice_StartSectorErase(
            NOR_FLASH_DEVICE_CAPACITY_BYTES,
            0U)
    );
    HOST_EXPECT(
        !NorFlashDevice_StartSectorErase(
            NOR_FLASH_DEVICE_CAPACITY_BYTES - 2048U,
            0U)
    );
    HOST_EXPECT(!HostOpcodeWasUsed(HOST_OPCODE_WRITE_ENABLE));

    HOST_EXPECT(
        NorFlashDevice_StartSectorErase(
            sector_address,
            1000U)
    );
    HostCompleteOperation(1000U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_SUCCESS);
    HOST_EXPECT(snapshot.successful_sector_erases == 1U);
    HOST_EXPECT(snapshot.sector_erase_requests == 1U);
    HOST_EXPECT(snapshot.sector_erase_command_count == 1U);

    for (size_t index = 0U;
         index < NOR_FLASH_DEVICE_SECTOR_SIZE;
         index++)
    {
        HOST_EXPECT(host_memory[sector_address + index] == 0xFFU);
    }

    HostExpectNoDestructiveGlobalCommand();

    HostInitialize();
    memset(host_memory, 0U, NOR_FLASH_DEVICE_SECTOR_SIZE);
    host_corrupt_erase = true;
    HOST_EXPECT(NorFlashDevice_StartSectorErase(0U, 0U));
    HostCompleteOperation(0U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_VERIFY_FAILED);
    HOST_EXPECT(snapshot.verification_failures == 1U);
}

static void TestTimeoutsAcrossTickWrap(void)
{
    const uint8_t value = 0x33U;
    const uint32_t base_tick = UINT32_MAX - 5U;
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();
    host_busy_forever = true;
    HOST_EXPECT(
        NorFlashDevice_StartPageProgram(
            0U,
            &value,
            1U,
            base_tick)
    );
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick + 9U);
    const size_t transactions_before_timeout =
        host_transaction_count;
    HostProcessOnce(base_tick + 10U);
    HOST_EXPECT(
        host_transaction_count ==
        transactions_before_timeout
    );
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_TIMEOUT);
    HOST_EXPECT(snapshot.timeout_failures == 1U);

    HostInitialize();
    host_busy_forever = true;
    HOST_EXPECT(
        NorFlashDevice_StartSectorErase(
            0U,
            base_tick)
    );
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick);
    HostProcessOnce(base_tick + 999U);
    HostProcessOnce(base_tick + 1000U);
    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.ready);
    HOST_EXPECT(snapshot.last_result ==
                NOR_FLASH_RESULT_TIMEOUT);
    HOST_EXPECT(snapshot.timeout_failures == 1U);
}

static void TestSnapshotSaturationAndStrings(void)
{
    uint8_t value = 0U;
    NorFlashDeviceSnapshot snapshot;

    HostInitialize();

    for (uint8_t index = 0U; index < 5U; index++)
    {
        HOST_EXPECT(!NorFlashDevice_Read(0U, &value, 0U));
    }

    HOST_EXPECT(NorFlashDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.bounds_failures == 2U);
    HOST_EXPECT(
        strcmp(
            NorFlashDevice_OperationToString(
                NOR_FLASH_OPERATION_PAGE_PROGRAM),
            "PAGE_PROGRAM") == 0
    );
    HOST_EXPECT(
        strcmp(
            NorFlashDevice_PhaseToString(
                NOR_FLASH_PHASE_POLL_BUSY),
            "POLL_BUSY") == 0
    );
    HOST_EXPECT(
        strcmp(
            NorFlashDevice_ResultToString(
                NOR_FLASH_RESULT_TIMEOUT),
            "TIMEOUT") == 0
    );
    HOST_EXPECT(
        strcmp(
            NorFlashDevice_ResultToString(
                (NorFlashResult)99),
            "NONE") == 0
    );
}

int main(void)
{
    TestInitializationGate();
    TestBoundedReads();
    TestPageProgramAndCopy();
    TestProgramFailures();
    TestProgramTransportFailures();
    TestSectorErase();
    TestTimeoutsAcrossTickWrap();
    TestSnapshotSaturationAndStrings();

    if (host_failure_count != 0U)
    {
        (void)printf(
            "SPI NOR host tests: FAIL assertions=%lu failures=%lu\n",
            (unsigned long)host_assertion_count,
            (unsigned long)host_failure_count
        );
        return 1;
    }

    (void)printf(
        "SPI NOR host tests: PASS assertions=%lu\n",
        (unsigned long)host_assertion_count
    );
    return 0;
}
