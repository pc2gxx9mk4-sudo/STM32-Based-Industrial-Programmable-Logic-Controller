/**
 * @file fram_device_host_test.c
 * @brief Host-unit coverage for approved 32 KiB F-RAM device models.
 */

#include "fram_device.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_OPCODE_WREN  0x06U
#define HOST_OPCODE_WRDI  0x04U
#define HOST_OPCODE_RDSR  0x05U
#define HOST_OPCODE_READ  0x03U
#define HOST_OPCODE_WRITE 0x02U
#define HOST_OPCODE_RDID  0x9FU
#define HOST_OPCODE_LOG_CAPACITY 32U

typedef struct
{
    uint8_t memory[FRAM_DEVICE_CAPACITY_BYTES];
    uint8_t identity[FRAM_DEVICE_ID_LENGTH];
    uint8_t status;
    uint8_t opcode_log[HOST_OPCODE_LOG_CAPACITY];
    size_t opcode_count;
    size_t begin_count;
    size_t end_count;
    size_t transfer_count;
    size_t fail_begin_call;
    size_t fail_transfer_call;
    uint16_t current_address;
    uint8_t current_opcode;
    bool transaction_active;
    bool address_valid;
    bool suppress_wren;
    bool suppress_write_clear;
} HostFramBus;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

static void HostResetBus(HostFramBus *bus)
{
    static const uint8_t expected_identity[FRAM_DEVICE_ID_LENGTH] =
    {
        0x7FU, 0x7FU, 0x7FU, 0x7FU, 0x7FU,
        0x7FU, 0xC2U, 0x22U, 0x88U
    };

    memset(bus, 0, sizeof(*bus));
    memset(bus->memory, 0xFF, sizeof(bus->memory));
    memcpy(
        bus->identity,
        expected_identity,
        sizeof(expected_identity)
    );
}

static void HostSetFm25v02aIdentity(HostFramBus *bus)
{
    static const uint8_t identity[FRAM_DEVICE_ID_LENGTH] =
    {
        0x7FU, 0x7FU, 0x7FU, 0x7FU, 0x7FU,
        0x7FU, 0xC2U, 0x22U, 0x08U
    };

    HOST_EXPECT(bus != NULL);

    if (bus != NULL)
    {
        memcpy(bus->identity, identity, sizeof(identity));
    }
}

static bool HostBegin(void *context)
{
    HostFramBus *bus = (HostFramBus *)context;

    HOST_EXPECT(bus != NULL);
    bus->begin_count++;

    if ((bus->fail_begin_call != 0U) &&
        (bus->begin_count == bus->fail_begin_call))
    {
        return false;
    }

    HOST_EXPECT(!bus->transaction_active);
    bus->transaction_active = true;
    bus->current_opcode = 0U;
    bus->address_valid = false;
    return true;
}

static void HostLogOpcode(HostFramBus *bus, uint8_t opcode)
{
    HOST_EXPECT(bus->opcode_count < HOST_OPCODE_LOG_CAPACITY);

    if (bus->opcode_count < HOST_OPCODE_LOG_CAPACITY)
    {
        bus->opcode_log[bus->opcode_count] = opcode;
        bus->opcode_count++;
    }
}

static bool HostTransfer(
    const uint8_t *transmit_data,
    uint8_t *receive_data,
    size_t length,
    void *context
)
{
    HostFramBus *bus = (HostFramBus *)context;

    HOST_EXPECT(bus != NULL);
    HOST_EXPECT(bus->transaction_active);
    HOST_EXPECT(length > 0U);
    HOST_EXPECT((transmit_data != NULL) ||
                (receive_data != NULL));

    bus->transfer_count++;

    if ((bus->fail_transfer_call != 0U) &&
        (bus->transfer_count == bus->fail_transfer_call))
    {
        return false;
    }

    if (transmit_data != NULL)
    {
        if ((length == 1U) &&
            (bus->current_opcode == 0U))
        {
            bus->current_opcode = transmit_data[0];
            HostLogOpcode(bus, bus->current_opcode);
            return true;
        }

        if ((length == 3U) &&
            (bus->current_opcode == 0U) &&
            ((transmit_data[0] == HOST_OPCODE_READ) ||
             (transmit_data[0] == HOST_OPCODE_WRITE)))
        {
            bus->current_opcode = transmit_data[0];
            bus->current_address =
                ((uint16_t)transmit_data[1] << 8U) |
                (uint16_t)transmit_data[2];
            bus->address_valid = true;
            HostLogOpcode(bus, bus->current_opcode);
            return true;
        }

        if ((bus->current_opcode == HOST_OPCODE_WRITE) &&
            bus->address_valid)
        {
            HOST_EXPECT(
                ((size_t)bus->current_address + length) <=
                sizeof(bus->memory)
            );

            if (((size_t)bus->current_address + length) <=
                sizeof(bus->memory))
            {
                memcpy(
                    &bus->memory[bus->current_address],
                    transmit_data,
                    length
                );
            }
            return true;
        }

        HOST_EXPECT(false);
        return false;
    }

    if ((receive_data != NULL) &&
        (bus->current_opcode == HOST_OPCODE_RDID) &&
        (length == FRAM_DEVICE_ID_LENGTH))
    {
        memcpy(receive_data, bus->identity, length);
        return true;
    }

    if ((receive_data != NULL) &&
        (bus->current_opcode == HOST_OPCODE_RDSR) &&
        (length == 1U))
    {
        receive_data[0] = bus->status;
        return true;
    }

    if ((receive_data != NULL) &&
        (bus->current_opcode == HOST_OPCODE_READ) &&
        bus->address_valid)
    {
        HOST_EXPECT(
            ((size_t)bus->current_address + length) <=
            sizeof(bus->memory)
        );

        if (((size_t)bus->current_address + length) <=
            sizeof(bus->memory))
        {
            memcpy(
                receive_data,
                &bus->memory[bus->current_address],
                length
            );
        }
        return true;
    }

    HOST_EXPECT(false);
    return false;
}

static void HostEnd(void *context)
{
    HostFramBus *bus = (HostFramBus *)context;

    HOST_EXPECT(bus != NULL);
    HOST_EXPECT(bus->transaction_active);
    bus->end_count++;

    if (bus->current_opcode == HOST_OPCODE_WREN)
    {
        if (!bus->suppress_wren)
        {
            bus->status |= 0x02U;
        }
    }
    else if (bus->current_opcode == HOST_OPCODE_WRDI)
    {
        bus->status &= (uint8_t)~0x02U;
    }
    else if ((bus->current_opcode == HOST_OPCODE_WRITE) &&
             !bus->suppress_write_clear)
    {
        bus->status &= (uint8_t)~0x02U;
    }

    bus->transaction_active = false;
    bus->current_opcode = 0U;
    bus->address_valid = false;
}

static FramDeviceBus HostConfiguration(HostFramBus *bus)
{
    const FramDeviceBus configuration =
    {
        .begin_transaction = HostBegin,
        .transfer = HostTransfer,
        .end_transaction = HostEnd,
        .context = bus
    };

    return configuration;
}

static void HostInitialize(HostFramBus *bus)
{
    HostResetBus(bus);
    const FramDeviceBus configuration = HostConfiguration(bus);
    HOST_EXPECT(FramDevice_Init(&configuration));
    HOST_EXPECT(!bus->transaction_active);
}

static void TestInitialization(void)
{
    HostFramBus bus;
    FramDeviceBus configuration;
    FramDeviceSnapshot snapshot;

    HostResetBus(&bus);
    HOST_EXPECT(!FramDevice_Init(NULL));

    configuration = HostConfiguration(&bus);
    configuration.begin_transaction = NULL;
    HOST_EXPECT(!FramDevice_Init(&configuration));

    configuration = HostConfiguration(&bus);
    configuration.transfer = NULL;
    HOST_EXPECT(!FramDevice_Init(&configuration));

    configuration = HostConfiguration(&bus);
    configuration.end_transaction = NULL;
    HOST_EXPECT(!FramDevice_Init(&configuration));

    HostResetBus(&bus);
    configuration = HostConfiguration(&bus);
    HOST_EXPECT(FramDevice_Init(&configuration));
    HOST_EXPECT(bus.opcode_count == 2U);
    HOST_EXPECT(bus.opcode_log[0] == HOST_OPCODE_RDID);
    HOST_EXPECT(bus.opcode_log[1] == HOST_OPCODE_RDSR);
    HOST_EXPECT(bus.begin_count == 2U);
    HOST_EXPECT(bus.end_count == 2U);
    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.model ==
                FRAM_DEVICE_MODEL_CY15B256Q_SXE);
    HOST_EXPECT(snapshot.status_register == 0U);
    HOST_EXPECT(snapshot.initialization_attempts == 1U);
    HOST_EXPECT(!FramDevice_GetSnapshot(NULL));

    HostResetBus(&bus);
    HostSetFm25v02aIdentity(&bus);
    configuration = HostConfiguration(&bus);
    HOST_EXPECT(FramDevice_Init(&configuration));
    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(snapshot.model == FRAM_DEVICE_MODEL_FM25V02A_G);
    HOST_EXPECT(bus.opcode_count == 2U);
    HOST_EXPECT(bus.opcode_log[0] == HOST_OPCODE_RDID);
    HOST_EXPECT(bus.opcode_log[1] == HOST_OPCODE_RDSR);

    HOST_EXPECT(strcmp(
                    FramDevice_ModelToString(
                        FRAM_DEVICE_MODEL_CY15B256Q_SXE),
                    "CY15B256Q-SXE") == 0);
    HOST_EXPECT(strcmp(
                    FramDevice_ModelToString(
                        FRAM_DEVICE_MODEL_FM25V02A_G),
                    "FM25V02A-G") == 0);
    HOST_EXPECT(strcmp(
                    FramDevice_ModelToString(
                        FRAM_DEVICE_MODEL_UNKNOWN),
                    "UNKNOWN") == 0);
    HOST_EXPECT(strcmp(
                    FramDevice_ModelToString((FramDeviceModel)99),
                    "UNKNOWN") == 0);
}

static void TestIdentityAndStatusGates(void)
{
    HostFramBus bus;
    FramDeviceBus configuration;
    FramDeviceSnapshot snapshot;

    for (size_t index = 0U;
         index < FRAM_DEVICE_ID_LENGTH;
         index++)
    {
        HostResetBus(&bus);
        bus.identity[index] ^= 0x01U;
        configuration = HostConfiguration(&bus);
        HOST_EXPECT(!FramDevice_Init(&configuration));
        HOST_EXPECT(bus.opcode_count == 1U);
        HOST_EXPECT(bus.opcode_log[0] == HOST_OPCODE_RDID);
        HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.model == FRAM_DEVICE_MODEL_UNKNOWN);
        HOST_EXPECT(snapshot.identity_failures == 1U);
    }

    for (size_t index = 0U;
         index < FRAM_DEVICE_ID_LENGTH;
         index++)
    {
        HostResetBus(&bus);
        HostSetFm25v02aIdentity(&bus);
        bus.identity[index] ^= 0x01U;
        configuration = HostConfiguration(&bus);
        HOST_EXPECT(!FramDevice_Init(&configuration));
        HOST_EXPECT(bus.opcode_count == 1U);
        HOST_EXPECT(bus.opcode_log[0] == HOST_OPCODE_RDID);
        HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.model == FRAM_DEVICE_MODEL_UNKNOWN);
        HOST_EXPECT(snapshot.identity_failures == 1U);
    }

    const uint8_t invalid_statuses[] =
    {
        0x02U, 0x04U, 0x08U, 0x10U, 0x80U
    };

    for (size_t index = 0U;
         index < sizeof(invalid_statuses);
         index++)
    {
        HostResetBus(&bus);
        bus.status = invalid_statuses[index];
        configuration = HostConfiguration(&bus);
        HOST_EXPECT(!FramDevice_Init(&configuration));
        HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
        HOST_EXPECT(!snapshot.ready);
        HOST_EXPECT(snapshot.status_failures == 1U);
    }
}

static void TestReadAndBounds(void)
{
    HostFramBus bus;
    FramDeviceSnapshot snapshot;
    uint8_t received[4] = {0U};

    HostInitialize(&bus);
    bus.memory[0x1234U] = 0x10U;
    bus.memory[0x1235U] = 0x20U;
    bus.memory[0x1236U] = 0x30U;
    bus.memory[0x1237U] = 0x40U;

    const size_t begin_before = bus.begin_count;
    HOST_EXPECT(FramDevice_Read(0x1234U, received, sizeof(received)));
    HOST_EXPECT(memcmp(received, &bus.memory[0x1234U], sizeof(received)) == 0);
    HOST_EXPECT(bus.opcode_log[bus.opcode_count - 1U] == HOST_OPCODE_READ);
    HOST_EXPECT(bus.begin_count == (begin_before + 1U));
    HOST_EXPECT(!bus.transaction_active);

    const size_t bounds_begin = bus.begin_count;
    HOST_EXPECT(!FramDevice_Read(0U, NULL, 1U));
    HOST_EXPECT(!FramDevice_Read(0U, received, 0U));
    HOST_EXPECT(!FramDevice_Read(0x8000U, received, 1U));
    HOST_EXPECT(!FramDevice_Read(0x7FFFU, received, 2U));
    HOST_EXPECT(bus.begin_count == bounds_begin);

    HOST_EXPECT(FramDevice_Read(0x7FFFU, received, 1U));
    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.successful_reads == 2U);
    HOST_EXPECT(snapshot.bytes_read == 2U);
    HOST_EXPECT(snapshot.bounds_failures == 2U);
}

static void TestWriteSequence(void)
{
    HostFramBus bus;
    FramDeviceSnapshot snapshot;
    const uint8_t payload[] = {0xDEU, 0xADU, 0xBEU, 0xEFU};

    HostInitialize(&bus);
    const size_t opcode_before = bus.opcode_count;

    HOST_EXPECT(FramDevice_Write(0x2345U, payload, sizeof(payload)));
    HOST_EXPECT(memcmp(&bus.memory[0x2345U], payload, sizeof(payload)) == 0);
    HOST_EXPECT(bus.opcode_count == (opcode_before + 4U));
    HOST_EXPECT(bus.opcode_log[opcode_before] == HOST_OPCODE_WREN);
    HOST_EXPECT(bus.opcode_log[opcode_before + 1U] == HOST_OPCODE_RDSR);
    HOST_EXPECT(bus.opcode_log[opcode_before + 2U] == HOST_OPCODE_WRITE);
    HOST_EXPECT(bus.opcode_log[opcode_before + 3U] == HOST_OPCODE_RDSR);
    HOST_EXPECT(bus.status == 0U);
    HOST_EXPECT(!bus.transaction_active);

    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.successful_writes == 1U);
    HOST_EXPECT(snapshot.bytes_written == 2U);
}

static void TestFm25v02aReadWrite(void)
{
    HostFramBus bus;
    FramDeviceBus configuration;
    FramDeviceSnapshot snapshot;
    const uint8_t payload[] = {0x12U, 0x34U, 0x56U};
    uint8_t received[sizeof(payload)] = {0U};

    HostResetBus(&bus);
    HostSetFm25v02aIdentity(&bus);
    configuration = HostConfiguration(&bus);

    HOST_EXPECT(FramDevice_Init(&configuration));
    HOST_EXPECT(FramDevice_Write(
        0x3456U,
        payload,
        sizeof(payload)
    ));
    HOST_EXPECT(FramDevice_Read(
        0x3456U,
        received,
        sizeof(received)
    ));
    HOST_EXPECT(memcmp(received, payload, sizeof(payload)) == 0);
    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.model == FRAM_DEVICE_MODEL_FM25V02A_G);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(!bus.transaction_active);
}

static void TestWriteEnableFailures(void)
{
    HostFramBus bus;
    FramDeviceSnapshot snapshot;
    const uint8_t payload[] = {0x55U};

    HostInitialize(&bus);
    bus.suppress_wren = true;
    const size_t opcode_before = bus.opcode_count;
    HOST_EXPECT(!FramDevice_Write(0x0010U, payload, sizeof(payload)));
    HOST_EXPECT(bus.opcode_log[opcode_before] == HOST_OPCODE_WREN);
    HOST_EXPECT(bus.opcode_log[opcode_before + 1U] == HOST_OPCODE_RDSR);
    HOST_EXPECT(bus.opcode_log[opcode_before + 2U] == HOST_OPCODE_WRDI);
    HOST_EXPECT(bus.memory[0x0010U] == 0xFFU);
    HOST_EXPECT(bus.status == 0U);
    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.write_enable_failures == 1U);

    HostInitialize(&bus);
    bus.suppress_write_clear = true;
    HOST_EXPECT(!FramDevice_Write(0x0020U, payload, sizeof(payload)));
    HOST_EXPECT(bus.opcode_log[bus.opcode_count - 1U] == HOST_OPCODE_WRDI);
    HOST_EXPECT(bus.status == 0U);
    HOST_EXPECT(!bus.transaction_active);
}

static void TestTransportCleanup(void)
{
    HostFramBus bus;
    FramDeviceBus configuration;
    FramDeviceSnapshot snapshot;
    uint8_t byte = 0U;

    HostResetBus(&bus);
    bus.fail_begin_call = 1U;
    configuration = HostConfiguration(&bus);
    HOST_EXPECT(!FramDevice_Init(&configuration));
    HOST_EXPECT(bus.end_count == 0U);
    HOST_EXPECT(!bus.transaction_active);

    HostResetBus(&bus);
    bus.fail_transfer_call = 2U;
    configuration = HostConfiguration(&bus);
    HOST_EXPECT(!FramDevice_Init(&configuration));
    HOST_EXPECT(bus.end_count == 1U);
    HOST_EXPECT(!bus.transaction_active);

    HostInitialize(&bus);
    bus.fail_transfer_call = bus.transfer_count + 2U;
    HOST_EXPECT(!FramDevice_Read(0U, &byte, 1U));
    HOST_EXPECT(!bus.transaction_active);

    HostInitialize(&bus);
    bus.fail_begin_call = bus.begin_count + 3U;
    const size_t opcode_before = bus.opcode_count;
    HOST_EXPECT(!FramDevice_Write(0U, &byte, 1U));
    HOST_EXPECT(bus.opcode_log[opcode_before] == HOST_OPCODE_WREN);
    HOST_EXPECT(bus.opcode_log[bus.opcode_count - 1U] == HOST_OPCODE_WRDI);
    HOST_EXPECT(bus.status == 0U);
    HOST_EXPECT(!bus.transaction_active);

    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.transport_failures >= 1U);
}

static void TestCounterSaturation(void)
{
    HostFramBus bus;
    FramDeviceSnapshot snapshot;
    uint8_t byte = 0U;

    HostInitialize(&bus);

    for (uint8_t index = 0U; index < 5U; index++)
    {
        HOST_EXPECT(FramDevice_Read(0U, &byte, 1U));
        HOST_EXPECT(!FramDevice_Read(0x7FFFU, &byte, 2U));
    }

    HOST_EXPECT(FramDevice_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.successful_reads == 2U);
    HOST_EXPECT(snapshot.bytes_read == 2U);
    HOST_EXPECT(snapshot.bounds_failures == 2U);
}

int main(void)
{
    TestInitialization();
    TestIdentityAndStatusGates();
    TestReadAndBounds();
    TestWriteSequence();
    TestFm25v02aReadWrite();
    TestWriteEnableFailures();
    TestTransportCleanup();
    TestCounterSaturation();

    if (host_failure_count == 0U)
    {
        (void)printf(
            "PASS fram_device_host_test assertions=%lu\n",
            (unsigned long)host_assertion_count
        );
        return 0;
    }

    (void)printf(
        "FAIL fram_device_host_test failures=%lu assertions=%lu\n",
        (unsigned long)host_failure_count,
        (unsigned long)host_assertion_count
    );
    return 1;
}
