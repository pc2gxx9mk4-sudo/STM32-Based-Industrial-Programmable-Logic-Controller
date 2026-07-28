/**
 * @file sha256_host_test.c
 * @brief Verifies incremental SHA-256 against published vectors.
 */

#include "sha256.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t assertion_count;
static uint32_t failure_count;

#define EXPECT(condition) Expect((condition), #condition, __LINE__)

static void Expect(bool condition, const char *expression, int line)
{
    assertion_count++;
    if (!condition)
    {
        failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}
static uint8_t HexNibble(char value)
{
    if ((value >= '0') && (value <= '9'))
    {
        return (uint8_t)(value - '0');
    }
    if ((value >= 'a') && (value <= 'f'))
    {
        return (uint8_t)(10 + value - 'a');
    }
    return 0xFFU;
}

static bool DigestMatches(
    const uint8_t digest[SHA256_DIGEST_LENGTH],
    const char *expected_hex
)
{
    if ((digest == NULL) || (expected_hex == NULL) ||
        (strlen(expected_hex) != SHA256_DIGEST_LENGTH * 2U))
    {
        return false;
    }

    for (size_t index = 0U; index < SHA256_DIGEST_LENGTH; index++)
    {
        const uint8_t high = HexNibble(expected_hex[index * 2U]);
        const uint8_t low = HexNibble(expected_hex[index * 2U + 1U]);
        if ((high > 0x0FU) || (low > 0x0FU) ||
            (digest[index] != (uint8_t)((high << 4U) | low)))
        {
            return false;
        }
    }
    return true;
}

static void TestPublishedVectors(void)
{
    static const uint8_t long_message[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    uint8_t digest[SHA256_DIGEST_LENGTH];
    Sha256Context context;

    EXPECT(Sha256_Compute(NULL, 0U, digest));
    EXPECT(DigestMatches(
        digest,
        "e3b0c44298fc1c149afbf4c8996fb924"
        "27ae41e4649b934ca495991b7852b855"));

    EXPECT(Sha256_Compute((const uint8_t *)"abc", 3U, digest));
    EXPECT(DigestMatches(
        digest,
        "ba7816bf8f01cfea414140de5dae2223"
        "b00361a396177a9cb410ff61f20015ad"));

    EXPECT(Sha256_Compute(
        long_message,
        sizeof(long_message) - 1U,
        digest));
    EXPECT(DigestMatches(
        digest,
        "248d6a61d20638b8e5c026930c3e6039"
        "a33ce45964ff2167f6ecedd419db06c1"));

    EXPECT(Sha256_Init(&context));
    for (uint32_t index = 0U; index < 1000000UL; index++)
    {
        EXPECT(Sha256_Update(
            &context,
            (const uint8_t *)"a",
            1U));
    }
    EXPECT(Sha256_Final(&context, digest));
    EXPECT(DigestMatches(
        digest,
        "cdc76e5c9914fb9281a1c7e284d73e67"
        "f1809a48a497200e046d39ccc7112cd0"));
}

static void TestIncrementalBoundaries(void)
{
    static const size_t lengths[] =
    {
        0U, 1U, 55U, 56U, 63U, 64U, 65U, 127U, 128U, 129U, 256U
    };
    uint8_t data[256];

    for (size_t index = 0U; index < sizeof(data); index++)
    {
        data[index] = (uint8_t)(index * 37U + 11U);
    }

    for (size_t case_index = 0U;
         case_index < (sizeof(lengths) / sizeof(lengths[0]));
         case_index++)
    {
        uint8_t one_shot[SHA256_DIGEST_LENGTH];
        uint8_t incremental[SHA256_DIGEST_LENGTH];
        Sha256Context context;
        const size_t length = lengths[case_index];

        EXPECT(Sha256_Compute(data, length, one_shot));
        EXPECT(Sha256_Init(&context));
        for (size_t offset = 0U; offset < length; offset++)
        {
            EXPECT(Sha256_Update(&context, &data[offset], 1U));
        }
        EXPECT(Sha256_Update(&context, NULL, 0U));
        EXPECT(Sha256_Final(&context, incremental));
        EXPECT(memcmp(one_shot, incremental, sizeof(one_shot)) == 0);
    }
}

static void TestInvalidArguments(void)
{
    Sha256Context context;
    uint8_t digest[SHA256_DIGEST_LENGTH];

    EXPECT(!Sha256_Init(NULL));
    EXPECT(Sha256_Init(&context));
    EXPECT(!Sha256_Update(NULL, NULL, 0U));
    EXPECT(!Sha256_Update(&context, NULL, 1U));
    EXPECT(!Sha256_Final(NULL, digest));
    EXPECT(!Sha256_Final(&context, NULL));
    EXPECT(Sha256_Final(&context, digest));
    EXPECT(!Sha256_Final(&context, digest));
    EXPECT(!Sha256_Compute(NULL, 1U, digest));
    EXPECT(!Sha256_Compute(NULL, 0U, NULL));
}

int main(void)
{
    TestPublishedVectors();
    TestIncrementalBoundaries();
    TestInvalidArguments();

    if (failure_count != 0U)
    {
        (void)printf(
            "SHA-256 host tests: FAIL assertions=%lu failures=%lu\n",
            (unsigned long)assertion_count,
            (unsigned long)failure_count
        );
        return 1;
    }

    (void)printf(
        "SHA-256 host tests: PASS assertions=%lu\n",
        (unsigned long)assertion_count
    );
    return 0;
}
