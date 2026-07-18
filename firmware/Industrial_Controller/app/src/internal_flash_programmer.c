/**
 * @file internal_flash_programmer.c
 * @brief Implements bounded sector erase, word program, and readback.
 */

#include "internal_flash_programmer.h"

#include "boot_image_identity.h"

#include <limits.h>
#include <string.h>

#ifndef INTERNAL_FLASH_PROGRAMMER_COUNTER_MAX
#define INTERNAL_FLASH_PROGRAMMER_COUNTER_MAX UINT32_MAX
#endif

static const uint8_t application_sectors
    [INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT] = {4U, 5U, 6U, 7U};

static InternalFlashProgrammerPort flash_port;
static InternalFlashProgrammerSnapshot flash_snapshot;
static InternalFlashSourceReadCallback active_source_read;
static void *active_source_context;
static uint8_t source_buffer[INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE];
static uint8_t verification_buffer[INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE];

_Static_assert(
    INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE % sizeof(uint32_t) == 0U,
    "Internal Flash chunk must contain complete words"
);
_Static_assert(
    INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT == 4U,
    "STM32F446RE production application must own sectors 4 through 7"
);

static void InternalFlashProgrammer_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)INTERNAL_FLASH_PROGRAMMER_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static void InternalFlashProgrammer_Add(uint32_t *counter, size_t value)
{
    const uint32_t maximum =
        (uint32_t)INTERNAL_FLASH_PROGRAMMER_COUNTER_MAX;

    if ((counter == NULL) || (*counter >= maximum))
    {
        return;
    }
    if ((value > (size_t)maximum) ||
        ((uint32_t)value > (maximum - *counter)))
    {
        *counter = maximum;
    }
    else
    {
        *counter += (uint32_t)value;
    }
}

static bool InternalFlashProgrammer_PortIsValid(
    const InternalFlashProgrammerPort *port
)
{
    return (port != NULL) && (port->supply_safe != NULL) &&
           (port->unlock != NULL) &&
           (port->erase_sector != NULL) &&
           (port->program_word != NULL) &&
           (port->read != NULL) && (port->lock != NULL);
}

static void InternalFlashProgrammer_Fail(
    InternalFlashProgrammerResult result
)
{
    InternalFlashProgrammer_Increment(&flash_snapshot.failures);
    flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_FAILED;
    flash_snapshot.last_result = result;
    active_source_read = NULL;
    active_source_context = NULL;
    memset(source_buffer, 0, sizeof(source_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));
}

static bool InternalFlashProgrammer_Unlock(void)
{
    InternalFlashProgrammer_Increment(&flash_snapshot.unlock_attempts);
    return flash_port.unlock(flash_port.context);
}

static bool InternalFlashProgrammer_SupplyIsSafe(void)
{
    InternalFlashProgrammer_Increment(&flash_snapshot.supply_checks);
    if (flash_port.supply_safe(flash_port.context))
    {
        return true;
    }
    InternalFlashProgrammer_Increment(
        &flash_snapshot.unsafe_supply_rejections
    );
    return false;
}

static bool InternalFlashProgrammer_Lock(void)
{
    InternalFlashProgrammer_Increment(&flash_snapshot.lock_attempts);
    return flash_port.lock(flash_port.context);
}

bool InternalFlashProgrammer_Init(
    const InternalFlashProgrammerPort *port
)
{
    const uint32_t prior_attempts = flash_snapshot.initialization_attempts;

    memset(&flash_port, 0, sizeof(flash_port));
    memset(&flash_snapshot, 0, sizeof(flash_snapshot));
    active_source_read = NULL;
    active_source_context = NULL;
    memset(source_buffer, 0, sizeof(source_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));
    flash_snapshot.initialized = true;
    flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_DISABLED;
    flash_snapshot.initialization_attempts = prior_attempts;
    InternalFlashProgrammer_Increment(&flash_snapshot.initialization_attempts);

    if (!InternalFlashProgrammer_PortIsValid(port))
    {
        flash_snapshot.last_result =
            INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_CONFIGURATION;
        return false;
    }

    flash_port = *port;
    flash_snapshot.ready = true;
    flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_IDLE;
    flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_READY;
    return true;
}

bool InternalFlashProgrammer_Start(
    uint32_t image_length,
    InternalFlashSourceReadCallback source_read,
    void *source_context
)
{
    InternalFlashProgrammer_Increment(&flash_snapshot.start_requests);

    if ((flash_snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_ERASING) ||
        (flash_snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING))
    {
        InternalFlashProgrammer_Increment(&flash_snapshot.busy_rejections);
        flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_BUSY;
        return false;
    }
    if (!flash_snapshot.ready)
    {
        flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_NOT_READY;
        return false;
    }
    if ((source_read == NULL) ||
        (image_length < BOOT_IMAGE_MIN_LENGTH_BYTES) ||
        (image_length > BOOT_IMAGE_MAX_LENGTH_BYTES))
    {
        InternalFlashProgrammer_Increment(&flash_snapshot.invalid_requests);
        flash_snapshot.last_result =
            INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_ARGUMENT;
        return false;
    }

    flash_snapshot.next_sector = 0U;
    flash_snapshot.image_length = image_length;
    flash_snapshot.programmed_length = 0U;
    flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_ERASING;
    flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_IN_PROGRESS;
    active_source_read = source_read;
    active_source_context = source_context;
    memset(source_buffer, 0, sizeof(source_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));
    InternalFlashProgrammer_Increment(&flash_snapshot.accepted_starts);
    return true;
}

static void InternalFlashProgrammer_ProcessErase(void)
{
    if (flash_snapshot.next_sector >=
        INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT)
    {
        flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING;
        return;
    }

    if (!InternalFlashProgrammer_SupplyIsSafe())
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY
        );
        return;
    }
    if (!InternalFlashProgrammer_Unlock())
    {
        (void)InternalFlashProgrammer_Lock();
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE
        );
        return;
    }

    InternalFlashProgrammer_Increment(&flash_snapshot.erase_attempts);
    const bool erased = flash_port.erase_sector(
        application_sectors[flash_snapshot.next_sector],
        flash_port.context
    );
    const bool locked = InternalFlashProgrammer_Lock();
    if (!erased)
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_ERASE_FAILURE
        );
        return;
    }
    if (!locked)
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE
        );
        return;
    }

    flash_snapshot.next_sector++;
    InternalFlashProgrammer_Increment(&flash_snapshot.erased_sectors);
    if (flash_snapshot.next_sector ==
        INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT)
    {
        flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING;
    }
}

static uint32_t InternalFlashProgrammer_ReadWord(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void InternalFlashProgrammer_ProcessProgram(void)
{
    const uint32_t remaining =
        flash_snapshot.image_length - flash_snapshot.programmed_length;
    if (remaining == 0U)
    {
        flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE;
        flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_SUCCESS;
        active_source_read = NULL;
        active_source_context = NULL;
        return;
    }

    const size_t source_length =
        (remaining > INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE) ?
            INTERNAL_FLASH_PROGRAMMER_CHUNK_SIZE :
            (size_t)remaining;
    const size_t programmed_length = (source_length + 3U) & ~(size_t)3U;
    const uint32_t target_address =
        BOOT_APPLICATION_BASE_ADDRESS + flash_snapshot.programmed_length;

    memset(source_buffer, 0xFF, sizeof(source_buffer));
    InternalFlashProgrammer_Increment(&flash_snapshot.source_read_attempts);
    if (!active_source_read(
            flash_snapshot.programmed_length,
            source_buffer,
            source_length,
            active_source_context))
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_SOURCE_FAILURE
        );
        return;
    }
    InternalFlashProgrammer_Increment(
        &flash_snapshot.successful_source_reads
    );

    if (!InternalFlashProgrammer_SupplyIsSafe())
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY
        );
        return;
    }
    if (!InternalFlashProgrammer_Unlock())
    {
        (void)InternalFlashProgrammer_Lock();
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE
        );
        return;
    }

    bool programmed = true;
    for (size_t offset = 0U; offset < programmed_length; offset += 4U)
    {
        InternalFlashProgrammer_Increment(
            &flash_snapshot.program_word_attempts
        );
        if (!flash_port.program_word(
                target_address + (uint32_t)offset,
                InternalFlashProgrammer_ReadWord(&source_buffer[offset]),
                flash_port.context))
        {
            programmed = false;
            break;
        }
        InternalFlashProgrammer_Increment(&flash_snapshot.programmed_words);
    }
    const bool locked = InternalFlashProgrammer_Lock();
    if (!programmed)
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_PROGRAM_FAILURE
        );
        return;
    }
    if (!locked)
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE
        );
        return;
    }

    memset(verification_buffer, 0, sizeof(verification_buffer));
    InternalFlashProgrammer_Increment(&flash_snapshot.readback_attempts);
    if (!flash_port.read(
            target_address,
            verification_buffer,
            programmed_length,
            flash_port.context))
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_READBACK_FAILURE
        );
        return;
    }
    if (memcmp(source_buffer,
               verification_buffer,
               programmed_length) != 0)
    {
        InternalFlashProgrammer_Fail(
            INTERNAL_FLASH_PROGRAMMER_RESULT_VERIFY_MISMATCH
        );
        return;
    }

    flash_snapshot.programmed_length += (uint32_t)source_length;
    InternalFlashProgrammer_Add(
        &flash_snapshot.bytes_programmed,
        source_length
    );
    InternalFlashProgrammer_Increment(&flash_snapshot.verified_chunks);
    memset(source_buffer, 0, sizeof(source_buffer));
    memset(verification_buffer, 0, sizeof(verification_buffer));

    if (flash_snapshot.programmed_length == flash_snapshot.image_length)
    {
        flash_snapshot.state = INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE;
        flash_snapshot.last_result = INTERNAL_FLASH_PROGRAMMER_RESULT_SUCCESS;
        active_source_read = NULL;
        active_source_context = NULL;
    }
}

void InternalFlashProgrammer_Process(void)
{
    if (flash_snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_ERASING)
    {
        InternalFlashProgrammer_ProcessErase();
    }
    else if (flash_snapshot.state ==
             INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING)
    {
        InternalFlashProgrammer_ProcessProgram();
    }
}

bool InternalFlashProgrammer_GetSnapshot(
    InternalFlashProgrammerSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = flash_snapshot;
    return true;
}

const char *InternalFlashProgrammer_StateToString(
    InternalFlashProgrammerState state
)
{
    switch (state)
    {
        case INTERNAL_FLASH_PROGRAMMER_STATE_DISABLED:
            return "DISABLED";
        case INTERNAL_FLASH_PROGRAMMER_STATE_IDLE:
            return "IDLE";
        case INTERNAL_FLASH_PROGRAMMER_STATE_ERASING:
            return "ERASING";
        case INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING:
            return "PROGRAMMING";
        case INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE:
            return "COMPLETE";
        case INTERNAL_FLASH_PROGRAMMER_STATE_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

const char *InternalFlashProgrammer_ResultToString(
    InternalFlashProgrammerResult result
)
{
    switch (result)
    {
        case INTERNAL_FLASH_PROGRAMMER_RESULT_NONE:
            return "NONE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_READY:
            return "READY";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_IN_PROGRESS:
            return "IN_PROGRESS";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_SUCCESS:
            return "SUCCESS";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_ARGUMENT:
            return "INVALID_ARGUMENT";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_NOT_READY:
            return "NOT_READY";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_BUSY:
            return "BUSY";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY:
            return "UNSAFE_SUPPLY";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_SOURCE_FAILURE:
            return "SOURCE_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE:
            return "UNLOCK_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_ERASE_FAILURE:
            return "ERASE_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_PROGRAM_FAILURE:
            return "PROGRAM_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE:
            return "LOCK_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_READBACK_FAILURE:
            return "READBACK_FAILURE";
        case INTERNAL_FLASH_PROGRAMMER_RESULT_VERIFY_MISMATCH:
            return "VERIFY_MISMATCH";
        default:
            return "UNKNOWN";
    }
}
