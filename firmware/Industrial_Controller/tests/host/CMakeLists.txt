cmake_minimum_required(VERSION 3.22)

project(industrial_controller_host_tests C)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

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

add_test(
    NAME application_runtime_structure_test
    COMMAND
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/application_runtime_structure_test.py
)

add_executable(pwm_control_custom_host_test
    pwm_control_custom_host_test.c
    ${FIRMWARE_ROOT}/app/src/pwm_control.c
    ${FIRMWARE_ROOT}/app/src/system_state_machine.c
)

target_include_directories(pwm_control_custom_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_definitions(pwm_control_custom_host_test PRIVATE
    INDUSTRIAL_CUSTOM_BOARD=1
)

target_compile_options(pwm_control_custom_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME pwm_control_custom_host_test
    COMMAND pwm_control_custom_host_test
)

add_executable(controller_hardware_profile_custom_host_test
    controller_hardware_profile_custom_host_test.c
    ${FIRMWARE_ROOT}/app/src/controller_hardware_profile.c
)

target_include_directories(
    controller_hardware_profile_custom_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_definitions(
    controller_hardware_profile_custom_host_test PRIVATE
    INDUSTRIAL_CUSTOM_BOARD=1
)

target_compile_options(
    controller_hardware_profile_custom_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME controller_hardware_profile_custom_host_test
    COMMAND controller_hardware_profile_custom_host_test
)

add_executable(maintenance_authorization_host_test
    maintenance_authorization_host_test.c
    ${FIRMWARE_ROOT}/app/src/maintenance_authorization.c
)

target_include_directories(maintenance_authorization_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(maintenance_authorization_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(maintenance_authorization_host_test PRIVATE
    MAINTENANCE_AUTHORIZATION_TEST_COUNTER_MAX=2U
)

add_test(
    NAME maintenance_authorization_host_test
    COMMAND maintenance_authorization_host_test
)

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

add_executable(analog_input_bank_host_test
    analog_input_bank_host_test.c
    ${FIRMWARE_ROOT}/app/src/analog_input_bank.c
)

target_include_directories(analog_input_bank_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(analog_input_bank_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(analog_input_bank_host_test PRIVATE
    ANALOG_INPUT_BANK_TEST_COUNTER_MAX=2U
)

add_test(
    NAME analog_input_bank_host_test
    COMMAND analog_input_bank_host_test
)

add_executable(analog_monitor_host_test
    analog_monitor_host_test.c
    ${FIRMWARE_ROOT}/app/src/analog_input_bank.c
    ${FIRMWARE_ROOT}/app/src/analog_monitor.c
)

target_include_directories(analog_monitor_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(analog_monitor_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(analog_monitor_host_test PRIVATE
    ANALOG_MONITOR_TEST_COUNTER_MAX=2U
)

add_test(NAME analog_monitor_host_test COMMAND analog_monitor_host_test)

add_executable(analog_monitor_custom_host_test
    analog_monitor_custom_host_test.c
    ${FIRMWARE_ROOT}/app/src/analog_input_bank.c
    ${FIRMWARE_ROOT}/app/src/analog_monitor.c
)

target_include_directories(analog_monitor_custom_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_definitions(analog_monitor_custom_host_test PRIVATE
    ANALOG_MONITOR_TEST_COUNTER_MAX=2U
    INDUSTRIAL_CUSTOM_BOARD=1
)

target_compile_options(analog_monitor_custom_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME analog_monitor_custom_host_test
    COMMAND analog_monitor_custom_host_test
)

add_executable(runtime_configuration_host_test
    runtime_configuration_host_test.c
    ${FIRMWARE_ROOT}/app/src/can_addressing.c
    ${FIRMWARE_ROOT}/app/src/runtime_configuration.c
)

target_include_directories(runtime_configuration_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(runtime_configuration_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(runtime_configuration_host_test PRIVATE
    RUNTIME_CONFIGURATION_TEST_COUNTER_MAX=2U
)

add_test(
    NAME runtime_configuration_host_test
    COMMAND runtime_configuration_host_test
)

add_executable(digital_output_bank_host_test
    digital_output_bank_host_test.c
    ${FIRMWARE_ROOT}/app/src/digital_output_bank.c
)

target_include_directories(digital_output_bank_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(digital_output_bank_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(digital_output_bank_host_test PRIVATE
    DIGITAL_OUTPUT_BANK_TEST_COUNTER_MAX=2U
)

add_test(
    NAME digital_output_bank_host_test
    COMMAND digital_output_bank_host_test
)

add_executable(output_control_host_test
    output_control_host_test.c
    ${FIRMWARE_ROOT}/app/src/digital_output_bank.c
    ${FIRMWARE_ROOT}/app/src/output_control.c
)

target_include_directories(output_control_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(output_control_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME output_control_host_test COMMAND output_control_host_test)

add_executable(output_control_custom_host_test
    output_control_custom_host_test.c
    ${FIRMWARE_ROOT}/app/src/digital_output_bank.c
    ${FIRMWARE_ROOT}/app/src/output_control.c
)

target_include_directories(output_control_custom_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_definitions(output_control_custom_host_test PRIVATE
    INDUSTRIAL_CUSTOM_BOARD=1
)

target_compile_options(output_control_custom_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME output_control_custom_host_test
    COMMAND output_control_custom_host_test
)

add_executable(status_indicator_host_test
    status_indicator_host_test.c
    ${FIRMWARE_ROOT}/app/src/status_indicator.c
)

target_include_directories(status_indicator_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
)

target_compile_definitions(status_indicator_host_test PRIVATE
    INDUSTRIAL_CUSTOM_BOARD=1
)

target_compile_options(status_indicator_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME status_indicator_host_test COMMAND status_indicator_host_test)

add_executable(fault_manager_output_host_test
    fault_manager_output_host_test.c
    ${FIRMWARE_ROOT}/app/src/fault_manager.c
)

target_include_directories(fault_manager_output_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(fault_manager_output_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME fault_manager_output_host_test
    COMMAND fault_manager_output_host_test
)

add_executable(can_telemetry_host_test
    can_telemetry_host_test.c
    ${FIRMWARE_ROOT}/app/src/can_addressing.c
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
    ${FIRMWARE_ROOT}/app/src/can_addressing.c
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

add_executable(modbus_rtu_server_host_test
    modbus_rtu_server_host_test.c
    ${FIRMWARE_ROOT}/app/src/modbus_rtu_server.c
)

target_include_directories(modbus_rtu_server_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(modbus_rtu_server_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(modbus_rtu_server_host_test PRIVATE
    MODBUS_RTU_TEST_COUNTER_MAX=2U
)

add_test(
    NAME modbus_rtu_server_host_test
    COMMAND modbus_rtu_server_host_test
)

add_executable(modbus_register_map_host_test
    modbus_register_map_host_test.c
    ${FIRMWARE_ROOT}/app/src/modbus_register_map.c
)

target_include_directories(modbus_register_map_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(modbus_register_map_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME modbus_register_map_host_test
    COMMAND modbus_register_map_host_test
)

add_executable(rs485_service_host_test
    rs485_service_host_test.c
    ${FIRMWARE_ROOT}/services/src/rs485_service.c
)

target_include_directories(rs485_service_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes/rs485
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(rs485_service_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(rs485_service_host_test PRIVATE
    RS485_SERVICE_TEST_COUNTER_MAX=2U
)

add_test(NAME rs485_service_host_test COMMAND rs485_service_host_test)

add_executable(modbus_application_host_test
    modbus_application_host_test.c
    ${FIRMWARE_ROOT}/app/src/modbus_application.c
    ${FIRMWARE_ROOT}/app/src/modbus_rtu_server.c
)

target_include_directories(modbus_application_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(modbus_application_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME modbus_application_host_test
    COMMAND modbus_application_host_test
)

add_executable(fram_device_host_test
    fram_device_host_test.c
    ${FIRMWARE_ROOT}/services/src/fram_device.c
)

target_include_directories(fram_device_host_test PRIVATE
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(fram_device_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(fram_device_host_test PRIVATE
    FRAM_DEVICE_COUNTER_MAX=2U
)

add_test(NAME fram_device_host_test COMMAND fram_device_host_test)

add_executable(persistent_configuration_host_test
    persistent_configuration_host_test.c
    ${FIRMWARE_ROOT}/app/src/persistent_configuration.c
)

target_include_directories(persistent_configuration_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(persistent_configuration_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(persistent_configuration_host_test PRIVATE
    PERSISTENT_CONFIGURATION_COUNTER_MAX=2U
)

add_test(
    NAME persistent_configuration_host_test
    COMMAND persistent_configuration_host_test
)

add_executable(storage_spi_bus_host_test
    storage_spi_bus_host_test.c
    ${FIRMWARE_ROOT}/services/src/storage_spi_bus.c
)

target_include_directories(storage_spi_bus_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes/storage
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(storage_spi_bus_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(storage_spi_bus_host_test PRIVATE
    STORAGE_SPI_BUS_COUNTER_MAX=2U
)

add_test(NAME storage_spi_bus_host_test COMMAND storage_spi_bus_host_test)

add_executable(nor_flash_device_host_test
    nor_flash_device_host_test.c
    ${FIRMWARE_ROOT}/services/src/nor_flash_device.c
)

target_include_directories(nor_flash_device_host_test PRIVATE
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(nor_flash_device_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(nor_flash_device_host_test PRIVATE
    NOR_FLASH_DEVICE_COUNTER_MAX=2U
)

add_test(NAME nor_flash_device_host_test COMMAND nor_flash_device_host_test)

add_executable(staged_image_storage_host_test
    staged_image_storage_host_test.c
    ${FIRMWARE_ROOT}/app/src/staged_image_storage.c
)

target_include_directories(staged_image_storage_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(staged_image_storage_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(staged_image_storage_host_test PRIVATE
    STAGED_IMAGE_STORAGE_COUNTER_MAX=2U
)

add_test(
    NAME staged_image_storage_host_test
    COMMAND staged_image_storage_host_test
)

add_executable(firmware_update_coordinator_host_test
    firmware_update_coordinator_host_test.c
    ${FIRMWARE_ROOT}/app/src/firmware_update_coordinator.c
)

target_include_directories(firmware_update_coordinator_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(firmware_update_coordinator_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(firmware_update_coordinator_host_test PRIVATE
    FIRMWARE_UPDATE_COUNTER_MAX=4U
)

add_test(
    NAME firmware_update_coordinator_host_test
    COMMAND firmware_update_coordinator_host_test
)

add_executable(can_update_transport_host_test
    can_update_transport_host_test.c
    ${FIRMWARE_ROOT}/app/src/can_addressing.c
    ${FIRMWARE_ROOT}/app/src/can_update_transport.c
)

target_include_directories(can_update_transport_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(can_update_transport_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(can_update_transport_host_test PRIVATE
    CAN_UPDATE_COUNTER_MAX=100U
)

add_test(
    NAME can_update_transport_host_test
    COMMAND can_update_transport_host_test
)

add_executable(fault_history_host_test
    fault_history_host_test.c
    ${FIRMWARE_ROOT}/app/src/fault_history.c
)

target_include_directories(fault_history_host_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes/fault_history
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(fault_history_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME fault_history_host_test COMMAND fault_history_host_test)

add_executable(persistent_fault_history_host_test
    persistent_fault_history_host_test.c
    ${FIRMWARE_ROOT}/app/src/persistent_fault_history.c
)

target_include_directories(persistent_fault_history_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(persistent_fault_history_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(persistent_fault_history_host_test PRIVATE
    PERSISTENT_FAULT_HISTORY_COUNTER_MAX=2U
)

add_test(
    NAME persistent_fault_history_host_test
    COMMAND persistent_fault_history_host_test
)

add_executable(persistent_operating_counters_host_test
    persistent_operating_counters_host_test.c
    ${FIRMWARE_ROOT}/app/src/persistent_operating_counters.c
)

target_include_directories(persistent_operating_counters_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(persistent_operating_counters_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME persistent_operating_counters_host_test
    COMMAND persistent_operating_counters_host_test
)

add_executable(persistent_storage_scheduler_host_test
    persistent_storage_scheduler_host_test.c
    ${FIRMWARE_ROOT}/app/src/persistent_storage_scheduler.c
)

target_include_directories(persistent_storage_scheduler_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(persistent_storage_scheduler_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME persistent_storage_scheduler_host_test
    COMMAND persistent_storage_scheduler_host_test
)

set(CAN_UPDATE_TOOL_ROOT "${FIRMWARE_ROOT}/../../tools/can_update")

add_test(
    NAME can_update_client_host_test
    COMMAND
        ${CMAKE_COMMAND} -E env
        "PYTHONPATH=${CAN_UPDATE_TOOL_ROOT}"
        ${Python3_EXECUTABLE} -m unittest discover
        -s "${CAN_UPDATE_TOOL_ROOT}/tests"
        -t "${CAN_UPDATE_TOOL_ROOT}"
        -v
)

set(FACTORY_PROVISION_TOOL_ROOT
    "${FIRMWARE_ROOT}/../../tools/factory_provision")

add_test(
    NAME factory_provisioning_host_test
    COMMAND
        ${CMAKE_COMMAND} -E env
        "PYTHONPATH=${FACTORY_PROVISION_TOOL_ROOT}"
        ${Python3_EXECUTABLE} -m unittest discover
        -s "${FACTORY_PROVISION_TOOL_ROOT}/tests"
        -t "${FACTORY_PROVISION_TOOL_ROOT}"
        -v
)

add_executable(firmware_trust_store_host_test
    firmware_trust_store_host_test.c
    ${FIRMWARE_ROOT}/app/src/firmware_trust_store.c
)

target_include_directories(firmware_trust_store_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(firmware_trust_store_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME firmware_trust_store_host_test
    COMMAND firmware_trust_store_host_test
)

add_executable(sha256_host_test
    sha256_host_test.c
    ${FIRMWARE_ROOT}/security/src/sha256.c
)

target_include_directories(sha256_host_test PRIVATE
    ${FIRMWARE_ROOT}/security/include
)

target_compile_options(sha256_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME sha256_host_test COMMAND sha256_host_test)

add_executable(signed_image_verifier_host_test
    signed_image_verifier_host_test.c
    ${FIRMWARE_ROOT}/app/src/signed_image_verifier.c
    ${FIRMWARE_ROOT}/security/src/sha256.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher-ed25519.c
)

target_include_directories(signed_image_verifier_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
    ${FIRMWARE_ROOT}/security/include
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3
)

target_compile_options(signed_image_verifier_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(signed_image_verifier_host_test PRIVATE
    SIGNED_IMAGE_VERIFIER_COUNTER_MAX=3U
)

add_test(
    NAME signed_image_verifier_host_test
    COMMAND signed_image_verifier_host_test
)

add_executable(boot_policy_host_test
    boot_policy_host_test.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
)

target_include_directories(boot_policy_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(boot_policy_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(NAME boot_policy_host_test COMMAND boot_policy_host_test)

add_executable(boot_metadata_store_host_test
    boot_metadata_store_host_test.c
    ${FIRMWARE_ROOT}/app/src/boot_metadata_store.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
)

target_include_directories(boot_metadata_store_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(boot_metadata_store_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME boot_metadata_store_host_test
    COMMAND boot_metadata_store_host_test
)

add_executable(boot_metadata_store_counter_host_test
    boot_metadata_store_counter_host_test.c
    ${FIRMWARE_ROOT}/app/src/boot_metadata_store.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
)

target_include_directories(boot_metadata_store_counter_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
)

target_compile_options(boot_metadata_store_counter_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(
    boot_metadata_store_counter_host_test PRIVATE
    BOOT_METADATA_STORE_COUNTER_MAX=2U
)

add_test(
    NAME boot_metadata_store_counter_host_test
    COMMAND boot_metadata_store_counter_host_test
)

add_executable(application_trial_monitor_host_test
    application_trial_monitor_host_test.c
    ${FIRMWARE_ROOT}/app/src/application_trial_monitor.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
)

target_include_directories(application_trial_monitor_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(application_trial_monitor_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME application_trial_monitor_host_test
    COMMAND application_trial_monitor_host_test
)

add_executable(internal_flash_programmer_host_test
    internal_flash_programmer_host_test.c
    ${FIRMWARE_ROOT}/app/src/internal_flash_programmer.c
    ${FIRMWARE_ROOT}/app/src/boot_jump.c
)

target_include_directories(internal_flash_programmer_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(internal_flash_programmer_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME internal_flash_programmer_host_test
    COMMAND internal_flash_programmer_host_test
)

add_executable(boot_image_authenticator_host_test
    boot_image_authenticator_host_test.c
    ${FIRMWARE_ROOT}/app/src/boot_image_authenticator.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
    ${FIRMWARE_ROOT}/security/src/sha256.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher-ed25519.c
)

target_include_directories(boot_image_authenticator_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
    ${FIRMWARE_ROOT}/security/include
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3
)

target_compile_options(boot_image_authenticator_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME boot_image_authenticator_host_test
    COMMAND boot_image_authenticator_host_test
)

add_executable(recovery_image_storage_host_test
    recovery_image_storage_host_test.c
    ${FIRMWARE_ROOT}/app/src/recovery_image_storage.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
    ${FIRMWARE_ROOT}/security/src/sha256.c
)

target_include_directories(recovery_image_storage_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
    ${FIRMWARE_ROOT}/security/include
)

target_compile_options(recovery_image_storage_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME recovery_image_storage_host_test
    COMMAND recovery_image_storage_host_test
)

add_executable(bootloader_executor_host_test
    bootloader_executor_host_test.c
    ${FIRMWARE_ROOT}/app/src/bootloader_executor.c
    ${FIRMWARE_ROOT}/app/src/boot_jump.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
)

target_include_directories(bootloader_executor_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
)

target_compile_options(bootloader_executor_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_test(
    NAME bootloader_executor_host_test
    COMMAND bootloader_executor_host_test
)

add_executable(boot_recovery_counter_host_test
    boot_recovery_counter_host_test.c
    ${FIRMWARE_ROOT}/app/src/application_trial_monitor.c
    ${FIRMWARE_ROOT}/app/src/boot_image_authenticator.c
    ${FIRMWARE_ROOT}/app/src/bootloader_executor.c
    ${FIRMWARE_ROOT}/app/src/boot_jump.c
    ${FIRMWARE_ROOT}/app/src/internal_flash_programmer.c
    ${FIRMWARE_ROOT}/app/src/recovery_image_storage.c
    ${FIRMWARE_ROOT}/app/src/boot_policy.c
    ${FIRMWARE_ROOT}/security/src/sha256.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher.c
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3/monocypher-ed25519.c
)

target_include_directories(boot_recovery_counter_host_test PRIVATE
    ${FIRMWARE_ROOT}/app/include
    ${FIRMWARE_ROOT}/services/include
    ${FIRMWARE_ROOT}/security/include
    ${FIRMWARE_ROOT}/security/third_party/monocypher-4.0.3
)

target_compile_options(boot_recovery_counter_host_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_definitions(boot_recovery_counter_host_test PRIVATE
    APPLICATION_TRIAL_MONITOR_COUNTER_MAX=2U
    BOOT_IMAGE_AUTHENTICATOR_COUNTER_MAX=2U
    BOOTLOADER_EXECUTOR_COUNTER_MAX=2U
    INTERNAL_FLASH_PROGRAMMER_COUNTER_MAX=2U
    RECOVERY_IMAGE_STORAGE_COUNTER_MAX=2U
)

add_test(
    NAME boot_recovery_counter_host_test
    COMMAND boot_recovery_counter_host_test
)
