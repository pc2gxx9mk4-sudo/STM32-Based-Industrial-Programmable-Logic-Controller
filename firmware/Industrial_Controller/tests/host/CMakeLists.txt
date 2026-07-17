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
