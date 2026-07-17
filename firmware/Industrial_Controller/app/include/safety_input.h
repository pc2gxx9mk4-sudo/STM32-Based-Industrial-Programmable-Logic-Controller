/**
 * @file safety_input.h
 * @brief Provides debounced monitoring of the hardware safety input.
 */

#ifndef SAFETY_INPUT_H
#define SAFETY_INPUT_H

#include <stdbool.h>

/**
 * @brief Initializes the safety-input monitoring state.
 *
 * This function records the initial GPIO level and prepares the
 * non-blocking debounce logic.
 *
 * @return true when the input bank initialized successfully; otherwise false.
 */
bool SafetyInput_Init(void);

/**
 * @brief Samples and processes the safety input.
 *
 * This function must be called repeatedly from the main application loop.
 * When the input remains active for the configured debounce interval,
 * the module activates the safety-input fault through FaultManager.
 */
void SafetyInput_Process(void);

/**
 * @brief Returns the current debounced safety-input state.
 *
 * An unavailable or invalid input is reported active as a fail-safe policy.
 *
 * @return true if the safety input is active or unavailable; otherwise false.
 */
bool SafetyInput_IsActive(void);

#endif /* SAFETY_INPUT_H */
