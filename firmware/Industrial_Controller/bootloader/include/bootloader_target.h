/**
 * @file bootloader_target.h
 * @brief Binds the boot executor to STM32F446RE generated/HAL services.
 */

#ifndef BOOTLOADER_TARGET_H
#define BOOTLOADER_TARGET_H

#include "bootloader_executor.h"

#include <stdbool.h>

/** @brief Initializes storage, trust, Flash, and executor port bindings. */
bool BootloaderTarget_Init(BootloaderExecutorPort *port);

/** @brief Commands every bootloader-visible output to its safe level. */
void BootloaderTarget_ForceSafeOutputs(void);

#endif /* BOOTLOADER_TARGET_H */
