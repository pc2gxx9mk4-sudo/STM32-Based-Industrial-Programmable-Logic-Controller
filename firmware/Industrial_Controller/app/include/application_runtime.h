/**
 * @file application_runtime.h
 * @brief Owns application startup and cooperative main-loop processing.
 */

#ifndef APPLICATION_RUNTIME_H
#define APPLICATION_RUNTIME_H

#include <stdbool.h>

/**
 * @brief Captures reset flags before HAL initialization can change them.
 */
void ApplicationRuntime_CaptureResetCause(void);

/**
 * @brief Initializes the application after every required MX init function.
 * @return True when the startup orchestration completed.
 */
bool ApplicationRuntime_Init(void);

/**
 * @brief Executes one bounded cooperative application iteration.
 */
void ApplicationRuntime_Process(void);

#endif /* APPLICATION_RUNTIME_H */
