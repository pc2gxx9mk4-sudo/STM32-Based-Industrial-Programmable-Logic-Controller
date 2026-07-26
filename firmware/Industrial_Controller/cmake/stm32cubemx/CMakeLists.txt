cmake_minimum_required(VERSION 3.22)
# Enable CMake support for ASM and C languages
enable_language(C ASM)

set(MX_FIRMWARE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

if(INDUSTRIAL_CUSTOM_BOARD)
    set(
        MX_GENERATED_CORE
        ${MX_FIRMWARE_ROOT}/board/stm32f446ve_custom/Core
    )
    if(NOT EXISTS ${MX_GENERATED_CORE}/Inc/main.h OR
       NOT EXISTS ${MX_GENERATED_CORE}/Src/dma.c)
        message(FATAL_ERROR
            "The STM32F446VET6 custom CubeMX profile is not generated. "
            "Follow docs/io/stm32f446ve-cubemx-checklist.md.")
    endif()
else()
    set(MX_GENERATED_CORE ${MX_FIRMWARE_ROOT}/Core)
endif()
# STM32CubeMX generated symbols (macros)
set(MX_Defines_Syms 
	USE_HAL_DRIVER 
	STM32F446xx
    $<$<CONFIG:Debug>:DEBUG>
)

# STM32CubeMX generated include paths
set(MX_Include_Dirs
    ${MX_GENERATED_CORE}/Inc
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc/Legacy
    ${MX_FIRMWARE_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include
    ${MX_FIRMWARE_ROOT}/Drivers/CMSIS/Include
)

# STM32CubeMX generated application sources
set(MX_Application_Src
    ${MX_FIRMWARE_ROOT}/Core/Src/main.c
    ${MX_GENERATED_CORE}/Src/gpio.c
    ${MX_GENERATED_CORE}/Src/adc.c
    ${MX_GENERATED_CORE}/Src/can.c
    ${MX_GENERATED_CORE}/Src/iwdg.c
    ${MX_GENERATED_CORE}/Src/spi.c
    ${MX_GENERATED_CORE}/Src/tim.c
    ${MX_GENERATED_CORE}/Src/usart.c
    ${MX_GENERATED_CORE}/Src/stm32f4xx_it.c
    ${MX_GENERATED_CORE}/Src/stm32f4xx_hal_msp.c
    ${MX_FIRMWARE_ROOT}/Core/Src/sysmem.c
    ${MX_FIRMWARE_ROOT}/Core/Src/syscalls.c
    ${MX_FIRMWARE_ROOT}/startup_stm32f446xx.s
)

if(INDUSTRIAL_CUSTOM_BOARD)
    list(APPEND MX_Application_Src
        ${MX_GENERATED_CORE}/Src/dma.c
    )
endif()

# STM32 HAL/LL Drivers
set(STM32_Drivers_Src
    ${MX_FIRMWARE_ROOT}/Core/Src/system_stm32f4xx.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_adc_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_rcc_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_flash_ramfunc.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_gpio.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_dma.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_pwr_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_cortex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_exti.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_can.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_iwdg.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_spi.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_tim_ex.c
    ${MX_FIRMWARE_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c
)

# Drivers Midllewares



# Link directories setup
set(MX_LINK_DIRS

)
# Project static libraries
set(MX_LINK_LIBS 
    STM32_Drivers
    ${TOOLCHAIN_LINK_LIBRARIES}
    
)
# Interface library for includes and symbols
add_library(stm32cubemx INTERFACE)
target_include_directories(stm32cubemx INTERFACE ${MX_Include_Dirs})
target_compile_definitions(stm32cubemx INTERFACE ${MX_Defines_Syms})

# Create STM32_Drivers static library
add_library(STM32_Drivers OBJECT)
target_sources(STM32_Drivers PRIVATE ${STM32_Drivers_Src})
target_link_libraries(STM32_Drivers PUBLIC stm32cubemx)


# Add STM32CubeMX generated application sources to the project
target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${MX_Application_Src})

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE ${MX_LINK_DIRS})

# Add libraries to the project
target_link_libraries(${CMAKE_PROJECT_NAME} ${MX_LINK_LIBS})

# Add the map file to the list of files to be removed with 'clean' target
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES ADDITIONAL_CLEAN_FILES ${CMAKE_PROJECT_NAME}.map)

# Validate that STM32CubeMX code is compatible with C standard
if((CMAKE_C_STANDARD EQUAL 90) OR (CMAKE_C_STANDARD EQUAL 99))
    message(ERROR "Generated code requires C11 or higher")
endif()
