/**
 * @file rs485_service.c
 * @brief Implements fail-safe USART3 RS-485 direction and byte transport.
 */

#include "rs485_service.h"

#include "main.h"
#include "tim.h"
#include "usart.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RS485_SERVICE_RX_EVENT_MASK \
    (RS485_SERVICE_RX_EVENT_CAPACITY - 1U)

#ifdef RS485_SERVICE_TEST_COUNTER_MAX
#define RS485_SERVICE_COUNTER_MAX RS485_SERVICE_TEST_COUNTER_MAX
#else
#define RS485_SERVICE_COUNTER_MAX UINT32_MAX
#endif

static Rs485ReceiveEvent receive_events[RS485_SERVICE_RX_EVENT_CAPACITY];
static uint8_t transmit_buffer[RS485_SERVICE_MAX_ADU_SIZE];
static uint8_t receive_staging_byte;

static volatile uint8_t receive_head;
static volatile uint8_t receive_tail;
static volatile bool receive_overflow_pending;
static volatile uint32_t receive_overflow_timestamp_us;
static volatile bool service_initialized;
static volatile bool service_ready;
static volatile bool direction_asserted;
static volatile Rs485ServiceState service_state;
static volatile uint16_t transmit_length;
static volatile uint32_t driver_enable_timestamp_us;

static volatile uint32_t received_byte_count;
static volatile uint32_t delivered_byte_count;
static volatile uint32_t receive_overflow_count;
static volatile uint32_t receive_arm_failure_count;
static volatile uint32_t invalid_transmit_request_count;
static volatile uint32_t busy_transmit_request_count;
static volatile uint32_t transmit_start_failure_count;
static volatile uint32_t successful_transmit_count;
static volatile uint32_t uart_error_count;
static volatile uint32_t direction_safe_recovery_count;

_Static_assert(
    (RS485_SERVICE_RX_EVENT_CAPACITY > 0U) &&
    ((RS485_SERVICE_RX_EVENT_CAPACITY &
      (RS485_SERVICE_RX_EVENT_CAPACITY - 1U)) == 0U),
    "RS-485 RX capacity must be a nonzero power of two"
);

_Static_assert(
    RS485_SERVICE_RX_EVENT_CAPACITY <= 128U,
    "SPSC index arithmetic requires capacity at most 128"
);

_Static_assert(
    RS485_SERVICE_MAX_ADU_SIZE == 256U,
    "Modbus RTU ADU capacity must remain 256 bytes"
);

static void Rs485Service_IncrementCounter(
    volatile uint32_t *counter
)
{
    if ((counter != NULL) && (*counter < RS485_SERVICE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static uint32_t Rs485Service_EnterCritical(void)
{
    const uint32_t previous_mask = __get_PRIMASK();

    __disable_irq();
    return previous_mask;
}

static void Rs485Service_ExitCritical(uint32_t previous_mask)
{
    if (previous_mask == 0U)
    {
        __enable_irq();
    }
}

static void Rs485Service_CommandReceiveDirection(void)
{
    HAL_GPIO_WritePin(
        RS485_DE_RE_GPIO_Port,
        RS485_DE_RE_Pin,
        GPIO_PIN_RESET
    );
    direction_asserted = false;
}

static void Rs485Service_CommandTransmitDirection(void)
{
    HAL_GPIO_WritePin(
        RS485_DE_RE_GPIO_Port,
        RS485_DE_RE_Pin,
        GPIO_PIN_SET
    );
    direction_asserted = true;
}

static bool Rs485Service_IsGeneratedProfileValid(void)
{
    return
        (huart3.Instance != NULL) &&
        (huart3.Init.BaudRate == 38400U) &&
        (huart3.Init.WordLength == UART_WORDLENGTH_9B) &&
        (huart3.Init.StopBits == UART_STOPBITS_1) &&
        (huart3.Init.Parity == UART_PARITY_EVEN) &&
        (huart3.Init.Mode == UART_MODE_TX_RX) &&
        (huart3.Init.HwFlowCtl == UART_HWCONTROL_NONE) &&
        (huart3.Init.OverSampling == UART_OVERSAMPLING_16) &&
        (htim2.Instance != NULL) &&
        (htim2.Init.Prescaler == 83U) &&
        (htim2.Init.CounterMode == TIM_COUNTERMODE_UP) &&
        (htim2.Init.Period == UINT32_MAX) &&
        (htim2.Init.ClockDivision == TIM_CLOCKDIVISION_DIV1);
}

static bool Rs485Service_ArmReceive(void)
{
    if (HAL_UART_Receive_IT(
            &huart3,
            &receive_staging_byte,
            1U) != HAL_OK)
    {
        Rs485Service_IncrementCounter(&receive_arm_failure_count);
        service_ready = false;
        service_state = RS485_SERVICE_STATE_RECOVERY;
        Rs485Service_CommandReceiveDirection();
        return false;
    }

    service_ready = true;
    service_state = RS485_SERVICE_STATE_RECEIVE_ACTIVE;
    return true;
}

static void Rs485Service_ResetState(void)
{
    (void)memset(receive_events, 0, sizeof(receive_events));
    (void)memset(transmit_buffer, 0, sizeof(transmit_buffer));
    receive_staging_byte = 0U;
    receive_head = 0U;
    receive_tail = 0U;
    receive_overflow_pending = false;
    receive_overflow_timestamp_us = 0U;
    service_initialized = false;
    service_ready = false;
    direction_asserted = false;
    service_state = RS485_SERVICE_STATE_NOT_INITIALIZED;
    transmit_length = 0U;
    driver_enable_timestamp_us = 0U;
    received_byte_count = 0U;
    delivered_byte_count = 0U;
    receive_overflow_count = 0U;
    receive_arm_failure_count = 0U;
    invalid_transmit_request_count = 0U;
    busy_transmit_request_count = 0U;
    transmit_start_failure_count = 0U;
    successful_transmit_count = 0U;
    uart_error_count = 0U;
    direction_safe_recovery_count = 0U;
}

bool Rs485Service_Init(void)
{
    Rs485Service_ResetState();
    Rs485Service_CommandReceiveDirection();

    if (!Rs485Service_IsGeneratedProfileValid())
    {
        return false;
    }

    if (HAL_TIM_Base_Start(&htim2) != HAL_OK)
    {
        return false;
    }

    service_initialized = true;

    if (!Rs485Service_ArmReceive())
    {
        service_initialized = false;
        service_state = RS485_SERVICE_STATE_NOT_INITIALIZED;
        return false;
    }

    return true;
}

void Rs485Service_Process(void)
{
    if (!service_initialized)
    {
        return;
    }

    if (service_state == RS485_SERVICE_STATE_DRIVER_ENABLE_SETUP)
    {
        if ((uint32_t)(Rs485Service_GetTimeUs() -
                       driver_enable_timestamp_us) <
            RS485_SERVICE_DE_SETUP_US)
        {
            return;
        }

        if (HAL_UART_Transmit_IT(
                &huart3,
                transmit_buffer,
                transmit_length) == HAL_OK)
        {
            service_state = RS485_SERVICE_STATE_TRANSMIT_ACTIVE;
            return;
        }

        Rs485Service_IncrementCounter(&transmit_start_failure_count);
        Rs485Service_IncrementCounter(&direction_safe_recovery_count);
        transmit_length = 0U;
        service_ready = false;
        service_state = RS485_SERVICE_STATE_RECOVERY;
        Rs485Service_CommandReceiveDirection();
        return;
    }

    if (service_state == RS485_SERVICE_STATE_RECOVERY)
    {
        Rs485Service_CommandReceiveDirection();
        (void)Rs485Service_ArmReceive();
    }
}

bool Rs485Service_QueueTransmit(
    const uint8_t *data,
    uint16_t length
)
{
    if ((data == NULL) ||
        (length == 0U) ||
        (length > RS485_SERVICE_MAX_ADU_SIZE))
    {
        Rs485Service_IncrementCounter(
            &invalid_transmit_request_count
        );
        return false;
    }

    if (!service_ready ||
        (service_state != RS485_SERVICE_STATE_RECEIVE_ACTIVE))
    {
        Rs485Service_IncrementCounter(&busy_transmit_request_count);
        return false;
    }

    if (HAL_UART_AbortReceive(&huart3) != HAL_OK)
    {
        Rs485Service_IncrementCounter(&direction_safe_recovery_count);
        service_ready = false;
        service_state = RS485_SERVICE_STATE_RECOVERY;
        Rs485Service_CommandReceiveDirection();
        return false;
    }

    (void)memcpy(transmit_buffer, data, length);
    transmit_length = length;
    service_state = RS485_SERVICE_STATE_DRIVER_ENABLE_SETUP;
    driver_enable_timestamp_us = Rs485Service_GetTimeUs();
    Rs485Service_CommandTransmitDirection();
    return true;
}

bool Rs485Service_TryReceive(Rs485ReceiveEvent *event)
{
    uint8_t tail;

    if (event == NULL)
    {
        return false;
    }

    tail = receive_tail;

    if (tail == receive_head)
    {
        return false;
    }

    *event = receive_events[tail & RS485_SERVICE_RX_EVENT_MASK];
    receive_tail = (uint8_t)(tail + 1U);
    Rs485Service_IncrementCounter(&delivered_byte_count);
    return true;
}

bool Rs485Service_TakeReceiveOverflow(uint32_t *timestamp_us)
{
    uint32_t previous_mask;

    if (timestamp_us == NULL)
    {
        return false;
    }

    previous_mask = Rs485Service_EnterCritical();

    if (!receive_overflow_pending)
    {
        Rs485Service_ExitCritical(previous_mask);
        return false;
    }

    *timestamp_us = receive_overflow_timestamp_us;
    receive_overflow_pending = false;
    Rs485Service_ExitCritical(previous_mask);
    return true;
}

uint32_t Rs485Service_GetTimeUs(void)
{
    if (!service_initialized || (htim2.Instance == NULL))
    {
        return 0U;
    }

    return __HAL_TIM_GET_COUNTER(&htim2);
}

void Rs485Service_HandleReceiveComplete(void)
{
    const uint32_t timestamp_us = Rs485Service_GetTimeUs();
    const uint8_t head = receive_head;

    if (!service_initialized ||
        (service_state != RS485_SERVICE_STATE_RECEIVE_ACTIVE))
    {
        return;
    }

    Rs485Service_IncrementCounter(&received_byte_count);

    if (receive_overflow_pending)
    {
        Rs485Service_IncrementCounter(&receive_overflow_count);
    }
    else if ((uint8_t)(head - receive_tail) >=
        RS485_SERVICE_RX_EVENT_CAPACITY)
    {
        receive_overflow_pending = true;
        receive_overflow_timestamp_us = timestamp_us;
        Rs485Service_IncrementCounter(&receive_overflow_count);
    }
    else
    {
        receive_events[head & RS485_SERVICE_RX_EVENT_MASK].byte =
            receive_staging_byte;
        receive_events[head & RS485_SERVICE_RX_EVENT_MASK].timestamp_us =
            timestamp_us;
        receive_head = (uint8_t)(head + 1U);
    }

    (void)Rs485Service_ArmReceive();
}

void Rs485Service_HandleTransmitComplete(void)
{
    if (!service_initialized ||
        (service_state != RS485_SERVICE_STATE_TRANSMIT_ACTIVE))
    {
        Rs485Service_CommandReceiveDirection();
        return;
    }

    Rs485Service_CommandReceiveDirection();
    transmit_length = 0U;
    service_ready = false;
    service_state = RS485_SERVICE_STATE_RECOVERY;
    Rs485Service_IncrementCounter(&successful_transmit_count);
}

void Rs485Service_HandleUartError(void)
{
    if (!service_initialized)
    {
        Rs485Service_CommandReceiveDirection();
        return;
    }

    Rs485Service_CommandReceiveDirection();
    transmit_length = 0U;
    service_ready = false;
    service_state = RS485_SERVICE_STATE_RECOVERY;
    Rs485Service_IncrementCounter(&uart_error_count);
    Rs485Service_IncrementCounter(&direction_safe_recovery_count);
}

void Rs485Service_Shutdown(void)
{
    Rs485Service_CommandReceiveDirection();
    service_ready = false;
    service_initialized = false;
    service_state = RS485_SERVICE_STATE_NOT_INITIALIZED;
    transmit_length = 0U;
}

bool Rs485Service_IsReady(void)
{
    return service_ready;
}

bool Rs485Service_GetDiagnostics(Rs485ServiceDiagnostics *diagnostics)
{
    uint32_t previous_mask;

    if (diagnostics == NULL)
    {
        return false;
    }

    previous_mask = Rs485Service_EnterCritical();
    diagnostics->initialized = service_initialized;
    diagnostics->ready = service_ready;
    diagnostics->direction_asserted = direction_asserted;
    diagnostics->state = service_state;
    diagnostics->receive_depth = (uint8_t)(receive_head - receive_tail);
    diagnostics->transmit_length = transmit_length;
    diagnostics->received_byte_count = received_byte_count;
    diagnostics->delivered_byte_count = delivered_byte_count;
    diagnostics->receive_overflow_count = receive_overflow_count;
    diagnostics->receive_arm_failure_count = receive_arm_failure_count;
    diagnostics->invalid_transmit_request_count =
        invalid_transmit_request_count;
    diagnostics->busy_transmit_request_count = busy_transmit_request_count;
    diagnostics->transmit_start_failure_count =
        transmit_start_failure_count;
    diagnostics->successful_transmit_count = successful_transmit_count;
    diagnostics->uart_error_count = uart_error_count;
    diagnostics->direction_safe_recovery_count =
        direction_safe_recovery_count;
    Rs485Service_ExitCritical(previous_mask);
    return true;
}

const char *Rs485Service_StateToString(Rs485ServiceState state)
{
    switch (state)
    {
        case RS485_SERVICE_STATE_NOT_INITIALIZED:
            return "NOT_INITIALIZED";

        case RS485_SERVICE_STATE_RECEIVE_ACTIVE:
            return "RECEIVE_ACTIVE";

        case RS485_SERVICE_STATE_DRIVER_ENABLE_SETUP:
            return "DRIVER_ENABLE_SETUP";

        case RS485_SERVICE_STATE_TRANSMIT_ACTIVE:
            return "TRANSMIT_ACTIVE";

        case RS485_SERVICE_STATE_RECOVERY:
            return "RECOVERY";

        default:
            return "UNKNOWN";
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart3)
    {
        Rs485Service_HandleReceiveComplete();
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart3)
    {
        Rs485Service_HandleTransmitComplete();
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart3)
    {
        Rs485Service_HandleUartError();
    }
}
