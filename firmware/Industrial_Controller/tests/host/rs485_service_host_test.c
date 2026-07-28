/**
 * @file rs485_service_host_test.c
 * @brief Host integration coverage for fail-safe RS-485 physical transport.
 */

#include "rs485_service.h"

#include "main.h"
#include "tim.h"
#include "usart.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

GPIO_TypeDef host_gpio_c;
static TIM_TypeDef host_tim2_instance;
TIM_HandleTypeDef htim2;
UART_HandleTypeDef huart3;
static UART_HandleTypeDef host_foreign_uart;

static HAL_StatusTypeDef host_timer_start_result;
static HAL_StatusTypeDef host_receive_arm_result;
static HAL_StatusTypeDef host_transmit_start_result;
static HAL_StatusTypeDef host_abort_receive_result;
static uint8_t *host_receive_destination;
static uint16_t host_receive_length;
static uint8_t host_transmitted_data[RS485_SERVICE_MAX_ADU_SIZE];
static uint16_t host_transmitted_length;
static uint32_t host_timer_start_count;
static uint32_t host_receive_arm_count;
static uint32_t host_transmit_start_count;
static uint32_t host_abort_receive_count;
static uint32_t host_gpio_write_count;
static GPIO_PinState host_direction_state;
static uint32_t host_primask;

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
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

void HAL_GPIO_WritePin(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState state
)
{
    HOST_EXPECT(port == &host_gpio_c);
    HOST_EXPECT(pin == RS485_DE_RE_Pin);
    host_direction_state = state;
    host_gpio_write_count++;
}

HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *timer)
{
    HOST_EXPECT(timer == &htim2);
    host_timer_start_count++;
    return host_timer_start_result;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(
    UART_HandleTypeDef *uart,
    uint8_t *data,
    uint16_t length
)
{
    HOST_EXPECT(uart == &huart3);
    host_receive_arm_count++;

    if (host_receive_arm_result == HAL_OK)
    {
        host_receive_destination = data;
        host_receive_length = length;
    }

    return host_receive_arm_result;
}

HAL_StatusTypeDef HAL_UART_Transmit_IT(
    UART_HandleTypeDef *uart,
    const uint8_t *data,
    uint16_t length
)
{
    HOST_EXPECT(uart == &huart3);
    host_transmit_start_count++;

    if (host_transmit_start_result == HAL_OK)
    {
        (void)memcpy(host_transmitted_data, data, length);
        host_transmitted_length = length;
    }

    return host_transmit_start_result;
}

HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *uart)
{
    HOST_EXPECT(uart == &huart3);
    host_abort_receive_count++;
    host_receive_destination = NULL;
    host_receive_length = 0U;
    return host_abort_receive_result;
}

uint32_t __get_PRIMASK(void)
{
    return host_primask;
}

void __disable_irq(void)
{
    host_primask = 1U;
}

void __enable_irq(void)
{
    host_primask = 0U;
}

static void HostSetValidProfile(void)
{
    huart3.Instance = &huart3;
    huart3.Init.BaudRate = 38400U;
    huart3.Init.WordLength = UART_WORDLENGTH_9B;
    huart3.Init.StopBits = UART_STOPBITS_1;
    huart3.Init.Parity = UART_PARITY_EVEN;
    huart3.Init.Mode = UART_MODE_TX_RX;
    huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart3.Init.OverSampling = UART_OVERSAMPLING_16;

    htim2.Instance = &host_tim2_instance;
    htim2.Init.Prescaler = 83U;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = UINT32_MAX;
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
}

static void HostResetHal(void)
{
    (void)memset(&huart3, 0, sizeof(huart3));
    (void)memset(&htim2, 0, sizeof(htim2));
    (void)memset(&host_tim2_instance, 0, sizeof(host_tim2_instance));
    (void)memset(host_transmitted_data, 0, sizeof(host_transmitted_data));
    host_timer_start_result = HAL_OK;
    host_receive_arm_result = HAL_OK;
    host_transmit_start_result = HAL_OK;
    host_abort_receive_result = HAL_OK;
    host_receive_destination = NULL;
    host_receive_length = 0U;
    host_transmitted_length = 0U;
    host_timer_start_count = 0U;
    host_receive_arm_count = 0U;
    host_transmit_start_count = 0U;
    host_abort_receive_count = 0U;
    host_gpio_write_count = 0U;
    host_direction_state = GPIO_PIN_SET;
    host_primask = 0U;
    HostSetValidProfile();
}

static void HostInitializeService(void)
{
    HostResetHal();
    HOST_EXPECT(Rs485Service_Init());
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(host_timer_start_count == 1U);
    HOST_EXPECT(host_receive_arm_count == 1U);
    HOST_EXPECT(host_receive_length == 1U);
    HOST_EXPECT(Rs485Service_IsReady());
}

static void HostDeliverByte(uint8_t byte, uint32_t timestamp_us)
{
    HOST_EXPECT(host_receive_destination != NULL);
    HOST_EXPECT(host_receive_length == 1U);
    *host_receive_destination = byte;
    host_tim2_instance.CNT = timestamp_us;
    HAL_UART_RxCpltCallback(&huart3);
}

static void HostTestInitialization(void)
{
    Rs485ServiceDiagnostics diagnostics;

    HostResetHal();
    huart3.Init.BaudRate = 9600U;
    HOST_EXPECT(!Rs485Service_Init());
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(host_timer_start_count == 0U);

    HostResetHal();
    htim2.Init.Prescaler = 84U;
    HOST_EXPECT(!Rs485Service_Init());
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);

    HostResetHal();
    host_timer_start_result = HAL_ERROR;
    HOST_EXPECT(!Rs485Service_Init());
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);

    HostResetHal();
    host_receive_arm_result = HAL_ERROR;
    HOST_EXPECT(!Rs485Service_Init());
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_arm_failure_count == 1U);

    HostInitializeService();
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.initialized);
    HOST_EXPECT(diagnostics.ready);
    HOST_EXPECT(diagnostics.state ==
                RS485_SERVICE_STATE_RECEIVE_ACTIVE);
}

static void HostTestReceiveRing(void)
{
    Rs485ReceiveEvent event;
    Rs485ServiceDiagnostics diagnostics;
    uint32_t overflow_timestamp_us = 0U;
    uint8_t index;

    HostInitializeService();

    HAL_UART_RxCpltCallback(&host_foreign_uart);
    HOST_EXPECT(host_receive_arm_count == 1U);

    for (index = 0U; index < RS485_SERVICE_RX_EVENT_CAPACITY; index++)
    {
        HostDeliverByte(index, 1000U + index);
    }

    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_depth ==
                RS485_SERVICE_RX_EVENT_CAPACITY);
    HostDeliverByte(0xFFU, 2000U);

    HOST_EXPECT(Rs485Service_TryReceive(&event));
    HOST_EXPECT(event.byte == 0U);
    HostDeliverByte(0xFEU, 2001U);

    HOST_EXPECT(Rs485Service_TakeReceiveOverflow(
        &overflow_timestamp_us
    ));
    HOST_EXPECT(overflow_timestamp_us == 2000U);
    HOST_EXPECT(!Rs485Service_TakeReceiveOverflow(
        &overflow_timestamp_us
    ));

    for (index = 1U; index < RS485_SERVICE_RX_EVENT_CAPACITY; index++)
    {
        HOST_EXPECT(Rs485Service_TryReceive(&event));
        HOST_EXPECT(event.byte == index);
        HOST_EXPECT(event.timestamp_us == (uint32_t)(1000U + index));
    }

    HOST_EXPECT(!Rs485Service_TryReceive(&event));
    HostDeliverByte(0xFDU, 2002U);
    HOST_EXPECT(Rs485Service_TryReceive(&event));
    HOST_EXPECT(event.byte == 0xFDU);
    HOST_EXPECT(event.timestamp_us == 2002U);
    HOST_EXPECT(!Rs485Service_TryReceive(NULL));
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.received_byte_count == 2U);
    HOST_EXPECT(diagnostics.delivered_byte_count == 2U);
    HOST_EXPECT(diagnostics.receive_overflow_count == 2U);
}

static void HostTestTransmitTimingAndCompletion(void)
{
    uint8_t payload[] = {0x01U, 0x03U, 0x02U, 0x12U, 0x34U};
    Rs485ServiceDiagnostics diagnostics;

    HostInitializeService();
    host_tim2_instance.CNT = 100U;
    HOST_EXPECT(Rs485Service_QueueTransmit(payload, sizeof(payload)));
    HOST_EXPECT(host_abort_receive_count == 1U);
    HOST_EXPECT(host_direction_state == GPIO_PIN_SET);
    payload[0] = 0xFFU;

    host_tim2_instance.CNT = 104U;
    Rs485Service_Process();
    HOST_EXPECT(host_transmit_start_count == 0U);
    host_tim2_instance.CNT = 105U;
    Rs485Service_Process();
    HOST_EXPECT(host_transmit_start_count == 1U);
    HOST_EXPECT(host_transmitted_length == sizeof(payload));
    HOST_EXPECT(host_transmitted_data[0] == 0x01U);
    HOST_EXPECT(host_direction_state == GPIO_PIN_SET);

    HAL_UART_TxCpltCallback(&host_foreign_uart);
    HOST_EXPECT(host_direction_state == GPIO_PIN_SET);
    HAL_UART_TxCpltCallback(&huart3);
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(!Rs485Service_IsReady());
    Rs485Service_Process();
    HOST_EXPECT(host_receive_arm_count == 2U);
    HOST_EXPECT(Rs485Service_IsReady());
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.successful_transmit_count == 1U);
    HOST_EXPECT(diagnostics.transmit_length == 0U);
}

static void HostTestTimingWrap(void)
{
    const uint8_t payload[] = {0x01U};

    HostInitializeService();
    host_tim2_instance.CNT = UINT32_MAX - 2U;
    HOST_EXPECT(Rs485Service_QueueTransmit(payload, sizeof(payload)));
    host_tim2_instance.CNT = 1U;
    Rs485Service_Process();
    HOST_EXPECT(host_transmit_start_count == 0U);
    host_tim2_instance.CNT = 2U;
    Rs485Service_Process();
    HOST_EXPECT(host_transmit_start_count == 1U);
}

static void HostTestSafeFailures(void)
{
    const uint8_t payload[] = {0x01U, 0x04U};
    Rs485ServiceDiagnostics diagnostics;

    HostInitializeService();
    host_tim2_instance.CNT = 10U;
    HOST_EXPECT(Rs485Service_QueueTransmit(payload, sizeof(payload)));
    HOST_EXPECT(!Rs485Service_QueueTransmit(payload, sizeof(payload)));
    host_transmit_start_result = HAL_ERROR;
    host_tim2_instance.CNT = 15U;
    Rs485Service_Process();
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(!Rs485Service_IsReady());
    host_transmit_start_result = HAL_OK;
    Rs485Service_Process();
    HOST_EXPECT(Rs485Service_IsReady());
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.transmit_start_failure_count == 1U);
    HOST_EXPECT(diagnostics.direction_safe_recovery_count == 1U);

    host_tim2_instance.CNT = 20U;
    HOST_EXPECT(Rs485Service_QueueTransmit(payload, sizeof(payload)));
    host_tim2_instance.CNT = 25U;
    Rs485Service_Process();
    HOST_EXPECT(host_direction_state == GPIO_PIN_SET);
    HAL_UART_ErrorCallback(&huart3);
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(!Rs485Service_IsReady());
    Rs485Service_Process();
    HOST_EXPECT(Rs485Service_IsReady());

    HAL_UART_ErrorCallback(&host_foreign_uart);
    HOST_EXPECT(Rs485Service_IsReady());
    HAL_UART_ErrorCallback(&huart3);
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(!Rs485Service_IsReady());
    Rs485Service_Process();
    HOST_EXPECT(Rs485Service_IsReady());
    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.uart_error_count == 2U);
    HOST_EXPECT(diagnostics.direction_safe_recovery_count == 2U);

    Rs485Service_Shutdown();
    HOST_EXPECT(host_direction_state == GPIO_PIN_RESET);
    HOST_EXPECT(!Rs485Service_IsReady());
}

static void HostTestInvalidAndSaturatingCounters(void)
{
    uint8_t payload[RS485_SERVICE_MAX_ADU_SIZE] = {0x01U};
    Rs485ServiceDiagnostics diagnostics;
    uint8_t repeat;

    HostInitializeService();

    for (repeat = 0U; repeat < 4U; repeat++)
    {
        HOST_EXPECT(!Rs485Service_QueueTransmit(NULL, 1U));
        HOST_EXPECT(!Rs485Service_QueueTransmit(payload, 0U));
        HOST_EXPECT(!Rs485Service_QueueTransmit(
            payload,
            RS485_SERVICE_MAX_ADU_SIZE + 1U
        ));
    }

    HOST_EXPECT(Rs485Service_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.invalid_transmit_request_count == 2U);
    HOST_EXPECT(Rs485Service_QueueTransmit(payload, sizeof(payload)));
    host_tim2_instance.CNT = RS485_SERVICE_DE_SETUP_US;
    Rs485Service_Process();
    HOST_EXPECT(host_transmitted_length == sizeof(payload));
    HOST_EXPECT(Rs485Service_StateToString(
        RS485_SERVICE_STATE_RECEIVE_ACTIVE
    )[0] == 'R');
    HOST_EXPECT(Rs485Service_StateToString((Rs485ServiceState)99)[0] == 'U');
}

int main(void)
{
    HostTestInitialization();
    HostTestReceiveRing();
    HostTestTransmitTimingAndCompletion();
    HostTestTimingWrap();
    HostTestSafeFailures();
    HostTestInvalidAndSaturatingCounters();

    (void)printf(
        "rs485_service_host_test assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
