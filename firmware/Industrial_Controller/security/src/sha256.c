/**
 * @file sha256.c
 * @brief Implements SHA-256 as specified by NIST FIPS 180-4.
 */

#include "sha256.h"

#include <limits.h>
#include <string.h>

static const uint32_t round_constants[64] =
{
    0x428A2F98UL, 0x71374491UL, 0xB5C0FBCFUL, 0xE9B5DBA5UL,
    0x3956C25BUL, 0x59F111F1UL, 0x923F82A4UL, 0xAB1C5ED5UL,
    0xD807AA98UL, 0x12835B01UL, 0x243185BEUL, 0x550C7DC3UL,
    0x72BE5D74UL, 0x80DEB1FEUL, 0x9BDC06A7UL, 0xC19BF174UL,
    0xE49B69C1UL, 0xEFBE4786UL, 0x0FC19DC6UL, 0x240CA1CCUL,
    0x2DE92C6FUL, 0x4A7484AAUL, 0x5CB0A9DCUL, 0x76F988DAUL,
    0x983E5152UL, 0xA831C66DUL, 0xB00327C8UL, 0xBF597FC7UL,
    0xC6E00BF3UL, 0xD5A79147UL, 0x06CA6351UL, 0x14292967UL,
    0x27B70A85UL, 0x2E1B2138UL, 0x4D2C6DFCUL, 0x53380D13UL,
    0x650A7354UL, 0x766A0ABBUL, 0x81C2C92EUL, 0x92722C85UL,
    0xA2BFE8A1UL, 0xA81A664BUL, 0xC24B8B70UL, 0xC76C51A3UL,
    0xD192E819UL, 0xD6990624UL, 0xF40E3585UL, 0x106AA070UL,
    0x19A4C116UL, 0x1E376C08UL, 0x2748774CUL, 0x34B0BCB5UL,
    0x391C0CB3UL, 0x4ED8AA4AUL, 0x5B9CCA4FUL, 0x682E6FF3UL,
    0x748F82EEUL, 0x78A5636FUL, 0x84C87814UL, 0x8CC70208UL,
    0x90BEFFFAUL, 0xA4506CEBUL, 0xBEF9A3F7UL, 0xC67178F2UL
};

_Static_assert(
    SHA256_DIGEST_LENGTH == 32U,
    "SHA-256 digest length changed unexpectedly"
);
_Static_assert(
    SHA256_BLOCK_LENGTH == 64U,
    "SHA-256 block length changed unexpectedly"
);

static uint32_t Sha256_RotateRight(uint32_t value, uint8_t count)
{
    return (value >> count) | (value << (32U - count));
}
static uint32_t Sha256_ReadBigEndian(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) |
           ((uint32_t)data[1] << 16U) |
           ((uint32_t)data[2] << 8U) |
           (uint32_t)data[3];
}

static void Sha256_WriteBigEndian(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24U);
    data[1] = (uint8_t)(value >> 16U);
    data[2] = (uint8_t)(value >> 8U);
    data[3] = (uint8_t)value;
}

static void Sha256_ProcessBlock(
    Sha256Context *context,
    const uint8_t block[SHA256_BLOCK_LENGTH]
)
{
    uint32_t schedule[64];

    for (size_t index = 0U; index < 16U; index++)
    {
        schedule[index] = Sha256_ReadBigEndian(&block[index * 4U]);
    }

    for (size_t index = 16U; index < 64U; index++)
    {
        const uint32_t prior_15 = schedule[index - 15U];
        const uint32_t prior_2 = schedule[index - 2U];
        const uint32_t sigma_0 =
            Sha256_RotateRight(prior_15, 7U) ^
            Sha256_RotateRight(prior_15, 18U) ^
            (prior_15 >> 3U);
        const uint32_t sigma_1 =
            Sha256_RotateRight(prior_2, 17U) ^
            Sha256_RotateRight(prior_2, 19U) ^
            (prior_2 >> 10U);
        schedule[index] =
            schedule[index - 16U] + sigma_0 +
            schedule[index - 7U] + sigma_1;
    }

    uint32_t a = context->state[0];
    uint32_t b = context->state[1];
    uint32_t c = context->state[2];
    uint32_t d = context->state[3];
    uint32_t e = context->state[4];
    uint32_t f = context->state[5];
    uint32_t g = context->state[6];
    uint32_t h = context->state[7];

    for (size_t index = 0U; index < 64U; index++)
    {
        const uint32_t sum_1 =
            Sha256_RotateRight(e, 6U) ^
            Sha256_RotateRight(e, 11U) ^
            Sha256_RotateRight(e, 25U);
        const uint32_t choice = (e & f) ^ ((~e) & g);
        const uint32_t temporary_1 =
            h + sum_1 + choice + round_constants[index] + schedule[index];
        const uint32_t sum_0 =
            Sha256_RotateRight(a, 2U) ^
            Sha256_RotateRight(a, 13U) ^
            Sha256_RotateRight(a, 22U);
        const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temporary_2 = sum_0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + temporary_1;
        d = c;
        c = b;
        b = a;
        a = temporary_1 + temporary_2;
    }

    context->state[0] += a;
    context->state[1] += b;
    context->state[2] += c;
    context->state[3] += d;
    context->state[4] += e;
    context->state[5] += f;
    context->state[6] += g;
    context->state[7] += h;

    memset(schedule, 0, sizeof(schedule));
}

bool Sha256_Init(Sha256Context *context)
{
    if (context == NULL)
    {
        return false;
    }

    memset(context, 0, sizeof(*context));
    context->state[0] = 0x6A09E667UL;
    context->state[1] = 0xBB67AE85UL;
    context->state[2] = 0x3C6EF372UL;
    context->state[3] = 0xA54FF53AUL;
    context->state[4] = 0x510E527FUL;
    context->state[5] = 0x9B05688CUL;
    context->state[6] = 0x1F83D9ABUL;
    context->state[7] = 0x5BE0CD19UL;
    context->initialized = true;
    return true;
}

bool Sha256_Update(
    Sha256Context *context,
    const uint8_t *data,
    size_t length
)
{
    if ((context == NULL) || !context->initialized ||
        ((data == NULL) && (length != 0U)) ||
        ((uint64_t)length > (UINT64_MAX - context->total_length)))
    {
        return false;
    }

    context->total_length += (uint64_t)length;

    while (length > 0U)
    {
        size_t copy_length = SHA256_BLOCK_LENGTH - context->buffer_length;
        if (copy_length > length)
        {
            copy_length = length;
        }

        memcpy(&context->buffer[context->buffer_length], data, copy_length);
        context->buffer_length += copy_length;
        data += copy_length;
        length -= copy_length;

        if (context->buffer_length == SHA256_BLOCK_LENGTH)
        {
            Sha256_ProcessBlock(context, context->buffer);
            context->buffer_length = 0U;
            memset(context->buffer, 0, sizeof(context->buffer));
        }
    }

    return true;
}

bool Sha256_Final(
    Sha256Context *context,
    uint8_t digest[SHA256_DIGEST_LENGTH]
)
{
    if ((context == NULL) || (digest == NULL) || !context->initialized ||
        (context->total_length > (UINT64_MAX / 8ULL)))
    {
        return false;
    }

    const uint64_t bit_length = context->total_length * 8ULL;
    context->buffer[context->buffer_length++] = 0x80U;

    if (context->buffer_length > 56U)
    {
        memset(
            &context->buffer[context->buffer_length],
            0,
            SHA256_BLOCK_LENGTH - context->buffer_length
        );
        Sha256_ProcessBlock(context, context->buffer);
        context->buffer_length = 0U;
    }

    memset(
        &context->buffer[context->buffer_length],
        0,
        56U - context->buffer_length
    );
    for (size_t index = 0U; index < 8U; index++)
    {
        context->buffer[56U + index] =
            (uint8_t)(bit_length >> (56U - (index * 8U)));
    }
    Sha256_ProcessBlock(context, context->buffer);

    for (size_t index = 0U; index < 8U; index++)
    {
        Sha256_WriteBigEndian(&digest[index * 4U], context->state[index]);
    }

    memset(context, 0, sizeof(*context));
    return true;
}

bool Sha256_Compute(
    const uint8_t *data,
    size_t length,
    uint8_t digest[SHA256_DIGEST_LENGTH]
)
{
    Sha256Context context;

    if ((digest == NULL) || ((data == NULL) && (length != 0U)) ||
        !Sha256_Init(&context) ||
        !Sha256_Update(&context, data, length))
    {
        return false;
    }

    return Sha256_Final(&context, digest);
}
