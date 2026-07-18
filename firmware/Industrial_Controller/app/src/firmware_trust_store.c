/**
 * @file firmware_trust_store.c
 * @brief Provides fail-closed default firmware-signing trust configuration.
 */

#include "firmware_trust_store.h"

#include "firmware_version.h"

#include <stddef.h>

bool FirmwareTrustStore_GetConfiguration(
    SignedImageVerifierConfiguration *configuration
)
{
    if (configuration == NULL)
    {
        return false;
    }

    configuration->trusted_keys = NULL;
    configuration->trusted_key_count = 0U;
    configuration->expected_target_id = FIRMWARE_PRODUCT_ID;
    return true;
}
