/**
 * @file firmware_trust_store.h
 * @brief Exposes build-time public firmware-signing trust configuration.
 */

#ifndef FIRMWARE_TRUST_STORE_H
#define FIRMWARE_TRUST_STORE_H

#include "signed_image_verifier.h"

#include <stdbool.h>

/**
 * @brief Returns immutable public-key and product-target configuration.
 *
 * The checked-in prototype deliberately returns an empty key set. Production
 * provisioning shall add public keys only after release-process review.
 */
bool FirmwareTrustStore_GetConfiguration(
    SignedImageVerifierConfiguration *configuration
);

#endif /* FIRMWARE_TRUST_STORE_H */
