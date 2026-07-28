/**
 * @file firmware_version.h
 * @brief Defines the controller firmware semantic version.
 */

#ifndef FIRMWARE_VERSION_H
#define FIRMWARE_VERSION_H

#include <stdint.h>

/**
 * @brief Firmware semantic-version major component.
 *
 * A major-version change indicates an incompatible public behavior,
 * persistent-data format, or communication-interface change.
 */
#define FIRMWARE_VERSION_MAJOR  0U

/**
 * @brief Firmware semantic-version minor component.
 *
 * A minor-version change introduces backward-compatible functionality.
 */
#define FIRMWARE_VERSION_MINOR  1U

/**
 * @brief Firmware semantic-version patch component.
 *
 * A patch-version change contains backward-compatible corrections.
 */
#define FIRMWARE_VERSION_PATCH  0U

/**
 * @brief Numeric identifier for this controller product family.
 *
 * This identifier is intended for device discovery and compatibility
 * checks. It shall remain stable across firmware revisions belonging
 * to the same hardware and product family.
 */
#define FIRMWARE_PRODUCT_ID     0x0001U

/**
 * @brief Indicates that the firmware is still under active development.
 *
 * This value shall become zero only when the project has completed its
 * defined release qualification process.
 */
#define FIRMWARE_IS_PRERELEASE  1U

/**
 * @brief Monotonic product release counter used by anti-rollback policy.
 *
 * This value is independent of semantic version and CAN protocol version.
 * Every signed release accepted for production shall increase it.
 */
#define FIRMWARE_RELEASE_COUNTER 1UL

/*
 * CAN protocol version fields are one byte wide. These compile-time
 * checks prevent a firmware-version component from silently exceeding
 * the representable protocol range.
 */
_Static_assert(
    FIRMWARE_VERSION_MAJOR <= UINT8_MAX,
    "Firmware major version exceeds one byte"
);

_Static_assert(
    FIRMWARE_VERSION_MINOR <= UINT8_MAX,
    "Firmware minor version exceeds one byte"
);

_Static_assert(
    FIRMWARE_VERSION_PATCH <= UINT8_MAX,
    "Firmware patch version exceeds one byte"
);

_Static_assert(
    FIRMWARE_RELEASE_COUNTER != 0UL,
    "Firmware release counter zero is reserved"
);

#endif /* FIRMWARE_VERSION_H */
