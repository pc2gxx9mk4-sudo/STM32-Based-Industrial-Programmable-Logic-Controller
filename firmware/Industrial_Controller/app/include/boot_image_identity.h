/**
 * @file boot_image_identity.h
 * @brief Defines the exact product image identity used by boot policy.
 */

#ifndef BOOT_IMAGE_IDENTITY_H
#define BOOT_IMAGE_IDENTITY_H

#include <stdint.h>

/** @brief SHA-256 digest length used by boot image identities. */
#define BOOT_IMAGE_SHA256_LENGTH 32U

/** @brief Smallest structurally possible Cortex-M application image. */
#define BOOT_IMAGE_MIN_LENGTH_BYTES 8U

/** @brief Planned single-application partition capacity on STM32F446RE. */
#define BOOT_IMAGE_MAX_LENGTH_BYTES 0x00070000UL

/** @brief Complete identity authenticated by a signed image descriptor. */
typedef struct
{
    uint32_t product_id;
    uint32_t release_counter;
    uint32_t image_length;
    uint32_t image_crc32;
    uint8_t image_sha256[BOOT_IMAGE_SHA256_LENGTH];
} BootImageIdentity;

_Static_assert(
    BOOT_IMAGE_MAX_LENGTH_BYTES == 458752UL,
    "Boot application partition size changed"
);

#endif /* BOOT_IMAGE_IDENTITY_H */
