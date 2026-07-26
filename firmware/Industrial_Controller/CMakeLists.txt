cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary.
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME Industrial_Controller)

# Enable compile commands to support tools such as clangd.
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

option(
    INDUSTRIAL_RELOCATED_APPLICATION
    "Link and configure the production application at 0x08010000"
    OFF
)

option(
    INDUSTRIAL_CUSTOM_BOARD
    "Build against the user-generated STM32F446VET6 custom-PCB profile"
    OFF
)

set(
    FIRMWARE_TRUST_CONFIG_DIR ""
    CACHE PATH
    "Absolute directory containing firmware_trust_store_config.h"
)

# Core project settings
project(${CMAKE_PROJECT_NAME})

message("Build type: ${CMAKE_BUILD_TYPE}")

# Enable CMake support for ASM and C languages.
enable_language(C ASM)

# Create the firmware executable.
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX-generated sources and libraries.
add_subdirectory(cmake/stm32cubemx)

# Add user-defined source files.
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    app/src/system_monitor.c
    app/src/controller_hardware_profile.c
    app/src/command_handler.c
    app/src/system_state_machine.c
    app/src/status_indicator.c
    app/src/fault_manager.c
    app/src/reset_diagnostics.c
    app/src/watchdog_manager.c
    app/src/digital_input_bank.c
    app/src/safety_input.c
    app/src/fault_history.c
    app/src/analog_input_bank.c
    app/src/analog_monitor.c
    app/src/digital_output_bank.c
    app/src/output_control.c
    app/src/pwm_control.c
    app/src/modbus_rtu_server.c
    app/src/modbus_register_map.c
    app/src/modbus_application.c
    app/src/persistent_configuration.c
    app/src/runtime_configuration.c
    app/src/persistent_fault_history.c
    app/src/persistent_operating_counters.c
    app/src/persistent_storage_scheduler.c
    app/src/boot_policy.c
    app/src/boot_metadata_store.c
    app/src/boot_image_authenticator.c
    app/src/boot_jump.c
    app/src/internal_flash_programmer.c
    app/src/recovery_image_storage.c
    app/src/bootloader_executor.c
    app/src/application_trial_monitor.c
    app/src/maintenance_authorization.c
    app/src/staged_image_storage.c
    app/src/firmware_update_coordinator.c
    app/src/firmware_trust_store.c
    app/src/signed_image_verifier.c

    security/src/sha256.c
    security/third_party/monocypher-4.0.3/monocypher.c
    security/third_party/monocypher-4.0.3/monocypher-ed25519.c

    app/src/can_control_lease.c
    app/src/can_addressing.c
    app/src/can_loopback_diagnostic.c
    app/src/can_protocol.c
    app/src/can_protocol_diagnostic.c
    app/src/can_dispatcher.c
    app/src/can_telemetry.c
    app/src/can_update_transport.c

    services/src/uart_console.c
    services/src/can_service.c
    services/src/rs485_service.c
    services/src/fram_device.c
    services/src/nor_flash_device.c
    services/src/storage_spi_bus.c
)

# Add user-defined include paths.
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    app/include
    services/include
    security/include
    security/third_party/monocypher-4.0.3
)

if(FIRMWARE_TRUST_CONFIG_DIR)
    if(NOT IS_ABSOLUTE "${FIRMWARE_TRUST_CONFIG_DIR}")
        message(FATAL_ERROR
            "FIRMWARE_TRUST_CONFIG_DIR must be an absolute path")
    endif()
    if(NOT EXISTS
       "${FIRMWARE_TRUST_CONFIG_DIR}/firmware_trust_store_config.h")
        message(FATAL_ERROR
            "FIRMWARE_TRUST_CONFIG_DIR does not contain "
            "firmware_trust_store_config.h")
    endif()
    target_include_directories(
        ${CMAKE_PROJECT_NAME}
        BEFORE PRIVATE
        "${FIRMWARE_TRUST_CONFIG_DIR}"
    )
endif()

# Add user-defined library search paths.
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
)

# Add project-wide compile definitions.
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    INDUSTRIAL_RELOCATED_APPLICATION=$<BOOL:${INDUSTRIAL_RELOCATED_APPLICATION}>
    INDUSTRIAL_CUSTOM_BOARD=$<BOOL:${INDUSTRIAL_CUSTOM_BOARD}>
)

if(INDUSTRIAL_RELOCATED_APPLICATION)
    if(NOT STM32_FLASH_ORIGIN STREQUAL "0x08010000" OR
       NOT STM32_FLASH_LENGTH STREQUAL "0x00070000")
        message(FATAL_ERROR
            "Relocated application requires STM32_FLASH_ORIGIN=0x08010000 "
            "and STM32_FLASH_LENGTH=0x00070000")
    endif()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        USER_VECT_TAB_ADDRESS
        VECT_TAB_OFFSET=0x00010000U
    )
else()
    if(NOT STM32_FLASH_ORIGIN STREQUAL "0x08000000" OR
       NOT STM32_FLASH_LENGTH STREQUAL "0x00080000")
        message(FATAL_ERROR
            "Direct application requires STM32_FLASH_ORIGIN=0x08000000 "
            "and STM32_FLASH_LENGTH=0x00080000")
    endif()
endif()

# Remove the incorrect libob.a dependency when C++ sources are present.
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Link the STM32CubeMX-generated library.
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
)
