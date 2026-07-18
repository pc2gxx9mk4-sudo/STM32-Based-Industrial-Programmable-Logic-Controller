/**
 * @file boot_jump.h
 * @brief Defines pure Cortex-M4 application vector validation.
 */

#ifndef BOOT_JUMP_H
#define BOOT_JUMP_H

#include <stdbool.h>
#include <stdint.h>

/** @brief First byte of the production application partition. */
#define BOOT_APPLICATION_BASE_ADDRESS 0x08010000UL

/** @brief Exclusive end of the production application partition. */
#define BOOT_APPLICATION_END_ADDRESS 0x08080000UL

/** @brief First byte of STM32F446RE SRAM. */
#define BOOT_SRAM_BASE_ADDRESS 0x20000000UL

/** @brief Exclusive/top stack boundary of STM32F446RE 128 KiB SRAM. */
#define BOOT_SRAM_END_ADDRESS 0x20020000UL

/** @brief Required initial stack alignment. */
#define BOOT_INITIAL_MSP_ALIGNMENT 8U

/** @brief Validates initial MSP and reset handler for an authenticated image. */
bool BootJump_ValidateVectors(
    uint32_t initial_msp,
    uint32_t reset_handler,
    uint32_t image_length
);

#endif /* BOOT_JUMP_H */
