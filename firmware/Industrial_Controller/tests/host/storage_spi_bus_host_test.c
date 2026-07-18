/**
 * @file storage_spi_bus_host_test.c
 * @brief Host integration coverage for shared SPI2 storage-bus ownership.
 */

#include "storage_spi_bus.h"

#include "main.h"
#include "spi.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_GPIO_LOG_CAPACITY 128U

typedef struct
{
    GPIO_TypeDef *port;
    uint16_t pin;
    GPIO_PinState state;
} HostGpioWrite;

GPIO_TypeDef host_storage_gpio_a;
GPIO_TypeDef host_storage_gpio_c;
uint32_t host_storage_spi2_instance;
SPI_HandleTypeDef hspi2;

static HostGpioWrite host_gpio_log[HOST_GPIO_LOG_CAPACITY];
static size_t host_gpio_log_count;
static GPIO_PinState host_fram_cs_state;
static GPIO_PinState host_nor_cs_state;
static HAL_SPI_StateTypeDef host_spi_state;
static HAL_StatusTypeDef host_transmit_result;
static HAL_StatusTypeDef host_receive_result;
static HAL_StatusTypeDef host_transmit_receive_result;
static uint8_t host_receive_fill;
static size_t host_transmit_count;
static size_t host_receive_count;
static size_t host_transmit_receive_count;
static uint16_t host_last_length;
static uint32_t host_last_timeout_ms;
static uint8_t host_last_transmit[STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH];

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

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
)
{
    HOST_EXPECT((port == FRAM_CS_GPIO_Port) ||
                (port == NOR_CS_GPIO_Port));
    HOST_EXPECT(pin == GPIO_PIN_4);
    HOST_EXPECT(host_gpio_log_count < HOST_GPIO_LOG_CAPACITY);

    if (host_gpio_log_count < HOST_GPIO_LOG_CAPACITY)
    {
        host_gpio_log[host_gpio_log_count].port = port;
        host_gpio_log[host_gpio_log_count].pin = pin;
        host_gpio_log[host_gpio_log_count].state = state;
        host_gpio_log_count++;
    }

    if (port == FRAM_CS_GPIO_Port)
    {
        host_fram_cs_state = state;
    }
    else
    {
        host_nor_cs_state = state;
    }
}

HAL_SPI_StateTypeDef HAL_SPI_GetState(
    const SPI_HandleTypeDef *handle
)
{
    HOST_EXPECT(handle == &hspi2);
    return host_spi_state;
}

static void HostCaptureTransfer(
    SPI_HandleTypeDef *handle,
    const uint8_t *transmit_data,
    uint16_t length,
    uint32_t timeout_ms
)
{
    HOST_EXPECT(handle == &hspi2);
    HOST_EXPECT(length > 0U);
    HOST_EXPECT(length <= STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH);
    HOST_EXPECT(timeout_ms == 2U);
    host_last_length = length;
    host_last_timeout_ms = timeout_ms;

    if (transmit_data != NULL)
    {
        memcpy(host_last_transmit, transmit_data, length);
    }
}

HAL_StatusTypeDef HAL_SPI_Transmit(
    SPI_HandleTypeDef *handle,
    uint8_t *data,
    uint16_t length,
    uint32_t timeout_ms
)
{
    host_transmit_count++;
    HostCaptureTransfer(handle, data, length, timeout_ms);
    return host_transmit_result;
}

HAL_StatusTypeDef HAL_SPI_Receive(
    SPI_HandleTypeDef *handle,
    uint8_t *data,
    uint16_t length,
    uint32_t timeout_ms
)
{
    host_receive_count++;
    HostCaptureTransfer(handle, NULL, length, timeout_ms);

    if (host_receive_result == HAL_OK)
    {
        memset(data, host_receive_fill, length);
    }

    return host_receive_result;
}

HAL_StatusTypeDef HAL_SPI_TransmitReceive(
    SPI_HandleTypeDef *handle,
    uint8_t *transmit_data,
    uint8_t *receive_data,
    uint16_t length,
    uint32_t timeout_ms
)
{
    host_transmit_receive_count++;
    HostCaptureTransfer(
        handle,
        transmit_data,
        length,
        timeout_ms
    );

    if (host_transmit_receive_result == HAL_OK)
    {
        for (uint16_t index = 0U; index < length; index++)
        {
            receive_data[index] =
                (uint8_t)(transmit_data[index] ^ 0xFFU);
        }
    }

    return host_transmit_receive_result;
}

static void HostSetValidProfile(void)
{
    memset(&hspi2, 0, sizeof(hspi2));
    hspi2.Instance = SPI2;
    hspi2.Init.Mode = SPI_MODE_MASTER;
    hspi2.Init.Direction = SPI_DIRECTION_2LINES;
    hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi2.Init.NSS = SPI_NSS_SOFT;
    hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
    hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi2.Init.CRCPolynomial = 10U;
}

static void HostResetHal(void)
{
    memset(host_gpio_log, 0, sizeof(host_gpio_log));
    memset(host_last_transmit, 0, sizeof(host_last_transmit));
    host_gpio_log_count = 0U;
    host_fram_cs_state = GPIO_PIN_RESET;
    host_nor_cs_state = GPIO_PIN_RESET;
    host_spi_state = HAL_SPI_STATE_READY;
    host_transmit_result = HAL_OK;
    host_receive_result = HAL_OK;
    host_transmit_receive_result = HAL_OK;
    host_receive_fill = 0xA5U;
    host_transmit_count = 0U;
    host_receive_count = 0U;
    host_transmit_receive_count = 0U;
    host_last_length = 0U;
    host_last_timeout_ms = 0U;
    HostSetValidProfile();
}

static void HostInitialize(void)
{
    HostResetHal();
    HOST_EXPECT(StorageSpiBus_Init());
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
}

static void TestInitializationProfile(void)
{
    StorageSpiBusSnapshot snapshot;

    HostResetHal();
    HOST_EXPECT(StorageSpiBus_Init());
    HOST_EXPECT(host_gpio_log_count == 2U);
    HOST_EXPECT(host_gpio_log[0].port == FRAM_CS_GPIO_Port);
    HOST_EXPECT(host_gpio_log[0].state == GPIO_PIN_SET);
    HOST_EXPECT(host_gpio_log[1].port == NOR_CS_GPIO_Port);
    HOST_EXPECT(host_gpio_log[1].state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.initialized);
    HOST_EXPECT(snapshot.ready);
    HOST_EXPECT(!snapshot.transaction_active);

    HostResetHal();
    hspi2.Init.CLKPhase = 0xFFFFU;
    HOST_EXPECT(!StorageSpiBus_Init());
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);

    HostResetHal();
    hspi2.Init.BaudRatePrescaler = 0xFFFFU;
    HOST_EXPECT(!StorageSpiBus_Init());

    HostResetHal();
    host_spi_state = HAL_SPI_STATE_BUSY;
    HOST_EXPECT(!StorageSpiBus_Init());

    HOST_EXPECT(!StorageSpiBus_GetSnapshot(NULL));
}

static void TestSelectionAndNestedBegin(void)
{
    StorageSpiBusSnapshot snapshot;

    HostInitialize();
    const size_t before = host_gpio_log_count;
    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
    HOST_EXPECT(host_gpio_log_count == (before + 3U));
    HOST_EXPECT(host_gpio_log[before].state == GPIO_PIN_SET);
    HOST_EXPECT(host_gpio_log[before + 1U].state == GPIO_PIN_SET);
    HOST_EXPECT(host_gpio_log[before + 2U].port == FRAM_CS_GPIO_Port);
    HOST_EXPECT(host_gpio_log[before + 2U].state == GPIO_PIN_RESET);
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_RESET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);

    HOST_EXPECT(!StorageSpiBus_Begin(STORAGE_SPI_DEVICE_NOR));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_RESET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.transaction_active);
    HOST_EXPECT(snapshot.active_device == STORAGE_SPI_DEVICE_FRAM);
    HOST_EXPECT(snapshot.nested_begin_count == 1U);

    HOST_EXPECT(!StorageSpiBus_Begin(STORAGE_SPI_DEVICE_NONE));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_RESET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.transaction_active);
    HOST_EXPECT(snapshot.active_device == STORAGE_SPI_DEVICE_FRAM);
    HOST_EXPECT(snapshot.nested_begin_count == 2U);

    StorageSpiBus_End();
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.transaction_active);
    HOST_EXPECT(snapshot.completed_transaction_count == 1U);

    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_NOR));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_RESET);
    StorageSpiBus_End();

    HOST_EXPECT(!StorageSpiBus_Begin(STORAGE_SPI_DEVICE_NONE));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
}

static void TestTransferModes(void)
{
    const uint8_t transmit[] = {0x10U, 0x20U, 0x30U};
    uint8_t receive[sizeof(transmit)] = {0U};
    StorageSpiBusSnapshot snapshot;

    HostInitialize();
    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
    HOST_EXPECT(
        StorageSpiBus_Transfer(
            transmit,
            NULL,
            sizeof(transmit))
    );
    HOST_EXPECT(host_transmit_count == 1U);
    HOST_EXPECT(host_last_length == sizeof(transmit));
    HOST_EXPECT(host_last_timeout_ms == 2U);
    HOST_EXPECT(memcmp(host_last_transmit, transmit, sizeof(transmit)) == 0);

    HOST_EXPECT(
        StorageSpiBus_Transfer(
            NULL,
            receive,
            sizeof(receive))
    );
    HOST_EXPECT(host_receive_count == 1U);
    HOST_EXPECT(receive[0] == 0xA5U);

    memset(receive, 0, sizeof(receive));
    HOST_EXPECT(
        StorageSpiBus_Transfer(
            transmit,
            receive,
            sizeof(receive))
    );
    HOST_EXPECT(host_transmit_receive_count == 1U);
    HOST_EXPECT(receive[0] == (uint8_t)(transmit[0] ^ 0xFFU));

    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.transfer_count == 2U);
    HOST_EXPECT(snapshot.bytes_transferred == 2U);
    StorageSpiBus_End();
}

static void TestFailureCleanup(void)
{
    uint8_t byte = 0U;
    StorageSpiBusSnapshot snapshot;

    HostInitialize();
    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
    HOST_EXPECT(!StorageSpiBus_Transfer(NULL, NULL, 1U));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(!snapshot.transaction_active);
    HOST_EXPECT(snapshot.aborted_transaction_count == 1U);
    StorageSpiBus_End();

    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
    HOST_EXPECT(
        !StorageSpiBus_Transfer(
            NULL,
            &byte,
            STORAGE_SPI_BUS_MAX_TRANSFER_LENGTH + 1U)
    );
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);

    HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
    host_receive_result = HAL_TIMEOUT;
    HOST_EXPECT(!StorageSpiBus_Transfer(NULL, &byte, 1U));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.hal_failure_count == 1U);
    HOST_EXPECT(snapshot.aborted_transaction_count == 2U);
}

static void TestDeviceAdaptersAndCounterSaturation(void)
{
    FramDeviceBus fram_bus;
    NorFlashDeviceBus nor_bus;
    StorageSpiBusSnapshot snapshot;
    const uint8_t byte = 0x5AU;

    HostInitialize();
    HOST_EXPECT(StorageSpiBus_GetFramBus(&fram_bus));
    HOST_EXPECT(fram_bus.begin_transaction != NULL);
    HOST_EXPECT(fram_bus.transfer != NULL);
    HOST_EXPECT(fram_bus.end_transaction != NULL);
    HOST_EXPECT(fram_bus.context == NULL);
    HOST_EXPECT(fram_bus.begin_transaction(fram_bus.context));
    HOST_EXPECT(
        fram_bus.transfer(
            &byte,
            NULL,
            1U,
            fram_bus.context)
    );
    fram_bus.end_transaction(fram_bus.context);
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(!StorageSpiBus_GetFramBus(NULL));

    HOST_EXPECT(StorageSpiBus_GetNorBus(&nor_bus));
    HOST_EXPECT(nor_bus.begin_transaction != NULL);
    HOST_EXPECT(nor_bus.transfer != NULL);
    HOST_EXPECT(nor_bus.end_transaction != NULL);
    HOST_EXPECT(nor_bus.context == NULL);
    HOST_EXPECT(nor_bus.begin_transaction(nor_bus.context));
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_RESET);
    HOST_EXPECT(
        nor_bus.transfer(
            &byte,
            NULL,
            1U,
            nor_bus.context)
    );
    nor_bus.end_transaction(nor_bus.context);
    HOST_EXPECT(host_fram_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(host_nor_cs_state == GPIO_PIN_SET);
    HOST_EXPECT(!StorageSpiBus_GetNorBus(NULL));

    for (uint8_t index = 0U; index < 5U; index++)
    {
        HOST_EXPECT(StorageSpiBus_Begin(STORAGE_SPI_DEVICE_FRAM));
        HOST_EXPECT(StorageSpiBus_Transfer(&byte, NULL, 1U));
        StorageSpiBus_End();
    }

    HOST_EXPECT(StorageSpiBus_GetSnapshot(&snapshot));
    HOST_EXPECT(snapshot.begin_count == 2U);
    HOST_EXPECT(snapshot.completed_transaction_count == 2U);
    HOST_EXPECT(snapshot.transfer_count == 2U);
    HOST_EXPECT(snapshot.bytes_transferred == 2U);

    HOST_EXPECT(
        strcmp(
            StorageSpiBus_DeviceToString(STORAGE_SPI_DEVICE_FRAM),
            "FRAM") == 0
    );
    HOST_EXPECT(
        strcmp(
            StorageSpiBus_DeviceToString(STORAGE_SPI_DEVICE_NOR),
            "NOR") == 0
    );
    HOST_EXPECT(
        strcmp(
            StorageSpiBus_DeviceToString(STORAGE_SPI_DEVICE_NONE),
            "NONE") == 0
    );
}

int main(void)
{
    TestInitializationProfile();
    TestSelectionAndNestedBegin();
    TestTransferModes();
    TestFailureCleanup();
    TestDeviceAdaptersAndCounterSaturation();

    if (host_failure_count == 0U)
    {
        (void)printf(
            "PASS storage_spi_bus_host_test assertions=%lu\n",
            (unsigned long)host_assertion_count
        );
        return 0;
    }

    (void)printf(
        "FAIL storage_spi_bus_host_test failures=%lu assertions=%lu\n",
        (unsigned long)host_failure_count,
        (unsigned long)host_assertion_count
    );
    return 1;
}
