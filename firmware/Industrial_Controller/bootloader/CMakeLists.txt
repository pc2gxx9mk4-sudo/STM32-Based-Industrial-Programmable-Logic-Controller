cmake_minimum_required(VERSION 3.22)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_PROJECT_NAME Industrial_Controller_Bootloader)

project(${CMAKE_PROJECT_NAME} C ASM)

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

set(FIRMWARE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(HAL_ROOT "${FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver")

if(INDUSTRIAL_CUSTOM_BOARD)
    set(
        GENERATED_CORE_ROOT
        "${FIRMWARE_ROOT}/board/stm32f446ve_custom/Core"
    )
    if(NOT EXISTS "${GENERATED_CORE_ROOT}/Inc/main.h")
        message(FATAL_ERROR
            "The STM32F446VET6 custom CubeMX profile is not generated. "
            "Follow docs/io/stm32f446ve-cubemx-checklist.md.")
    endif()
else()
    set(GENERATED_CORE_ROOT "${FIRMWARE_ROOT}/Core")
endif()

if(NOT STM32_FLASH_ORIGIN STREQUAL "0x08000000" OR
   NOT STM32_FLASH_LENGTH STREQUAL "0x00010000")
    message(FATAL_ERROR
        "Bootloader requires STM32_FLASH_ORIGIN=0x08000000 and "
        "STM32_FLASH_LENGTH=0x00010000")
endif()

add_executable(${CMAKE_PROJECT_NAME})

target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    src/main.c
    src/bootloader_target.c

    ${FIRMWARE_ROOT}/startup_stm32f446xx.s
    ${FIRMWARE_ROOT}/Core/Src/system_stm32f4xx.c
    ${GENERATED_CORE_ROOT}/Src/gpio.c
    ${GENERATED_CORE_ROOT}/Src/spi.c
    ${GENERATED_CORE_ROOT}/Src/stm32f4xx_hal_msp.c

    ${HAL_ROOT}/Src/stm32f4xx_hal.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_cortex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_flash.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_flash_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_flash_ramfunc.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_gpio.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_pwr.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_pwr_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_rcc.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_rcc_ex.c
    ${HAL_ROOT}/Src/stm32f4xx_hal_spi.c

    ${FIRMWARE_ROOT}/services/src/storage_spi_bus.c
    ${FIRMWARE_ROOT}/services/src/fram_device.c
    ${FIRMWARE_ROOT}/services/src/nor_flash_device.c

    ${FIRMWARE_ROOT}/app/src/staged_image_storage.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
    ${FIRMWARE_ROOT}/app/src/boot_metadata_store.c
    ${FIRMWARE_ROOT}/app/src/boot_image_authenticator.c
    ${FIRMWARE_ROOT}/app/src/boot_jump.c
    ${FIRMWARE_ROOT}/app/src/internal_flash_programmer.c
    ${FIRMWARE_ROOT}/app/src/recovery_image_storage.c
    ${FIRMWARE_ROOT}/app/src/bootloader_executor.c
    ${FIRMWARE_ROOT}/app/src/firmware_trust_store.c

    ${FIRMWARE_ROOT}/security/src/sha256.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher-ed25519.c
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    include
    ${GENERATED_CORE_ROOT}/Inc
    ${HAL_ROOT}/Inc
    ${HAL_ROOT}/Inc/Legacy
    ${FIRMWARE_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include
    ${FIRMWARE_ROOT}/Drivers/CMSIS/Include
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
    ${FIRMWARE_ROOT}/security/include
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3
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

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    USE_HAL_DRIVER
    STM32F446xx
    BOOTLOADER_BUILD=1
    INDUSTRIAL_CUSTOM_BOARD=$<BOOL:${INDUSTRIAL_CUSTOM_BOARD}>
)

target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

# STM32Cube HAL contains target-specific unused parameters. Keep warnings
# enabled for vendor code, and make warnings fatal only for bootloader-owned
# sources so upstream HAL warnings do not mask product-code regressions.
set_source_files_properties(
    src/main.c
    src/bootloader_target.c
    ${FIRMWARE_ROOT}/app/src/boot_image_authenticator.c
    ${FIRMWARE_ROOT}/app/src/boot_jump.c
    ${FIRMWARE_ROOT}/app/src/internal_flash_programmer.c
    ${FIRMWARE_ROOT}/app/src/recovery_image_storage.c
    ${FIRMWARE_ROOT}/app/src/bootloader_executor.c
    PROPERTIES COMPILE_OPTIONS "-Werror"
)
set_source_files_properties(
    ${HAL_ROOT}/Src/stm32f4xx_hal_flash_ex.c
    PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter"
)

target_link_libraries(${CMAKE_PROJECT_NAME} m)

set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
    ADDITIONAL_CLEAN_FILES "${CMAKE_PROJECT_NAME}.map"
)
