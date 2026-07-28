/**
 * @file bootloader_target.c
 * @brief STM32F446 storage, Flash, authentication, and jump adapters.
 */

#include "bootloader_target.h"

#include "boot_image_authenticator.h"
#include "boot_jump.h"
#include "boot_metadata_store.h"
#include "firmware_trust_store.h"
#include "fram_device.h"
#include "gpio.h"
#include "internal_flash_programmer.h"
#include "main.h"
#include "nor_flash_device.h"
#include "recovery_image_storage.h"
#include "spi.h"
#include "staged_image_storage.h"
#include "storage_spi_bus.h"

#include <string.h>

static BootloaderImageSource active_source;

void BootloaderTarget_ForceSafeOutputs(void)
{
#if INDUSTRIAL_CUSTOM_BOARD
    HAL_GPIO_WritePin(OUTPUT_DRIVER_NENBL_GPIO_Port,
                      OUTPUT_DRIVER_NENBL_Pin,
                      GPIO_PIN_SET);
    HAL_GPIO_WritePin(LOW_SIDE_OUTPUT_1_GPIO_Port,
                      LOW_SIDE_OUTPUT_1_Pin | LOW_SIDE_OUTPUT_2_Pin,
                      GPIO_PIN_RESET);
    HAL_GPIO_WritePin(STATUS_LED_GPIO_Port,
                      STATUS_LED_Pin,
                      GPIO_PIN_RESET);
    HAL_GPIO_WritePin(FAULT_LED_GPIO_Port,
                      FAULT_LED_Pin,
                      GPIO_PIN_RESET);
#else
    HAL_GPIO_WritePin(OUTPUT_ENABLE_GPIO_Port,
                      OUTPUT_ENABLE_Pin,
                      GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
#endif
    HAL_GPIO_WritePin(RS485_DE_RE_GPIO_Port,
                      RS485_DE_RE_Pin,
                      GPIO_PIN_RESET);
    HAL_GPIO_WritePin(FRAM_CS_GPIO_Port, FRAM_CS_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(NOR_CS_GPIO_Port, NOR_CS_Pin, GPIO_PIN_SET);
}

static bool BootloaderTarget_LoadMetadata(
    BootMetadata *metadata,
    void *context
)
{
    uint32_t generation;
    (void)context;
    return BootMetadataStore_Load(metadata, &generation) ==
        BOOT_METADATA_STORE_RESULT_LOADED;
}

static bool BootloaderTarget_StoreMetadata(
    const BootMetadata *metadata,
    void *context
)
{
    (void)context;
    return BootMetadataStore_Store(metadata) ==
        BOOT_METADATA_STORE_RESULT_STORED;
}

static bool BootloaderTarget_GetStagedManifest(
    StagedImageSlot slot,
    StagedImageManifest *manifest,
    uint32_t *generation,
    void *context
)
{
    StagedImageSlotInfo info;
    (void)context;
    if ((manifest == NULL) || (generation == NULL) ||
        !StagedImageStorage_GetSlot(slot, &info) || !info.manifest_valid)
    {
        return false;
    }
    *manifest = info.manifest;
    *generation = info.generation;
    return true;
}

static bool BootloaderTarget_GetRecoveryManifest(
    StagedImageManifest *manifest,
    uint32_t *generation,
    void *context
)
{
    (void)context;
    return RecoveryImageStorage_GetManifest(manifest, generation);
}

static bool BootloaderTarget_ReadSource(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
)
{
    (void)context;
    if ((data == NULL) || (length == 0U) ||
        (length > NOR_FLASH_DEVICE_PAGE_SIZE))
    {
        return false;
    }

    switch (active_source)
    {
        case BOOTLOADER_IMAGE_SOURCE_STAGING_A:
            return NorFlashDevice_Read(
                STAGED_IMAGE_DATA_OFFSET_BYTES + offset,
                data,
                length
            );
        case BOOTLOADER_IMAGE_SOURCE_STAGING_B:
            return NorFlashDevice_Read(
                STAGED_IMAGE_SLOT_SIZE_BYTES +
                STAGED_IMAGE_DATA_OFFSET_BYTES + offset,
                data,
                length
            );
        case BOOTLOADER_IMAGE_SOURCE_RECOVERY:
            return RecoveryImageStorage_Read(offset, data, length);
        case BOOTLOADER_IMAGE_SOURCE_INTERNAL:
            if ((offset >= BOOT_IMAGE_MAX_LENGTH_BYTES) ||
                (length > (size_t)(BOOT_IMAGE_MAX_LENGTH_BYTES - offset)))
            {
                return false;
            }
            memcpy(data,
                   (const void *)(uintptr_t)(
                       BOOT_APPLICATION_BASE_ADDRESS + offset),
                   length);
            return true;
        default:
            return false;
    }
}

static bool BootloaderTarget_StartAuthentication(
    BootloaderImageSource source,
    const StagedImageManifest *manifest,
    uint32_t generation,
    void *context
)
{
    const BootImageAuthenticatorSource reader =
    {
        .read = BootloaderTarget_ReadSource,
        .context = NULL
    };
    (void)context;
    active_source = source;
    return BootImageAuthenticator_Start(manifest, generation, &reader);
}

static void BootloaderTarget_ProcessAuthentication(void *context)
{
    (void)context;
    BootImageAuthenticator_Process();
}

static BootloaderOperationStatus BootloaderTarget_GetAuthenticationStatus(
    BootImageIdentity *identity,
    void *context
)
{
    BootImageAuthenticatorSnapshot snapshot;
    (void)context;
    if (!BootImageAuthenticator_GetSnapshot(&snapshot))
    {
        return BOOTLOADER_OPERATION_FAILED;
    }
    if ((snapshot.state == BOOT_IMAGE_AUTH_STATE_VERIFYING_SIGNATURE) ||
        (snapshot.state == BOOT_IMAGE_AUTH_STATE_HASHING))
    {
        return BOOTLOADER_OPERATION_BUSY;
    }
    if ((snapshot.state == BOOT_IMAGE_AUTH_STATE_AUTHENTIC) &&
        BootImageAuthenticator_GetIdentity(identity))
    {
        return BOOTLOADER_OPERATION_SUCCESS;
    }
    return BOOTLOADER_OPERATION_FAILED;
}

static bool BootloaderTarget_ReadInternal(
    uint32_t offset,
    uint8_t *data,
    size_t length,
    void *context
)
{
    (void)context;
    if ((data == NULL) || (offset >= BOOT_IMAGE_MAX_LENGTH_BYTES) ||
        (length > (size_t)(BOOT_IMAGE_MAX_LENGTH_BYTES - offset)))
    {
        return false;
    }
    memcpy(data,
           (const void *)(uintptr_t)(BOOT_APPLICATION_BASE_ADDRESS + offset),
           length);
    return true;
}

static bool BootloaderTarget_StartRecoveryCreate(
    const StagedImageManifest *manifest,
    uint32_t generation,
    void *context
)
{
    (void)context;
    return RecoveryImageStorage_StartCreate(
        manifest,
        generation,
        BootloaderTarget_ReadInternal,
        NULL,
        HAL_GetTick()
    );
}

static void BootloaderTarget_ProcessRecoveryCreate(
    uint32_t now_ms,
    void *context
)
{
    (void)context;
    RecoveryImageStorage_Process(now_ms);
}

static BootloaderOperationStatus BootloaderTarget_GetRecoveryCreateStatus(
    void *context
)
{
    RecoveryImageStorageSnapshot snapshot;
    (void)context;
    if (!RecoveryImageStorage_GetSnapshot(&snapshot))
    {
        return BOOTLOADER_OPERATION_FAILED;
    }
    if ((snapshot.state == RECOVERY_IMAGE_STATE_ERASING_MANIFEST) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_ERASING_IMAGE) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_COPYING_IMAGE) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_WRITING_BODY) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_VERIFYING_BODY) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_WRITING_COMMIT) ||
        (snapshot.state == RECOVERY_IMAGE_STATE_VERIFYING_COMMIT))
    {
        return BOOTLOADER_OPERATION_BUSY;
    }
    return (snapshot.state == RECOVERY_IMAGE_STATE_COMPLETE) ?
        BOOTLOADER_OPERATION_SUCCESS : BOOTLOADER_OPERATION_FAILED;
}

static bool BootloaderTarget_FlashUnlock(void *context)
{
    (void)context;
    return HAL_FLASH_Unlock() == HAL_OK;
}

static bool BootloaderTarget_FlashSupplySafe(void *context)
{
    (void)context;
    return __HAL_PWR_GET_FLAG(PWR_FLAG_PVDO) == RESET;
}

static bool BootloaderTarget_FlashErase(uint8_t sector, void *context)
{
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t sector_error = UINT32_MAX;
    (void)context;

    if ((sector < 4U) || (sector > 7U))
    {
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG(
        FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
        FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR
    );
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = sector;
    erase.NbSectors = 1U;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    return (HAL_FLASHEx_Erase(&erase, &sector_error) == HAL_OK) &&
           (sector_error == UINT32_MAX);
}

static bool BootloaderTarget_FlashProgramWord(
    uint32_t address,
    uint32_t value,
    void *context
)
{
    (void)context;
    if ((address < BOOT_APPLICATION_BASE_ADDRESS) ||
        (address > (BOOT_APPLICATION_END_ADDRESS - sizeof(uint32_t))) ||
        ((address & 3U) != 0U))
    {
        return false;
    }
    return HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address, value) == HAL_OK;
}

static bool BootloaderTarget_FlashRead(
    uint32_t address,
    uint8_t *data,
    size_t length,
    void *context
)
{
    (void)context;
    if ((data == NULL) || (length == 0U) ||
        (address < BOOT_APPLICATION_BASE_ADDRESS) ||
        (address >= BOOT_APPLICATION_END_ADDRESS) ||
        (length > (size_t)(BOOT_APPLICATION_END_ADDRESS - address)))
    {
        return false;
    }
    memcpy(data, (const void *)(uintptr_t)address, length);
    return true;
}

static bool BootloaderTarget_FlashLock(void *context)
{
    (void)context;
    return HAL_FLASH_Lock() == HAL_OK;
}

static bool BootloaderTarget_StartInternalProgram(
    BootloaderImageSource source,
    uint32_t image_length,
    void *context
)
{
    (void)context;
    active_source = source;
    return InternalFlashProgrammer_Start(
        image_length,
        BootloaderTarget_ReadSource,
        NULL
    );
}

static void BootloaderTarget_ProcessInternalProgram(void *context)
{
    (void)context;
    InternalFlashProgrammer_Process();
}

static BootloaderOperationStatus BootloaderTarget_GetInternalProgramStatus(
    void *context
)
{
    InternalFlashProgrammerSnapshot snapshot;
    (void)context;
    if (!InternalFlashProgrammer_GetSnapshot(&snapshot))
    {
        return BOOTLOADER_OPERATION_FAILED;
    }
    if ((snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_ERASING) ||
        (snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_PROGRAMMING))
    {
        return BOOTLOADER_OPERATION_BUSY;
    }
    return (snapshot.state == INTERNAL_FLASH_PROGRAMMER_STATE_COMPLETE) ?
        BOOTLOADER_OPERATION_SUCCESS : BOOTLOADER_OPERATION_FAILED;
}

static bool BootloaderTarget_ReadVectors(
    uint32_t *initial_msp,
    uint32_t *reset_handler,
    void *context
)
{
    (void)context;
    if ((initial_msp == NULL) || (reset_handler == NULL))
    {
        return false;
    }
    const volatile uint32_t *vectors =
        (const volatile uint32_t *)(uintptr_t)BOOT_APPLICATION_BASE_ADDRESS;
    *initial_msp = vectors[0];
    *reset_handler = vectors[1];
    return true;
}

typedef void (*BootloaderApplicationEntry)(void);

static bool BootloaderTarget_RequestJump(
    uint32_t initial_msp,
    uint32_t reset_handler,
    void *context
)
{
    (void)context;
    if (!BootJump_ValidateVectors(
            initial_msp,
            reset_handler,
            BOOT_IMAGE_MAX_LENGTH_BYTES))
    {
        return false;
    }

    BootloaderTarget_ForceSafeOutputs();

    PWR_PVDTypeDef pvd_configuration = {0};
    pvd_configuration.PVDLevel = PWR_PVDLEVEL_7;
    pvd_configuration.Mode = PWR_PVD_MODE_NORMAL;
    HAL_PWR_ConfigPVD(&pvd_configuration);
    HAL_PWR_EnablePVD();
    (void)HAL_SPI_DeInit(&hspi2);
    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;
    (void)HAL_DeInit();

    for (uint32_t bank = 0U; bank < 8U; bank++)
    {
        NVIC->ICER[bank] = UINT32_MAX;
        NVIC->ICPR[bank] = UINT32_MAX;
    }

    SCB->VTOR = BOOT_APPLICATION_BASE_ADDRESS;
    __DSB();
    __ISB();
    __set_MSP(initial_msp);
    ((BootloaderApplicationEntry)(uintptr_t)reset_handler)();
    return false;
}

bool BootloaderTarget_Init(BootloaderExecutorPort *port)
{
    FramDeviceBus fram_bus;
    NorFlashDeviceBus nor_bus;
    SignedImageVerifierConfiguration trust_configuration;
    InternalFlashProgrammerPort flash_programmer_port;

    if (port == NULL)
    {
        return false;
    }
    memset(port, 0, sizeof(*port));
    BootloaderTarget_ForceSafeOutputs();

    const bool bus_ready = StorageSpiBus_Init();
    const bool buses_bound =
        StorageSpiBus_GetFramBus(&fram_bus) &&
        StorageSpiBus_GetNorBus(&nor_bus);
    const bool fram_ready =
        bus_ready && buses_bound && FramDevice_Init(&fram_bus);
    const bool nor_ready =
        bus_ready && buses_bound && NorFlashDevice_Init(&nor_bus);

    (void)StagedImageStorage_Init();
    (void)RecoveryImageStorage_Init();
    (void)BootMetadataStore_Init();

    if (!FirmwareTrustStore_GetConfiguration(&trust_configuration))
    {
        return false;
    }
    (void)BootImageAuthenticator_Init(&trust_configuration);

    memset(&flash_programmer_port, 0, sizeof(flash_programmer_port));
    flash_programmer_port.supply_safe = BootloaderTarget_FlashSupplySafe;
    flash_programmer_port.unlock = BootloaderTarget_FlashUnlock;
    flash_programmer_port.erase_sector = BootloaderTarget_FlashErase;
    flash_programmer_port.program_word = BootloaderTarget_FlashProgramWord;
    flash_programmer_port.read = BootloaderTarget_FlashRead;
    flash_programmer_port.lock = BootloaderTarget_FlashLock;
    if (!InternalFlashProgrammer_Init(&flash_programmer_port))
    {
        return false;
    }

    port->load_metadata = BootloaderTarget_LoadMetadata;
    port->store_metadata = BootloaderTarget_StoreMetadata;
    port->get_staged_manifest = BootloaderTarget_GetStagedManifest;
    port->get_recovery_manifest = BootloaderTarget_GetRecoveryManifest;
    port->start_authentication = BootloaderTarget_StartAuthentication;
    port->process_authentication = BootloaderTarget_ProcessAuthentication;
    port->get_authentication_status =
        BootloaderTarget_GetAuthenticationStatus;
    port->start_recovery_create = BootloaderTarget_StartRecoveryCreate;
    port->process_recovery_create = BootloaderTarget_ProcessRecoveryCreate;
    port->get_recovery_create_status =
        BootloaderTarget_GetRecoveryCreateStatus;
    port->start_internal_program = BootloaderTarget_StartInternalProgram;
    port->process_internal_program = BootloaderTarget_ProcessInternalProgram;
    port->get_internal_program_status =
        BootloaderTarget_GetInternalProgramStatus;
    port->read_application_vectors = BootloaderTarget_ReadVectors;
    port->request_jump = BootloaderTarget_RequestJump;

    (void)fram_ready;
    (void)nor_ready;
    return true;
}
