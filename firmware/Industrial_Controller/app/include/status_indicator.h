/**
 * @file status_indicator.h
 * @brief Provides non-blocking visual indication of the system state.
 */

#ifndef STATUS_INDICATOR_H
#define STATUS_INDICATOR_H

/**
 * @brief Initializes the status indicator.
 *
 * The LED is placed into a known safe state and the internal
 * timing reference is initialized.
 */
void StatusIndicator_Init(void);

/**
 * @brief Updates the LED according to the current system state.
 *
 * This function is non-blocking and shall be called repeatedly
 * from the main application loop.
 */
void StatusIndicator_Process(void);

#endif /* STATUS_INDICATOR_H */
