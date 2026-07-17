cmake_minimum_required(VERSION 3.22)

project(industrial_controller_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(FIRMWARE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_executable(pwm_control_host_test
    pwm_control_host_test.c
    ${FIRMWARE_ROOT}/app/src/pwm_control.c
    ${FIRMWARE_ROOT}/app/src/system_state_machine.c
)

target_include_directories(pwm_control_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(pwm_control_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

enable_testing()
add_test(NAME pwm_control_host_test COMMAND pwm_control_host_test)

add_executable(digital_input_bank_host_test
    digital_input_bank_host_test.c
    ${FIRMWARE_ROOT}/app/src/digital_input_bank.c
)

target_include_directories(digital_input_bank_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(digital_input_bank_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(digital_input_bank_host_test PRIVATE
    DIGITAL_INPUT_BANK_TEST_COUNTER_MAX=2U
)

add_test(
    NAME digital_input_bank_host_test
    COMMAND digital_input_bank_host_test
)

add_executable(safety_input_host_test
    safety_input_host_test.c
    ${FIRMWARE_ROOT}/app/src/digital_input_bank.c
    ${FIRMWARE_ROOT}/app/src/safety_input.c
)

target_include_directories(safety_input_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(safety_input_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME safety_input_host_test COMMAND safety_input_host_test)

add_executable(can_telemetry_host_test
    can_telemetry_host_test.c
    ${FIRMWARE_ROOT}/app/src/can_telemetry.c
)

target_include_directories(can_telemetry_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(can_telemetry_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME can_telemetry_host_test COMMAND can_telemetry_host_test)

add_executable(can_service_host_test
    can_service_host_test.c
    ${FIRMWARE_ROOT}/services/src/can_service.c
)

target_include_directories(can_service_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(can_service_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(can_service_host_test PRIVATE
    CAN_SERVICE_TEST_COUNTER_MAX=2U
)

add_test(NAME can_service_host_test COMMAND can_service_host_test)

add_executable(can_protocol_host_test
    can_protocol_host_test.c
    ${FIRMWARE_ROOT}/app/src/can_protocol.c
)

target_include_directories(can_protocol_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(can_protocol_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME can_protocol_host_test COMMAND can_protocol_host_test)
