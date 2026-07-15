/**
 * @file command_handler.h
 * @brief Processes user commands received from the diagnostic console.
 */

#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

/**
 * @brief Initializes the command handler module.
 *
 * Prints the supported command list to the diagnostic console.
 */
void CommandHandler_Init(void);

/**
 * @brief Processes one iteration of command input.
 *
 * This function is non-blocking and should be called repeatedly
 * from the main application loop.
 */
void CommandHandler_Process(void);


#endif /* COMMAND_HANDLER_H */