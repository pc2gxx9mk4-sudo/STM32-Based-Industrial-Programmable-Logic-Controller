/**
 * @file sha256.h
 * @brief Defines a bounded incremental FIPS 180-4 SHA-256 implementation.
 */

#ifndef SHA256_H
#define SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief SHA-256 digest size in bytes. */
#define SHA256_DIGEST_LENGTH 32U

/** @brief SHA-256 compression-block size in bytes. */
#define SHA256_BLOCK_LENGTH 64U

/** @brief Incremental SHA-256 state. */
typedef struct
{
    uint32_t state[8];
    uint64_t total_length;
    uint8_t buffer[SHA256_BLOCK_LENGTH];
    size_t buffer_length;
    bool initialized;
} Sha256Context;

/** @brief Initializes a SHA-256 context. */
bool Sha256_Init(Sha256Context *context);

/**
 * @brief Adds zero or more bytes to an initialized context.
 *
 * A null data pointer is accepted only when length is zero.
 */
bool Sha256_Update(
    Sha256Context *context,
    const uint8_t *data,
    size_t length
);

/** @brief Finalizes a digest and clears the context. */
bool Sha256_Final(
    Sha256Context *context,
    uint8_t digest[SHA256_DIGEST_LENGTH]
);

/** @brief Computes one complete SHA-256 digest. */
bool Sha256_Compute(
    const uint8_t *data,
    size_t length,
    uint8_t digest[SHA256_DIGEST_LENGTH]
);

#endif /* SHA256_H */
