/**
 * @file command_handler.c
 * @brief Implements diagnostic console command processing.
 */

#include "command_handler.h"

#include "uart_console.h"

#include <stdint.h>

/**
 * @brief Prints the supported diagnostic commands.
 */
static void CommandHandler_PrintHelp(void)
{
    (void)UartConsole_Write(
        "COMMANDS: r=run, s=standby, ?=help\r\n"
    );
}

void CommandHandler_Init(void)
{
    CommandHandler_PrintHelp();
}

void CommandHandler_Process(void)
{
    uint8_t command = 0U;

    /*
     * TryReadByte is intentionally non-blocking. If no byte is available,
     * control returns immediately so other application work can continue.
     */
    if (!UartConsole_TryReadByte(&command))
    {
        return;
    }

    switch (command)
    {
        case 'r':
        case 'R':
            (void)UartConsole_Write(
                "COMMAND: run requested\r\n"
            );
            break;

        case 's':
        case 'S':
            (void)UartConsole_Write(
                "COMMAND: standby requested\r\n"
            );
            break;

        case '?':
            CommandHandler_PrintHelp();
            break;

        case '\r':
        case '\n':
            /* Ignore terminal line-ending characters. */
            break;

        default:
            (void)UartConsole_Write(
                "ERROR: unknown command\r\n"
            );
            break;
    }
}