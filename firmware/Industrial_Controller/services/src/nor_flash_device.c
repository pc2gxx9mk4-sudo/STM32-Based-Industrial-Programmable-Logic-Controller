/**
 * @file nor_flash_device.c
 * @brief Implements fail-closed cooperative W25Q128JV access.
 */

#include "nor_flash_device.h"

#include <limits.h>
#include <string.h>

#ifndef NOR_FLASH_DEVICE_COUNTER_MAX
#define NOR_FLASH_DEVICE_COUNTER_MAX UINT32_MAX
#endif

#define NOR_FLASH_OPCODE_PAGE_PROGRAM 0x02U
#define NOR_FLASH_OPCODE_READ_DATA 0x03U
#define NOR_FLASH_OPCODE_READ_STATUS_1 0x05U
#define NOR_FLASH_OPCODE_WRITE_ENABLE 0x06U
#define NOR_FLASH_OPCODE_SECTOR_ERASE 0x20U
#define NOR_FLASH_OPCODE_READ_STATUS_2 0x35U
#define NOR_FLASH_OPCODE_READ_JEDEC_ID 0x9FU

#define NOR_FLASH_STATUS_1_BUSY_MASK 0x01U
#define NOR_FLASH_STATUS_1_WEL_MASK 0x02U
#define NOR_FLASH_STATUS_1_BP_MASK 0x1CU
#define NOR_FLASH_STATUS_2_CMP_MASK 0x40U
#define NOR_FLASH_STATUS_2_SUS_MASK 0x80U

#define NOR_FLASH_COMMAND_LENGTH 1U
#define NOR_FLASH_ADDRESS_LENGTH 3U
#define NOR_FLASH_HEADER_LENGTH \
    (NOR_FLASH_COMMAND_LENGTH + NOR_FLASH_ADDRESS_LENGTH)
#define NOR_FLASH_BUSY_POLL_INTERVAL_MS 1U
#define NOR_FLASH_PAGE_PROGRAM_TIMEOUT_MS 10U
#define NOR_FLASH_SECTOR_ERASE_TIMEOUT_MS 1000U

static const uint8_t expected_device_id[NOR_FLASH_DEVICE_ID_LENGTH] =
{
    0xEFU, 0x40U, 0x18U
};

static NorFlashDeviceBus device_bus;
static NorFlashDeviceSnapshot device_snapshot;
static uint8_t program_buffer[NOR_FLASH_DEVICE_PAGE_SIZE];
static uint8_t scratch_buffer[NOR_FLASH_DEVICE_PAGE_SIZE];
static uint32_t command_issue_tick_ms;
static uint32_t last_poll_tick_ms;

_Static_assert(
    NOR_FLASH_DEVICE_CAPACITY_BYTES == 0x01000000UL,
    "W25Q128JV capacity must fit the 24-bit address space"
);

_Static_assert(
    NOR_FLASH_DEVICE_PAGE_SIZE == 256U,
    "W25Q128JV page size must remain frozen"
);

_Static_assert(
    (NOR_FLASH_DEVICE_SECTOR_SIZE %
     NOR_FLASH_DEVICE_PAGE_SIZE) == 0U,
    "Sector verification must use complete page-sized chunks"
);

static void NorFlashDevice_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)NOR_FLASH_DEVICE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void NorFlashDevice_Add(uint32_t *counter, size_t value)
{
    if (counter == NULL)
    {
        return;
    }

    const uint32_t maximum =
        (uint32_t)NOR_FLASH_DEVICE_COUNTER_MAX;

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

static bool NorFlashDevice_IsRangeValid(
    uint32_t address,
    const void *data,
    size_t length
)
{
    if ((data == NULL) ||
        (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE) ||
        (address >= NOR_FLASH_DEVICE_CAPACITY_BYTES) ||
        (length >
         ((size_t)NOR_FLASH_DEVICE_CAPACITY_BYTES -
          (size_t)address)))
    {
        NorFlashDevice_Increment(
            &device_snapshot.bounds_failures
        );
        return false;
    }

    return true;
}

static bool NorFlashDevice_Begin(void)
{
    if (!device_bus.begin_transaction(device_bus.context))
    {
        NorFlashDevice_Increment(
            &device_snapshot.transport_failures
        );
        return false;
    }

    return true;
}

static bool NorFlashDevice_Transfer(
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
        NorFlashDevice_Increment(
            &device_snapshot.transport_failures
        );
        return false;
    }

    return true;
}

static void NorFlashDevice_End(void)
{
    device_bus.end_transaction(device_bus.context);
}

static bool NorFlashDevice_ReadRegister(
    uint8_t opcode,
    uint8_t *value
)
{
    uint8_t received_value = 0U;

    if ((value == NULL) || !NorFlashDevice_Begin())
    {
        return false;
    }

    const bool succeeded =
        NorFlashDevice_Transfer(
            &opcode,
            NULL,
            NOR_FLASH_COMMAND_LENGTH
        ) &&
        NorFlashDevice_Transfer(
            NULL,
            &received_value,
            1U
        );

    NorFlashDevice_End();

    if (!succeeded)
    {
        return false;
    }

    *value = received_value;
    return true;
}

static bool NorFlashDevice_ReadDataInternal(
    uint32_t address,
    uint8_t *data,
    size_t length
)
{
    const uint8_t header[NOR_FLASH_HEADER_LENGTH] =
    {
        NOR_FLASH_OPCODE_READ_DATA,
        (uint8_t)(address >> 16U),
        (uint8_t)(address >> 8U),
        (uint8_t)address
    };

    if (!NorFlashDevice_Begin())
    {
        return false;
    }

    const bool succeeded =
        NorFlashDevice_Transfer(
            header,
            NULL,
            sizeof(header)
        ) &&
        NorFlashDevice_Transfer(
            NULL,
            data,
            length
        );

    NorFlashDevice_End();
    return succeeded;
}

static bool NorFlashDevice_SendCommand(uint8_t opcode)
{
    if (!NorFlashDevice_Begin())
    {
        return false;
    }

    const bool succeeded =
        NorFlashDevice_Transfer(
            &opcode,
            NULL,
            NOR_FLASH_COMMAND_LENGTH
        );

    NorFlashDevice_End();
    return succeeded;
}

static bool NorFlashDevice_SendAddressCommand(
    uint8_t opcode,
    uint32_t address
)
{
    const uint8_t header[NOR_FLASH_HEADER_LENGTH] =
    {
        opcode,
        (uint8_t)(address >> 16U),
        (uint8_t)(address >> 8U),
        (uint8_t)address
    };

    if (!NorFlashDevice_Begin())
    {
        return false;
    }

    const bool succeeded =
        NorFlashDevice_Transfer(
            header,
            NULL,
            sizeof(header)
        );

    NorFlashDevice_End();
    return succeeded;
}

static bool NorFlashDevice_SendProgramCommand(void)
{
    const uint32_t address = device_snapshot.operation_address;
    const uint8_t header[NOR_FLASH_HEADER_LENGTH] =
    {
        NOR_FLASH_OPCODE_PAGE_PROGRAM,
        (uint8_t)(address >> 16U),
        (uint8_t)(address >> 8U),
        (uint8_t)address
    };

    if (!NorFlashDevice_Begin())
    {
        return false;
    }

    const bool header_succeeded =
        NorFlashDevice_Transfer(
            header,
            NULL,
            sizeof(header)
        );

    if (header_succeeded)
    {
        NorFlashDevice_Increment(
            &device_snapshot.page_program_command_count
        );
    }

    const bool data_succeeded =
        header_succeeded &&
        NorFlashDevice_Transfer(
            program_buffer,
            NULL,
            device_snapshot.operation_length
        );

    NorFlashDevice_End();
    return data_succeeded;
}

static void NorFlashDevice_Complete(
    NorFlashResult result,
    bool fail_closed
)
{
    device_snapshot.last_result = result;
    device_snapshot.operation = NOR_FLASH_OPERATION_NONE;
    device_snapshot.phase = NOR_FLASH_PHASE_IDLE;
    device_snapshot.erase_verify_offset = 0U;

    if (fail_closed)
    {
        device_snapshot.ready = false;
    }
}

static void NorFlashDevice_TransportFailure(void)
{
    NorFlashDevice_Complete(
        NOR_FLASH_RESULT_TRANSPORT_ERROR,
        true
    );
}

static void NorFlashDevice_VerifyProgramPrecondition(void)
{
    if (!NorFlashDevice_ReadDataInternal(
            device_snapshot.operation_address,
            scratch_buffer,
            device_snapshot.operation_length))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    for (size_t index = 0U;
         index < device_snapshot.operation_length;
         index++)
    {
        if ((scratch_buffer[index] & program_buffer[index]) !=
            program_buffer[index])
        {
            NorFlashDevice_Increment(
                &device_snapshot.precondition_failures
            );
            NorFlashDevice_Complete(
                NOR_FLASH_RESULT_PRECONDITION_FAILED,
                false
            );
            return;
        }
    }

    device_snapshot.phase = NOR_FLASH_PHASE_WRITE_ENABLE;
}

static void NorFlashDevice_ProcessWriteEnable(void)
{
    if (!NorFlashDevice_SendCommand(
            NOR_FLASH_OPCODE_WRITE_ENABLE))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    NorFlashDevice_Increment(
        &device_snapshot.write_enable_command_count
    );
    device_snapshot.phase =
        NOR_FLASH_PHASE_VERIFY_WRITE_ENABLE;
}

static void NorFlashDevice_ProcessWriteEnableVerification(void)
{
    uint8_t status = 0U;

    if (!NorFlashDevice_ReadRegister(
            NOR_FLASH_OPCODE_READ_STATUS_1,
            &status))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    device_snapshot.status_register_1 = status;

    if (((status & NOR_FLASH_STATUS_1_WEL_MASK) == 0U) ||
        ((status & (NOR_FLASH_STATUS_1_BUSY_MASK |
                    NOR_FLASH_STATUS_1_BP_MASK)) != 0U))
    {
        NorFlashDevice_Increment(
            &device_snapshot.write_enable_failures
        );
        NorFlashDevice_Complete(
            NOR_FLASH_RESULT_WRITE_ENABLE_FAILED,
            true
        );
        return;
    }

    device_snapshot.phase =
        (device_snapshot.operation ==
         NOR_FLASH_OPERATION_PAGE_PROGRAM) ?
            NOR_FLASH_PHASE_ISSUE_PROGRAM :
            NOR_FLASH_PHASE_ISSUE_ERASE;
}

static void NorFlashDevice_ProcessProgramIssue(uint32_t now_ms)
{
    if (!NorFlashDevice_SendProgramCommand())
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    command_issue_tick_ms = now_ms;
    last_poll_tick_ms = now_ms;
    device_snapshot.phase = NOR_FLASH_PHASE_POLL_BUSY;
}

static void NorFlashDevice_ProcessEraseIssue(uint32_t now_ms)
{
    if (!NorFlashDevice_SendAddressCommand(
            NOR_FLASH_OPCODE_SECTOR_ERASE,
            device_snapshot.operation_address))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    NorFlashDevice_Increment(
        &device_snapshot.sector_erase_command_count
    );
    command_issue_tick_ms = now_ms;
    last_poll_tick_ms = now_ms;
    device_snapshot.phase = NOR_FLASH_PHASE_POLL_BUSY;
}

static void NorFlashDevice_ProcessBusyPoll(uint32_t now_ms)
{
    const uint32_t timeout_ms =
        (device_snapshot.operation ==
         NOR_FLASH_OPERATION_PAGE_PROGRAM) ?
            NOR_FLASH_PAGE_PROGRAM_TIMEOUT_MS :
            NOR_FLASH_SECTOR_ERASE_TIMEOUT_MS;

    if ((uint32_t)(now_ms - command_issue_tick_ms) >= timeout_ms)
    {
        NorFlashDevice_Increment(
            &device_snapshot.timeout_failures
        );
        NorFlashDevice_Complete(
            NOR_FLASH_RESULT_TIMEOUT,
            true
        );
        return;
    }

    if ((uint32_t)(now_ms - last_poll_tick_ms) <
        NOR_FLASH_BUSY_POLL_INTERVAL_MS)
    {
        return;
    }

    uint8_t status = 0U;

    if (!NorFlashDevice_ReadRegister(
            NOR_FLASH_OPCODE_READ_STATUS_1,
            &status))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    last_poll_tick_ms = now_ms;
    device_snapshot.status_register_1 = status;

    if ((status & NOR_FLASH_STATUS_1_BUSY_MASK) != 0U)
    {
        return;
    }

    if ((status & (NOR_FLASH_STATUS_1_WEL_MASK |
                   NOR_FLASH_STATUS_1_BP_MASK)) != 0U)
    {
        NorFlashDevice_Increment(
            &device_snapshot.status_failures
        );
        NorFlashDevice_Complete(
            NOR_FLASH_RESULT_VERIFY_FAILED,
            true
        );
        return;
    }

    device_snapshot.phase =
        (device_snapshot.operation ==
         NOR_FLASH_OPERATION_PAGE_PROGRAM) ?
            NOR_FLASH_PHASE_VERIFY_PROGRAM :
            NOR_FLASH_PHASE_VERIFY_ERASE;
}

static void NorFlashDevice_ProcessProgramVerification(void)
{
    if (!NorFlashDevice_ReadDataInternal(
            device_snapshot.operation_address,
            scratch_buffer,
            device_snapshot.operation_length))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    if (memcmp(
            scratch_buffer,
            program_buffer,
            device_snapshot.operation_length) != 0)
    {
        NorFlashDevice_Increment(
            &device_snapshot.verification_failures
        );
        NorFlashDevice_Complete(
            NOR_FLASH_RESULT_VERIFY_FAILED,
            true
        );
        return;
    }

    NorFlashDevice_Increment(
        &device_snapshot.successful_page_programs
    );
    NorFlashDevice_Add(
        &device_snapshot.bytes_programmed,
        device_snapshot.operation_length
    );
    NorFlashDevice_Complete(
        NOR_FLASH_RESULT_SUCCESS,
        false
    );
}

static void NorFlashDevice_ProcessEraseVerification(void)
{
    const uint32_t verify_address =
        device_snapshot.operation_address +
        device_snapshot.erase_verify_offset;

    if (!NorFlashDevice_ReadDataInternal(
            verify_address,
            scratch_buffer,
            sizeof(scratch_buffer)))
    {
        NorFlashDevice_TransportFailure();
        return;
    }

    for (size_t index = 0U;
         index < sizeof(scratch_buffer);
         index++)
    {
        if (scratch_buffer[index] != 0xFFU)
        {
            NorFlashDevice_Increment(
                &device_snapshot.verification_failures
            );
            NorFlashDevice_Complete(
                NOR_FLASH_RESULT_VERIFY_FAILED,
                true
            );
            return;
        }
    }

    device_snapshot.erase_verify_offset +=
        NOR_FLASH_DEVICE_PAGE_SIZE;

    if (device_snapshot.erase_verify_offset >=
        NOR_FLASH_DEVICE_SECTOR_SIZE)
    {
        NorFlashDevice_Increment(
            &device_snapshot.successful_sector_erases
        );
        NorFlashDevice_Complete(
            NOR_FLASH_RESULT_SUCCESS,
            false
        );
    }
}

bool NorFlashDevice_Init(const NorFlashDeviceBus *bus)
{
    memset(&device_bus, 0, sizeof(device_bus));
    memset(&device_snapshot, 0, sizeof(device_snapshot));
    memset(program_buffer, 0, sizeof(program_buffer));
    memset(scratch_buffer, 0, sizeof(scratch_buffer));
    command_issue_tick_ms = 0U;
    last_poll_tick_ms = 0U;

    if ((bus == NULL) ||
        (bus->begin_transaction == NULL) ||
        (bus->transfer == NULL) ||
        (bus->end_transaction == NULL))
    {
        return false;
    }

    device_bus = *bus;
    device_snapshot.initialized = true;
    NorFlashDevice_Increment(
        &device_snapshot.initialization_attempts
    );

    const uint8_t opcode = NOR_FLASH_OPCODE_READ_JEDEC_ID;

    if (!NorFlashDevice_Begin())
    {
        return false;
    }

    const bool identity_succeeded =
        NorFlashDevice_Transfer(
            &opcode,
            NULL,
            NOR_FLASH_COMMAND_LENGTH
        ) &&
        NorFlashDevice_Transfer(
            NULL,
            device_snapshot.device_id,
            NOR_FLASH_DEVICE_ID_LENGTH
        );

    NorFlashDevice_End();

    if (!identity_succeeded)
    {
        return false;
    }

    if (memcmp(
            device_snapshot.device_id,
            expected_device_id,
            sizeof(expected_device_id)) != 0)
    {
        NorFlashDevice_Increment(
            &device_snapshot.identity_failures
        );
        return false;
    }

    if (!NorFlashDevice_ReadRegister(
            NOR_FLASH_OPCODE_READ_STATUS_1,
            &device_snapshot.status_register_1) ||
        !NorFlashDevice_ReadRegister(
            NOR_FLASH_OPCODE_READ_STATUS_2,
            &device_snapshot.status_register_2))
    {
        return false;
    }

    if ((device_snapshot.status_register_1 &
         (NOR_FLASH_STATUS_1_BUSY_MASK |
          NOR_FLASH_STATUS_1_WEL_MASK |
          NOR_FLASH_STATUS_1_BP_MASK)) != 0U ||
        (device_snapshot.status_register_2 &
         (NOR_FLASH_STATUS_2_CMP_MASK |
          NOR_FLASH_STATUS_2_SUS_MASK)) != 0U)
    {
        NorFlashDevice_Increment(
            &device_snapshot.status_failures
        );
        return false;
    }

    device_snapshot.ready = true;
    return true;
}

bool NorFlashDevice_Read(
    uint32_t address,
    uint8_t *data,
    size_t length
)
{
    if (!device_snapshot.ready)
    {
        device_snapshot.last_result =
            NOR_FLASH_RESULT_NOT_READY;
        return false;
    }

    if (NorFlashDevice_IsBusy())
    {
        NorFlashDevice_Increment(
            &device_snapshot.busy_rejections
        );
        return false;
    }

    if (!NorFlashDevice_IsRangeValid(
            address,
            data,
            length))
    {
        device_snapshot.last_result =
            NOR_FLASH_RESULT_INVALID_ARGUMENT;
        return false;
    }

    if (!NorFlashDevice_ReadDataInternal(
            address,
            data,
            length))
    {
        device_snapshot.ready = false;
        device_snapshot.last_result =
            NOR_FLASH_RESULT_TRANSPORT_ERROR;
        return false;
    }

    NorFlashDevice_Increment(
        &device_snapshot.successful_reads
    );
    NorFlashDevice_Add(
        &device_snapshot.bytes_read,
        length
    );
    device_snapshot.last_result = NOR_FLASH_RESULT_SUCCESS;
    return true;
}

bool NorFlashDevice_StartPageProgram(
    uint32_t address,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    if (!device_snapshot.ready)
    {
        device_snapshot.last_result =
            NOR_FLASH_RESULT_NOT_READY;
        return false;
    }

    if (NorFlashDevice_IsBusy())
    {
        NorFlashDevice_Increment(
            &device_snapshot.busy_rejections
        );
        return false;
    }

    if (!NorFlashDevice_IsRangeValid(
            address,
            data,
            length) ||
        (((address &
           (NOR_FLASH_DEVICE_PAGE_SIZE - 1U)) +
          length) > NOR_FLASH_DEVICE_PAGE_SIZE))
    {
        if ((data != NULL) &&
            (length > 0U) &&
            (length <= NOR_FLASH_DEVICE_PAGE_SIZE) &&
            (address < NOR_FLASH_DEVICE_CAPACITY_BYTES))
        {
            NorFlashDevice_Increment(
                &device_snapshot.bounds_failures
            );
        }

        device_snapshot.last_result =
            NOR_FLASH_RESULT_INVALID_ARGUMENT;
        return false;
    }

    memcpy(program_buffer, data, length);
    device_snapshot.operation =
        NOR_FLASH_OPERATION_PAGE_PROGRAM;
    device_snapshot.phase =
        NOR_FLASH_PHASE_PROGRAM_PRECHECK;
    device_snapshot.last_result =
        NOR_FLASH_RESULT_IN_PROGRESS;
    device_snapshot.operation_address = address;
    device_snapshot.operation_length = (uint16_t)length;
    device_snapshot.erase_verify_offset = 0U;
    command_issue_tick_ms = now_ms;
    last_poll_tick_ms = now_ms;
    NorFlashDevice_Increment(
        &device_snapshot.page_program_requests
    );
    return true;
}

bool NorFlashDevice_StartSectorErase(
    uint32_t address,
    uint32_t now_ms
)
{
    if (!device_snapshot.ready)
    {
        device_snapshot.last_result =
            NOR_FLASH_RESULT_NOT_READY;
        return false;
    }

    if (NorFlashDevice_IsBusy())
    {
        NorFlashDevice_Increment(
            &device_snapshot.busy_rejections
        );
        return false;
    }

    if ((address >= NOR_FLASH_DEVICE_CAPACITY_BYTES) ||
        ((address & (NOR_FLASH_DEVICE_SECTOR_SIZE - 1U)) != 0U) ||
        ((NOR_FLASH_DEVICE_CAPACITY_BYTES - address) <
         NOR_FLASH_DEVICE_SECTOR_SIZE))
    {
        NorFlashDevice_Increment(
            &device_snapshot.bounds_failures
        );
        device_snapshot.last_result =
            NOR_FLASH_RESULT_INVALID_ARGUMENT;
        return false;
    }

    device_snapshot.operation =
        NOR_FLASH_OPERATION_SECTOR_ERASE;
    device_snapshot.phase = NOR_FLASH_PHASE_WRITE_ENABLE;
    device_snapshot.last_result =
        NOR_FLASH_RESULT_IN_PROGRESS;
    device_snapshot.operation_address = address;
    device_snapshot.operation_length = 0U;
    device_snapshot.erase_verify_offset = 0U;
    command_issue_tick_ms = now_ms;
    last_poll_tick_ms = now_ms;
    NorFlashDevice_Increment(
        &device_snapshot.sector_erase_requests
    );
    return true;
}

void NorFlashDevice_Process(uint32_t now_ms)
{
    if (!device_snapshot.ready ||
        !NorFlashDevice_IsBusy())
    {
        return;
    }

    switch (device_snapshot.phase)
    {
        case NOR_FLASH_PHASE_PROGRAM_PRECHECK:
            NorFlashDevice_VerifyProgramPrecondition();
            break;

        case NOR_FLASH_PHASE_WRITE_ENABLE:
            NorFlashDevice_ProcessWriteEnable();
            break;

        case NOR_FLASH_PHASE_VERIFY_WRITE_ENABLE:
            NorFlashDevice_ProcessWriteEnableVerification();
            break;

        case NOR_FLASH_PHASE_ISSUE_PROGRAM:
            NorFlashDevice_ProcessProgramIssue(now_ms);
            break;

        case NOR_FLASH_PHASE_ISSUE_ERASE:
            NorFlashDevice_ProcessEraseIssue(now_ms);
            break;

        case NOR_FLASH_PHASE_POLL_BUSY:
            NorFlashDevice_ProcessBusyPoll(now_ms);
            break;

        case NOR_FLASH_PHASE_VERIFY_PROGRAM:
            NorFlashDevice_ProcessProgramVerification();
            break;

        case NOR_FLASH_PHASE_VERIFY_ERASE:
            NorFlashDevice_ProcessEraseVerification();
            break;

        case NOR_FLASH_PHASE_IDLE:
        default:
            NorFlashDevice_Complete(
                NOR_FLASH_RESULT_INVALID_ARGUMENT,
                true
            );
            break;
    }
}

bool NorFlashDevice_IsBusy(void)
{
    return (device_snapshot.operation !=
            NOR_FLASH_OPERATION_NONE);
}

bool NorFlashDevice_GetSnapshot(NorFlashDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = device_snapshot;
    return true;
}

const char *NorFlashDevice_OperationToString(NorFlashOperation operation)
{
    switch (operation)
    {
        case NOR_FLASH_OPERATION_PAGE_PROGRAM:
            return "PAGE_PROGRAM";

        case NOR_FLASH_OPERATION_SECTOR_ERASE:
            return "SECTOR_ERASE";

        case NOR_FLASH_OPERATION_NONE:
        default:
            return "NONE";
    }
}

const char *NorFlashDevice_PhaseToString(NorFlashPhase phase)
{
    switch (phase)
    {
        case NOR_FLASH_PHASE_PROGRAM_PRECHECK:
            return "PROGRAM_PRECHECK";

        case NOR_FLASH_PHASE_WRITE_ENABLE:
            return "WRITE_ENABLE";

        case NOR_FLASH_PHASE_VERIFY_WRITE_ENABLE:
            return "VERIFY_WEL";

        case NOR_FLASH_PHASE_ISSUE_PROGRAM:
            return "ISSUE_PROGRAM";

        case NOR_FLASH_PHASE_ISSUE_ERASE:
            return "ISSUE_ERASE";

        case NOR_FLASH_PHASE_POLL_BUSY:
            return "POLL_BUSY";

        case NOR_FLASH_PHASE_VERIFY_PROGRAM:
            return "VERIFY_PROGRAM";

        case NOR_FLASH_PHASE_VERIFY_ERASE:
            return "VERIFY_ERASE";

        case NOR_FLASH_PHASE_IDLE:
        default:
            return "IDLE";
    }
}

const char *NorFlashDevice_ResultToString(NorFlashResult result)
{
    switch (result)
    {
        case NOR_FLASH_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";

        case NOR_FLASH_RESULT_SUCCESS:
            return "SUCCESS";

        case NOR_FLASH_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";

        case NOR_FLASH_RESULT_NOT_READY:
            return "NOT_READY";

        case NOR_FLASH_RESULT_BUSY:
            return "BUSY";

        case NOR_FLASH_RESULT_PRECONDITION_FAILED:
            return "PRECONDITION_FAILED";

        case NOR_FLASH_RESULT_TRANSPORT_ERROR:
            return "TRANSPORT_ERROR";

        case NOR_FLASH_RESULT_WRITE_ENABLE_FAILED:
            return "WRITE_ENABLE_FAILED";

        case NOR_FLASH_RESULT_TIMEOUT:
            return "TIMEOUT";

        case NOR_FLASH_RESULT_VERIFY_FAILED:
            return "VERIFY_FAILED";

        case NOR_FLASH_RESULT_NONE:
        default:
            return "NONE";
    }
}
