/**
 * @file controller_hardware_profile.h
 * @brief Defines the selected board profile and its generated-hardware adapter.
 */

#ifndef CONTROLLER_HARDWARE_PROFILE_H
#define CONTROLLER_HARDWARE_PROFILE_H

#include "analog_input_bank.h"
#include "digital_input_bank.h"
#include "digital_output_bank.h"

#include <stdbool.h>
#include <stdint.h>

#ifndef INDUSTRIAL_CUSTOM_BOARD
#define INDUSTRIAL_CUSTOM_BOARD 0
#endif

#if ((INDUSTRIAL_CUSTOM_BOARD != 0) && \
     (INDUSTRIAL_CUSTOM_BOARD != 1))
#error "INDUSTRIAL_CUSTOM_BOARD must be exactly 0 or 1"
#endif

#if INDUSTRIAL_CUSTOM_BOARD
#define CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT   4U
#define CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT  2U
#define CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT    2U
#define CONTROLLER_HARDWARE_PWM_CHANNEL_COUNT     8U
#else
#define CONTROLLER_HARDWARE_DIGITAL_INPUT_COUNT   1U
#define CONTROLLER_HARDWARE_DIGITAL_OUTPUT_COUNT  1U
#define CONTROLLER_HARDWARE_ANALOG_INPUT_COUNT    1U
#define CONTROLLER_HARDWARE_PWM_CHANNEL_COUNT     4U
#endif

/** @brief Returns the stable English name of the selected board profile. */
const char *ControllerHardwareProfile_GetName(void);

/** @brief Reports whether the STM32F446VET6 custom-PCB profile is selected. */
bool ControllerHardwareProfile_IsCustomBoard(void);

/**
 * @brief Validates the CubeMX-generated peripheral configuration.
 *
 * This function must be called after every required MX_*_Init() function. It
 * is read-only and never repairs or reconfigures generated hardware.
 *
 * @return true when the generated configuration matches the selected profile.
 */
bool ControllerHardwareProfile_ValidateGeneratedConfiguration(void);

/** @brief Copies the selected digital-input GPIO and debounce configuration. */
bool ControllerHardwareProfile_GetDigitalInputConfiguration(
    DigitalInputBankConfiguration *configuration
);

/** @brief Copies the selected digital-output GPIO/driver configuration. */
bool ControllerHardwareProfile_GetDigitalOutputConfiguration(
    DigitalOutputBankConfiguration *configuration
);

/** @brief Copies the selected analog engineering configuration. */
bool ControllerHardwareProfile_GetAnalogInputConfiguration(
    AnalogInputBankConfiguration *configuration
);

/** @brief Reports whether RUNNING should auto-request development output zero. */
bool ControllerHardwareProfile_UsesAutomaticOutputRequest(void);

/** @brief Reports whether a physical maintenance/service input exists. */
bool ControllerHardwareProfile_HasServiceInput(void);

/**
 * @brief Reads the physical maintenance/service request.
 *
 * @param asserted Destination for the active request state.
 * @return true when the selected profile provides a valid sample.
 */
bool ControllerHardwareProfile_ReadServiceRequest(bool *asserted);

/** @brief Writes the active-high status indicator. */
void ControllerHardwareProfile_WriteStatusIndicator(bool active);

/** @brief Writes the active-high fault indicator when one is available. */
void ControllerHardwareProfile_WriteFaultIndicator(bool active);

#endif /* CONTROLLER_HARDWARE_PROFILE_H */
