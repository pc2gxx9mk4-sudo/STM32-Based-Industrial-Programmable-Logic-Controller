/**
 * @file firmware_trust_store.c
 * @brief Provides fail-closed default firmware-signing trust configuration.
 */

#include "firmware_trust_store.h"

#include "firmware_trust_store_config.h"
#include "firmware_version.h"

#include <stddef.h>

_Static_assert(
    FIRMWARE_TRUST_CONFIG_TARGET_ID != 0U,
    "Firmware trust target ID zero is invalid"
);
_Static_assert(
    FIRMWARE_TRUST_CONFIG_KEY_COUNT <= SIGNED_IMAGE_MAX_TRUSTED_KEYS,
    "Firmware trust key count exceeds verifier capacity"
);

#if FIRMWARE_TRUST_CONFIG_KEY_COUNT > 0U
static const SignedImageTrustedKey firmware_trusted_keys
    [FIRMWARE_TRUST_CONFIG_KEY_COUNT] =
    FIRMWARE_TRUST_CONFIG_KEY_INITIALIZERS;
#endif

bool FirmwareTrustStore_GetConfiguration(
    SignedImageVerifierConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }

#if FIRMWARE_TRUST_CONFIG_KEY_COUNT > 0U
    configuration->trusted_keys = firmware_trusted_keys;
#else
    configuration->trusted_keys = NULL;
#endif
    configuration->trusted_key_count = FIRMWARE_TRUST_CONFIG_KEY_COUNT;
    configuration->expected_target_id = FIRMWARE_TRUST_CONFIG_TARGET_ID;
    return true;
}
