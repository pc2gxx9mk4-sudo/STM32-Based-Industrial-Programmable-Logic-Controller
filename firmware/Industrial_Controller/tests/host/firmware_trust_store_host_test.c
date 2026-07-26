/**
 * @file firmware_trust_store_host_test.c
 * @brief Verifies the checked-in fail-closed release trust configuration.
 */

#include "firmware_trust_store.h"
#include "firmware_version.h"

#include <stdio.h>

static unsigned int assertion_count;

#define CHECK(condition)                                                     \
    do                                                                       \
    {                                                                        \
        assertion_count++;                                                   \
        if (!(condition))                                                    \
        {                                                                    \
            (void)fprintf(                                                   \
                stderr,                                                      \
                "FAIL:%s:%d: %s\n",                                        \
                __FILE__,                                                    \
                __LINE__,                                                    \
                #condition                                                   \
            );                                                               \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(void)
{
    SignedImageVerifierConfiguration configuration = {
        .trusted_keys = (const SignedImageTrustedKey *)1,
        .trusted_key_count = 99U,
        .expected_target_id = 0U
    };

    CHECK(!FirmwareTrustStore_GetConfiguration(NULL));
    CHECK(FirmwareTrustStore_GetConfiguration(&configuration));
    CHECK(configuration.trusted_keys == NULL);
    CHECK(configuration.trusted_key_count == 0U);
    CHECK(configuration.expected_target_id == FIRMWARE_PRODUCT_ID);

    (void)printf(
        "PASS: firmware trust store default (%u assertions)\n",
        assertion_count
    );
    return 0;
}
