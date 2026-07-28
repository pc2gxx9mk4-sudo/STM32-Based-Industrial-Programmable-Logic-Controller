/**
 * @file rs485_service.h
 * @brief Provides bounded interrupt-driven half-duplex RS-485 transport.
 */

#ifndef RS485_SERVICE_H
#define RS485_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#define RS485_SERVICE_MAX_ADU_SIZE       256U
#define RS485_SERVICE_RX_EVENT_CAPACITY  32U
#define RS485_SERVICE_DE_SETUP_US        5U

/**
 * @brief One byte and its free-running microsecond arrival timestamp.
 */
typedef struct
{
    uint8_t byte;
    uint32_t timestamp_us;
} Rs485ReceiveEvent;

/**
 * @brief Public physical-service state.
 */
typedef enum
{
    RS485_SERVICE_STATE_NOT_INITIALIZED = 0,
    RS485_SERVICE_STATE_RECEIVE_ACTIVE,
    RS485_SERVICE_STATE_DRIVER_ENABLE_SETUP,
    RS485_SERVICE_STATE_TRANSMIT_ACTIVE,
    RS485_SERVICE_STATE_RECOVERY
} Rs485ServiceState;

/**
 * @brief Read-only service state and saturating counters.
 */
typedef struct
{
    bool initialized;
    bool ready;
    bool direction_asserted;
    Rs485ServiceState state;
    uint8_t receive_depth;
    uint16_t transmit_length;
    uint32_t received_byte_count;
    uint32_t delivered_byte_count;
    uint32_t receive_overflow_count;
    uint32_t receive_arm_failure_count;
    uint32_t invalid_transmit_request_count;
    uint32_t busy_transmit_request_count;
    uint32_t transmit_start_failure_count;
    uint32_t successful_transmit_count;
    uint32_t uart_error_count;
    uint32_t direction_safe_recovery_count;
} Rs485ServiceDiagnostics;

/**
 * @brief Starts TIM2 and arms USART3 reception with direction disabled.
 *
 * MX_GPIO_Init(), MX_TIM2_Init(), and MX_USART3_UART_Init() must have
 * completed using the frozen hardware profile before this call.
 */
bool Rs485Service_Init(void);

/**
 * @brief Advances non-blocking driver-enable and recovery states.
 */
void Rs485Service_Process(void);

/**
 * @brief Copies one ADU and starts the non-blocking direction sequence.
 *
 * @return true only after the complete ADU is retained by the service.
 */
bool Rs485Service_QueueTransmit(
    const uint8_t *data,
    uint16_t length
);

/**
 * @brief Retrieves one received byte event without blocking.
 */
bool Rs485Service_TryReceive(Rs485ReceiveEvent *event);

/**
 * @brief Consumes a latched RX-overflow notification and timestamp.
 */
bool Rs485Service_TakeReceiveOverflow(uint32_t *timestamp_us);

/**
 * @brief Returns the current TIM2 microsecond timestamp.
 */
uint32_t Rs485Service_GetTimeUs(void);

/**
 * @brief Handles the USART3 receive-complete callback.
 *
 * The application HAL callback must dispatch only USART3 to this function.
 */
void Rs485Service_HandleReceiveComplete(void);

/**
 * @brief Handles the USART3 transmission-complete callback.
 *
 * Direction is commanded Low synchronously in this callback.
 */
void Rs485Service_HandleTransmitComplete(void);

/**
 * @brief Handles a USART3 error callback and immediately disables the driver.
 */
void Rs485Service_HandleUartError(void);

/**
 * @brief Immediately disables the driver and stops service acceptance.
 */
void Rs485Service_Shutdown(void);

/**
 * @brief Reports whether the static HAL profile initialized successfully.
 */
bool Rs485Service_IsReady(void);

/**
 * @brief Copies current physical-service diagnostics.
 */
bool Rs485Service_GetDiagnostics(Rs485ServiceDiagnostics *diagnostics);

/**
 * @brief Converts a service state to stable English diagnostic text.
 */
const char *Rs485Service_StateToString(Rs485ServiceState state);

#endif /* RS485_SERVICE_H */
