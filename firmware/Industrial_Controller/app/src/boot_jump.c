/**
 * @file boot_jump.c
 * @brief Implements fail-closed application vector validation.
 */

#include "boot_jump.h"

#include "boot_image_identity.h"

#include <stdint.h>

_Static_assert(
    BOOT_APPLICATION_END_ADDRESS - BOOT_APPLICATION_BASE_ADDRESS ==
        BOOT_IMAGE_MAX_LENGTH_BYTES,
    "Application partition and identity limits differ"
);

bool BootJump_ValidateVectors(
    uint32_t initial_msp,
    uint32_t reset_handler,
    uint32_t image_length
)
{
    if ((image_length < BOOT_IMAGE_MIN_LENGTH_BYTES) ||
        (image_length > BOOT_IMAGE_MAX_LENGTH_BYTES) ||
        (initial_msp < BOOT_SRAM_BASE_ADDRESS) ||
        (initial_msp > BOOT_SRAM_END_ADDRESS) ||
        ((initial_msp & (BOOT_INITIAL_MSP_ALIGNMENT - 1U)) != 0U) ||
        ((reset_handler & 1U) == 0U))
    {
        return false;
    }

    const uint32_t reset_address = reset_handler & ~1UL;
    const uint32_t image_end = BOOT_APPLICATION_BASE_ADDRESS + image_length;
    return (image_end >= BOOT_APPLICATION_BASE_ADDRESS) &&
           (image_end <= BOOT_APPLICATION_END_ADDRESS) &&
           (reset_address >= BOOT_APPLICATION_BASE_ADDRESS) &&
           (reset_address < image_end);
}
