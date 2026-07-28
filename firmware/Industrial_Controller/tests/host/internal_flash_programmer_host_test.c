/**
 * @file internal_flash_programmer_host_test.c
 * @brief Fault-injects the application Flash programmer and vector gate.
 */

#include "internal_flash_programmer.h"

#include "boot_image_identity.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t fake_flash[BOOT_IMAGE_MAX_LENGTH_BYTES];
static uint32_t image_length;
static uint32_t assertion_count;
static uint32_t supply_calls;
static uint32_t unlock_calls;
static uint32_t lock_calls;
static uint32_t erase_calls;
static uint32_t program_calls;
static uint32_t read_calls;
static uint32_t source_calls;
static uint32_t fail_supply_call;
static uint32_t fail_unlock_call;
static uint32_t fail_lock_call;
static uint32_t fail_erase_call;
static uint32_t fail_program_call;
static uint32_t fail_read_call;
static uint32_t fail_source_call;
static uint32_t corrupt_read_call;
static uint8_t erased_sectors[INTERNAL_FLASH_PROGRAMMER_SECTOR_COUNT];

#define EXPECT(condition)                                                    \
    do                                                                       \
    {                                                                        \
        assertion_count++;                                                   \
        if (!(condition))                                                    \
        {                                                                    \
            (void)fprintf(stderr,                                            \
                          "FAIL %s:%d: %s\n",                              \
                          __FILE__,                                          \
                          __LINE__,                                          \
                          #condition);                                       \
            return false;                                                    \
        }                                                                    \
    } while (0)

static uint8_t Pattern(uint32_t offset)
{
    return (uint8_t)((offset * 29U + 0x53U) & 0xFFU);
}

static void ResetFake(uint32_t length)
{
    memset(fake_flash, 0x00, sizeof(fake_flash));
    image_length = length;
    supply_calls = 0U;
    unlock_calls = 0U;
    lock_calls = 0U;
    erase_calls = 0U;
    program_calls = 0U;
    read_calls = 0U;
    source_calls = 0U;
    fail_supply_call = 0U;
    fail_unlock_call = 0U;
    fail_lock_call = 0U;
    fail_erase_call = 0U;
    fail_program_call = 0U;
    fail_read_call = 0U;
    fail_source_call = 0U;
    corrupt_read_call = 0U;
    memset(erased_sectors, 0, sizeof(erased_sectors));
}

static bool SupplySafe(void *context)
{
    (void)context;
    supply_calls++;
    return supply_calls != fail_supply_call;
}

static bool Unlock(void *context)
{
    (void)context;
    unlock_calls++;
    return unlock_calls != fail_unlock_call;
}

static bool Lock(void *context)
{
    (void)context;
    lock_calls++;
    return lock_calls != fail_lock_call;
}

static bool SectorRange(uint8_t sector, uint32_t *offset, uint32_t *length)
{
    if ((offset == NULL) || (length == NULL) ||
        (sector < 4U) || (sector > 7U))
    {
        return false;
    }
    static const uint32_t offsets[] =
    {
        0U,
        0x00010000UL,
        0x00030000UL,
        0x00050000UL
    };
    static const uint32_t lengths[] =
    {
        0x00010000UL,
        0x00020000UL,
        0x00020000UL,
        0x00020000UL
    };
    *offset = offsets[sector - 4U];
    *length = lengths[sector - 4U];
    return true;
}

static bool EraseSector(uint8_t sector, void *context)
{
    uint32_t offset;
    uint32_t length;
    (void)context;
    erase_calls++;
    if ((erase_calls == fail_erase_call) ||
        !SectorRange(sector, &offset, &length))
    {
        return false;
    }
    erased_sectors[erase_calls - 1U] = sector;
    memset(&fake_flash[offset], 0xFF, length);
    return true;
}

static bool ProgramWord(uint32_t address, uint32_t value, void *context)
{
    (void)context;
    program_calls++;
    if ((program_calls == fail_program_call) ||
        (address < BOOT_APPLICATION_BASE_ADDRESS) ||
        (address > BOOT_APPLICATION_END_ADDRESS - 4U) ||
        ((address & 3U) != 0U))
    {
        return false;
    }
    const uint32_t offset = address - BOOT_APPLICATION_BASE_ADDRESS;
    fake_flash[offset] = (uint8_t)value;
    fake_flash[offset + 1U] = (uint8_t)(value >> 8U);
    fake_flash[offset + 2U] = (uint8_t)(value >> 16U);
    fake_flash[offset + 3U] = (uint8_t)(value >> 24U);
    return true;
}

static bool ReadFlash(
    uint32_t address,
    uint8_t *data,
    size_t length,
    void *context
)
{
    (void)context;
    read_calls++;
    if ((read_calls == fail_read_call) || (data == NULL) ||
        (address < BOOT_APPLICATION_BASE_ADDRESS) ||
        (address >= BOOT_APPLICATION_END_ADDRESS) ||
        (length > (size_t)(BOOT_APPLICATION_END_ADDRESS - address)))
    {
        return false;
    }
    memcpy(data,
           &fake_flash[address - BOOT_APPLICATION_BASE_ADDRESS],
           length);
    if ((read_calls == corrupt_read_call) && (length != 0U))
    {
        data[0] ^= 1U;
    }
    return true;
}

static bool ReadSource(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
)
{
    (void)context;
    source_calls++;
    if ((source_calls == fail_source_call) || (data == NULL) ||
        (offset > image_length) || (length > (size_t)(image_length - offset)))
    {
        return false;
    }
    for (size_t index = 0U; index < length; index++)
    {
        data[index] = Pattern(offset + (uint32_t)index);
    }
    return true;
}

static InternalFlashProgrammerPort Port(void)
{
    const InternalFlashProgrammerPort port =
    {
        .supply_safe = SupplySafe,
        .unlock = Unlock,
        .erase_sector = EraseSector,
        .program_word = ProgramWord,
        .read = ReadFlash,
        .lock = Lock,
        .context = NULL
    };
    return port;
}

static InternalFlashProgrammerSnapshot Snapshot(void)
{
    InternalFlashProgrammerSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    if (!InternalFlashProgrammer_GetSnapshot(&snapshot))
    {
        (void)fprintf(stderr, "Snapshot failed\n");
    }
    return snapshot;
}

static InternalFlashProgrammerSnapshot Run(uint32_t limit)
{
    InternalFlashProgrammerSnapshot snapshot = Snapshot();
    for (uint32_t iteration = 0U;
         (iteration < limit) &&
         ((snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_ERASING) ||
          (snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING));
         iteration++)
    {
        InternalFlashProgrammer_Process();
        snapshot = Snapshot();
    }
    return snapshot;
}

static bool VerifyProgrammedImage(uint32_t length)
{
    for (uint32_t offset = 0U; offset < length; offset++)
    {
        if (fake_flash[offset] != Pattern(offset))
        {
            return false;
        }
    }
    const uint32_t padded_length = (length + 3U) & ~3UL;
    for (uint32_t offset = length; offset < padded_length; offset++)
    {
        if (fake_flash[offset] != 0xFFU)
        {
            return false;
        }
    }
    return true;
}

static bool TestConfigurationAndArguments(void)
{
    InternalFlashProgrammerPort port = Port();
    port.supply_safe = NULL;
    EXPECT(!InternalFlashProgrammer_Init(&port));
    EXPECT(Snapshot().last_result ==
           INTERNAL_FLASH_PROGRAMMER_RESULT_INVALID_CONFIGURATION);

    port = Port();
    EXPECT(InternalFlashProgrammer_Init(&port));
    EXPECT(!InternalFlashProgrammer_Start(7U, ReadSource, NULL));
    EXPECT(!InternalFlashProgrammer_Start(
        BOOT_IMAGE_MAX_LENGTH_BYTES + 1U,
        ReadSource,
        NULL));
    EXPECT(!InternalFlashProgrammer_Start(8U, NULL, NULL));
    EXPECT(Snapshot().invalid_requests == 3U);
    return true;
}

static bool TestMinimumUnalignedAndMaximum(void)
{
    const InternalFlashProgrammerPort port = Port();
    const uint32_t lengths[] =
    {
        BOOT_IMAGE_MIN_LENGTH_BYTES,
        BOOT_IMAGE_MIN_LENGTH_BYTES + 1U,
        BOOT_IMAGE_MAX_LENGTH_BYTES
    };

    for (size_t test = 0U; test < sizeof(lengths) / sizeof(lengths[0]); test++)
    {
        ResetFake(lengths[test]);
        EXPECT(InternalFlashProgrammer_Init(&port));
        EXPECT(InternalFlashProgrammer_Start(lengths[test], ReadSource, NULL));
        EXPECT(!InternalFlashProgrammer_Start(lengths[test], ReadSource, NULL));
        const InternalFlashProgrammerSnapshot snapshot = Run(2000U);
        EXPECT(snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE);
        EXPECT(snapshot.last_result == INTERNAL_FLASH_PROGRAMMER_RESULT_SUCCESS);
        EXPECT(snapshot.erased_sectors == 4U);
        EXPECT(erased_sectors[0] == 4U);
        EXPECT(erased_sectors[1] == 5U);
        EXPECT(erased_sectors[2] == 6U);
        EXPECT(erased_sectors[3] == 7U);
        EXPECT(snapshot.bytes_programmed == lengths[test]);
        EXPECT(snapshot.programmed_length == lengths[test]);
        EXPECT(snapshot.supply_checks == 4U +
               ((lengths[test] + 255U) / 256U));
        EXPECT(VerifyProgrammedImage(lengths[test]));
    }
    return true;
}

static bool RunExpectedFailure(
    InternalFlashProgrammerResult expected,
    uint32_t limit
)
{
    const InternalFlashProgrammerSnapshot snapshot = Run(limit);
    EXPECT(snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_FAILED);
    EXPECT(snapshot.last_result == expected);
    EXPECT(snapshot.failures == 1U);
    return true;
}

static bool TestEveryPortFailure(void)
{
    const InternalFlashProgrammerPort port = Port();

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_supply_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY,
        1U));
    EXPECT(unlock_calls == 0U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_unlock_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE,
        1U));
    EXPECT(lock_calls == 1U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_erase_call = 2U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_ERASE_FAILURE,
        2U));
    EXPECT(lock_calls == 2U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_lock_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE,
        1U));

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_source_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_SOURCE_FAILURE,
        5U));
    EXPECT(unlock_calls == 4U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_supply_call = 5U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_UNSAFE_SUPPLY,
        5U));
    EXPECT(program_calls == 0U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_unlock_call = 5U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_UNLOCK_FAILURE,
        5U));
    EXPECT(lock_calls == 5U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_program_call = 2U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_PROGRAM_FAILURE,
        5U));
    EXPECT(lock_calls == 5U);

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_lock_call = 5U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_LOCK_FAILURE,
        5U));

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    fail_read_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_READBACK_FAILURE,
        5U));

    ResetFake(300U);
    EXPECT(InternalFlashProgrammer_Init(&port));
    corrupt_read_call = 1U;
    EXPECT(InternalFlashProgrammer_Start(image_length, ReadSource, NULL));
    EXPECT(RunExpectedFailure(
        INTERNAL_FLASH_PROGRAMMER_RESULT_VERIFY_MISMATCH,
        5U));
    return true;
}

static bool TestVectorBoundaries(void)
{
    EXPECT(BootJump_ValidateVectors(
        BOOT_SRAM_BASE_ADDRESS,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        (BOOT_APPLICATION_END_ADDRESS - 2U) | 1U,
        BOOT_IMAGE_MAX_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_BASE_ADDRESS - 8U,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS + 8U,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_BASE_ADDRESS + 4U,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        BOOT_APPLICATION_BASE_ADDRESS,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        (BOOT_APPLICATION_BASE_ADDRESS - 2U) | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        (BOOT_APPLICATION_BASE_ADDRESS + 8U) | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MIN_LENGTH_BYTES - 1U));
    EXPECT(!BootJump_ValidateVectors(
        BOOT_SRAM_END_ADDRESS,
        BOOT_APPLICATION_BASE_ADDRESS | 1U,
        BOOT_IMAGE_MAX_LENGTH_BYTES + 1U));
    return true;
}

int main(void)
{
    if (!TestConfigurationAndArguments() ||
        !TestMinimumUnalignedAndMaximum() ||
        !TestEveryPortFailure() ||
        !TestVectorBoundaries())
    {
        return 1;
    }
    (void)printf("PASS internal_flash_programmer assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
