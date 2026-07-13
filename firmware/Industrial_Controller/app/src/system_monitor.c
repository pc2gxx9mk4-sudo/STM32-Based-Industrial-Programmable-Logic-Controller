#include "system_monitor.h"

#include "main.h"
#include "usart.h"

#include <stdint.h>
#include <string.h>

#define HEARTBEAT_PERIOD_MS 500U

static uint32_t last_heartbeat_ms = 0U;

static void SystemMonitor_SendMessage(const char *message)
{
    const size_t length = strlen(message);

    (void)HAL_UART_Transmit(
        &huart2,
        (const uint8_t *)message,
        (uint16_t)length,
        100U
    );
}

void SystemMonitor_Init(void)
{
    last_heartbeat_ms = HAL_GetTick();

    SystemMonitor_SendMessage(
        "BOOT: Industrial Controller initialized\r\n"
    );
}

void SystemMonitor_Process(void)
{
    const uint32_t current_time_ms = HAL_GetTick();

    if ((uint32_t)(current_time_ms - last_heartbeat_ms)
        >= HEARTBEAT_PERIOD_MS)
    {
        last_heartbeat_ms = current_time_ms;

        HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
        SystemMonitor_SendMessage("STATUS: alive\r\n");
    }
}