/**
 * @file modbus_register_map_host_test.c
 * @brief Host-unit coverage for the frozen read-only Modbus register map.
 */

#include "modbus_register_map.h"

#include "analog_monitor.h"
#include "fault_manager.h"
#include "output_control.h"
#include "pwm_control.h"
#include "reset_diagnostics.h"
#include "safety_input.h"
#include "system_state_machine.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static SystemState host_system_state;
static FaultId host_fault;
static ResetCause host_reset_cause;
static bool host_safety_active;
static bool host_output_ready;
static bool host_output_enabled;
static bool host_analog_available;
static bool host_pwm_available;
static AnalogMonitorSnapshot host_analog_snapshot;
static PwmControlDiagnosticSnapshot host_pwm_snapshot;

static uint32_t host_assertion_count;
static uint32_t host_failure_count;

#define HOST_EXPECT(condition) \
    HostExpect((condition), #condition, __LINE__)

static void HostExpect(
    bool condition,
    const char *expression,
    int line
)
{
    host_assertion_count++;

    if (!condition)
    {
        host_failure_count++;
        (void)printf("FAIL line=%d expression=%s\n", line, expression);
    }
}

SystemState SystemStateMachine_GetState(void)
{
    return host_system_state;
}

bool FaultManager_IsActive(void)
{
    return host_fault != FAULT_NONE;
}

FaultId FaultManager_GetActiveFault(void)
{
    return host_fault;
}

ResetCause ResetDiagnostics_GetCause(void)
{
    return host_reset_cause;
}

bool SafetyInput_IsActive(void)
{
    return host_safety_active;
}

bool OutputControl_IsReady(void)
{
    return host_output_ready;
}

bool OutputControl_IsEnabled(void)
{
    return host_output_enabled;
}

bool AnalogMonitor_GetSnapshot(AnalogMonitorSnapshot *snapshot)
{
    if (!host_analog_available || (snapshot == NULL))
    {
        return false;
    }

    *snapshot = host_analog_snapshot;
    return true;
}

bool PwmControl_GetDiagnosticSnapshot(
    PwmControlDiagnosticSnapshot *snapshot
)
{
    if (!host_pwm_available || (snapshot == NULL))
    {
        return false;
    }

    *snapshot = host_pwm_snapshot;
    return true;
}

static void HostResetState(void)
{
    uint8_t channel;

    host_system_state = SYSTEM_STATE_RUNNING;
    host_fault = FAULT_SAFETY_INPUT;
    host_reset_cause = RESET_CAUSE_INDEPENDENT_WATCHDOG;
    host_safety_active = true;
    host_output_ready = true;
    host_output_enabled = true;
    host_analog_available = true;
    host_pwm_available = true;

    host_analog_snapshot.latest_raw = 0x4567U;
    host_analog_snapshot.filtered_raw = 0x3456U;
    host_analog_snapshot.voltage_mv = 0x12345678UL;
    host_analog_snapshot.range_status = ANALOG_RANGE_NORMAL;
    host_analog_snapshot.measurement_valid = true;

    host_pwm_snapshot.ready = true;
    host_pwm_snapshot.channel_count = PWM_CONTROL_CHANNEL_COUNT;

    for (channel = 0U; channel < PWM_CONTROL_CHANNEL_COUNT; channel++)
    {
        host_pwm_snapshot.requested_percent[channel] =
            (uint8_t)(10U + channel);
        host_pwm_snapshot.applied_percent[channel] =
            (uint8_t)(20U + channel);
    }
}

static void HostTestHoldingRegisters(void)
{
    const uint16_t expected[] = {
        0x0100U,
        1U,
        38400U,
        1U,
        0U,
        750U,
        1750U,
        256U,
        3U
    };
    uint16_t registers[9] = {0U};
    uint16_t index;

    HOST_EXPECT(ModbusRegisterMap_ReadHoldingRegisters(
        NULL,
        0U,
        9U,
        registers
    ) == MODBUS_REGISTER_READ_OK);

    for (index = 0U; index < 9U; index++)
    {
        HOST_EXPECT(registers[index] == expected[index]);
    }
}

static void HostTestLiveRegisters(void)
{
    const uint16_t expected_status[] = {
        0x0002U,
        0x0002U,
        0x007FU,
        0x0004U,
        1U,
        1U,
        1U,
        1U,
        0x0001U,
        0x1234U,
        0x5678U,
        0x4567U,
        0x3456U
    };
    const uint16_t expected_pwm[] = {
        10U, 20U, 11U, 21U, 12U, 22U, 13U, 23U, 1U, 4U
    };
    uint16_t registers[13] = {0U};
    uint16_t index;

    HostResetState();
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL,
        0U,
        13U,
        registers
    ) == MODBUS_REGISTER_READ_OK);

    for (index = 0U; index < 13U; index++)
    {
        HOST_EXPECT(registers[index] == expected_status[index]);
    }

    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL,
        0x0010U,
        10U,
        registers
    ) == MODBUS_REGISTER_READ_OK);

    for (index = 0U; index < 10U; index++)
    {
        HOST_EXPECT(registers[index] == expected_pwm[index]);
    }

    HOST_EXPECT(host_system_state == SYSTEM_STATE_RUNNING);
    HOST_EXPECT(host_fault == FAULT_SAFETY_INPUT);
    HOST_EXPECT(host_reset_cause == RESET_CAUSE_INDEPENDENT_WATCHDOG);
    HOST_EXPECT(host_safety_active);
    HOST_EXPECT(host_output_ready);
    HOST_EXPECT(host_output_enabled);
    HOST_EXPECT(host_analog_snapshot.voltage_mv == 0x12345678UL);
    HOST_EXPECT(host_pwm_snapshot.requested_percent[0] == 10U);
    HOST_EXPECT(host_pwm_snapshot.applied_percent[3] == 23U);
}

static void HostTestStableCodes(void)
{
    static const SystemState states[] = {
        SYSTEM_STATE_INITIALIZING,
        SYSTEM_STATE_STANDBY,
        SYSTEM_STATE_RUNNING,
        SYSTEM_STATE_FAULT,
        (SystemState)99
    };
    static const uint16_t state_codes[] = {
        0U, 1U, 2U, 3U, 0xFFFFU
    };
    static const FaultId faults[] = {
        FAULT_NONE,
        FAULT_DIAGNOSTIC_TEST,
        FAULT_SAFETY_INPUT,
        FAULT_ANALOG_UNDERVOLTAGE,
        FAULT_ANALOG_OVERVOLTAGE,
        FAULT_OUTPUT_CONTROL,
        FAULT_ANALOG_MEASUREMENT_INVALID,
        (FaultId)99
    };
    static const uint16_t fault_codes[] = {
        0U, 1U, 2U, 3U, 4U, 7U, 7U, 0xFFFEU
    };
    static const AnalogRangeStatus analog_states[] = {
        ANALOG_RANGE_INITIALIZING,
        ANALOG_RANGE_NORMAL,
        ANALOG_RANGE_UNDERVOLTAGE,
        ANALOG_RANGE_OVERVOLTAGE,
        ANALOG_RANGE_STALE,
        (AnalogRangeStatus)99
    };
    static const uint16_t analog_codes[] = {
        0U, 1U, 2U, 3U, 0U, 0xFFFFU
    };
    uint16_t value;
    uint16_t index;

    HostResetState();

    for (index = 0U; index < (sizeof(states) / sizeof(states[0])); index++)
    {
        host_system_state = states[index];
        HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
            NULL,
            0U,
            1U,
            &value
        ) == MODBUS_REGISTER_READ_OK);
        HOST_EXPECT(value == state_codes[index]);
    }

    for (index = 0U; index < (sizeof(faults) / sizeof(faults[0])); index++)
    {
        host_fault = faults[index];
        HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
            NULL,
            1U,
            1U,
            &value
        ) == MODBUS_REGISTER_READ_OK);
        HOST_EXPECT(value == fault_codes[index]);
    }

    for (index = 0U;
         index < (sizeof(analog_states) / sizeof(analog_states[0]));
         index++)
    {
        host_analog_snapshot.range_status = analog_states[index];
        HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
            NULL,
            8U,
            1U,
            &value
        ) == MODBUS_REGISTER_READ_OK);
        HOST_EXPECT(value == analog_codes[index]);
    }
}

static void HostTestInvalidRangesAndFailures(void)
{
    uint16_t registers[16];
    uint16_t index;

    for (index = 0U; index < 16U; index++)
    {
        registers[index] = 0xA55AU;
    }

    HOST_EXPECT(ModbusRegisterMap_ReadHoldingRegisters(
        NULL, 0U, 0U, registers
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);
    HOST_EXPECT(ModbusRegisterMap_ReadHoldingRegisters(
        NULL, 8U, 2U, registers
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 0x000CU, 2U, registers
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 0x0000U, 0x0011U, registers
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 0x000DU, 1U, registers
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 0U, 1U, NULL
    ) == MODBUS_REGISTER_READ_ILLEGAL_ADDRESS);

    for (index = 0U; index < 16U; index++)
    {
        HOST_EXPECT(registers[index] == 0xA55AU);
    }

    HostResetState();
    host_analog_available = false;
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 7U, 1U, registers
    ) == MODBUS_REGISTER_READ_SERVER_FAILURE);
    host_analog_available = true;
    host_pwm_available = false;
    HOST_EXPECT(ModbusRegisterMap_ReadInputRegisters(
        NULL, 0x0010U, 1U, registers
    ) == MODBUS_REGISTER_READ_SERVER_FAILURE);
}

static void HostTestRuntimeUnitAddress(void)
{
    uint16_t unit_register = 0U;

    HOST_EXPECT(ModbusRegisterMap_ConfigureUnitAddress(1U));
    HOST_EXPECT(ModbusRegisterMap_GetUnitAddress() == 1U);
    HOST_EXPECT(ModbusRegisterMap_ConfigureUnitAddress(247U));
    HOST_EXPECT(ModbusRegisterMap_GetUnitAddress() == 247U);
    HOST_EXPECT(
        ModbusRegisterMap_ReadHoldingRegisters(
            NULL,
            0x0001U,
            1U,
            &unit_register
        ) == MODBUS_REGISTER_READ_OK
    );
    HOST_EXPECT(unit_register == 247U);
    HOST_EXPECT(!ModbusRegisterMap_ConfigureUnitAddress(0U));
    HOST_EXPECT(!ModbusRegisterMap_ConfigureUnitAddress(248U));
    HOST_EXPECT(ModbusRegisterMap_GetUnitAddress() == 247U);
}

int main(void)
{
    HostResetState();
    HostTestHoldingRegisters();
    HostTestLiveRegisters();
    HostTestStableCodes();
    HostTestInvalidRangesAndFailures();
    HostTestRuntimeUnitAddress();

    (void)printf(
        "modbus_register_map_host_test assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
