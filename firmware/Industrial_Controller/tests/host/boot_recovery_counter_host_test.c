/**
 * @file boot_recovery_counter_host_test.c
 * @brief Proves diagnostic saturation for every boot/recovery component.
 */

#include "application_trial_monitor.h"
#include "boot_image_authenticator.h"
#include "bootloader_executor.h"
#include "internal_flash_programmer.h"
#include "nor_flash_device.h"
#include "recovery_image_storage.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t assertion_count;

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
            return 1;                                                        \
        }                                                                    \
    } while (0)

bool NorFlashDevice_GetSnapshot(NorFlashDeviceSnapshot *snapshot)
{
    if (snapshot == NULL)
    {
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    return true;
}

bool NorFlashDevice_Read(uint32_t address, uint8_t *data, size_t length)
{
    (void)address;
    (void)data;
    (void)length;
    return false;
}

bool NorFlashDevice_StartPageProgram(
    uint32_t address,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    (void)address;
    (void)data;
    (void)length;
    (void)now_ms;
    return false;
}

bool NorFlashDevice_StartSectorErase(uint32_t address, uint32_t now_ms)
{
    (void)address;
    (void)now_ms;
    return false;
}

void NorFlashDevice_Process(uint32_t now_ms)
{
    (void)now_ms;
}

bool NorFlashDevice_IsBusy(void)
{
    return false;
}

static bool StoreMetadata(const BootMetadata *metadata, void *context)
{
    (void)metadata;
    (void)context;
    return false;
}

int main(void)
{
    SignedImageVerifierConfiguration auth_configuration =
    {
        .trusted_keys = NULL,
        .trusted_key_count = 0U,
        .expected_target_id = 1U
    };
    for (uint32_t index = 0U; index < 8U; index++)
    {
        EXPECT(BootImageAuthenticator_Init(&auth_configuration));
    }
    for (uint32_t index = 0U; index < 8U; index++)
    {
        (void)BootImageAuthenticator_Start(NULL, 0U, NULL);
    }
    BootImageAuthenticatorSnapshot auth_snapshot;
    EXPECT(BootImageAuthenticator_GetSnapshot(&auth_snapshot));
    EXPECT(auth_snapshot.initialization_attempts == 2U);
    EXPECT(auth_snapshot.start_requests == 2U);

    for (uint32_t index = 0U; index < 8U; index++)
    {
        (void)InternalFlashProgrammer_Init(NULL);
    }
    for (uint32_t index = 0U; index < 8U; index++)
    {
        (void)InternalFlashProgrammer_Start(0U, NULL, NULL);
    }
    InternalFlashProgrammerSnapshot flash_snapshot;
    EXPECT(InternalFlashProgrammer_GetSnapshot(&flash_snapshot));
    EXPECT(flash_snapshot.initialization_attempts == 2U);
    EXPECT(flash_snapshot.start_requests == 2U);

    for (uint32_t index = 0U; index < 8U; index++)
    {
        (void)RecoveryImageStorage_Init();
    }
    for (uint32_t index = 0U; index < 8U; index++)
    {
        (void)RecoveryImageStorage_StartCreate(
            NULL,
            0U,
            NULL,
            NULL,
            index
        );
    }
    RecoveryImageStorageSnapshot recovery_snapshot;
    EXPECT(RecoveryImageStorage_GetSnapshot(&recovery_snapshot));
    EXPECT(recovery_snapshot.initialization_attempts == 2U);
    EXPECT(recovery_snapshot.creation_requests == 2U);

    const ApplicationTrialMonitorConfiguration trial_configuration =
    {
        .product_id = 1U,
        .release_counter = 1U,
        .store = StoreMetadata,
        .context = NULL
    };
    EXPECT(ApplicationTrialMonitor_Init(&trial_configuration, NULL));
    for (uint32_t index = 0U; index < 8U; index++)
    {
        ApplicationTrialMonitor_Process(index, NULL);
    }
    ApplicationTrialMonitorSnapshot trial_snapshot;
    EXPECT(ApplicationTrialMonitor_GetSnapshot(&trial_snapshot));
    EXPECT(trial_snapshot.process_calls == 2U);

    EXPECT(!BootloaderExecutor_Init(NULL));
    for (uint32_t index = 0U; index < 8U; index++)
    {
        BootloaderExecutor_Process(index);
    }
    BootloaderExecutorSnapshot executor_snapshot;
    EXPECT(BootloaderExecutor_GetSnapshot(&executor_snapshot));
    EXPECT(executor_snapshot.process_calls == 2U);

    (void)printf("PASS boot_recovery_counter assertions=%lu\n",
                 (unsigned long)assertion_count);
    return 0;
}
