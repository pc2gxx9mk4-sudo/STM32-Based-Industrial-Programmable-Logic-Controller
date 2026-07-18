/**
 * @file modbus_register_map.c
 * @brief Implements explicit application-to-Modbus read-only encodings.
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
#include <stddef.h>
#include <stdint.h>

#define MODBUS_HOLDING_FIRST_ADDRESS       0x0000U
#define MODBUS_HOLDING_LAST_ADDRESS        0x0008U

#define MODBUS_INPUT_STATUS_FIRST_ADDRESS  0x0000U
#define MODBUS_INPUT_STATUS_LAST_ADDRESS   0x000CU
#define MODBUS_INPUT_PWM_FIRST_ADDRESS     0x0010U
#define MODBUS_INPUT_PWM_LAST_ADDRESS      0x0019U

#define MODBUS_STATUS_FAULT_ACTIVE         (1U << 0U)
#define MODBUS_STATUS_SAFETY_ACTIVE        (1U << 1U)
#define MODBUS_STATUS_ANALOG_VALID         (1U << 2U)
#define MODBUS_STATUS_OUTPUT_READY         (1U << 3U)
#define MODBUS_STATUS_OUTPUT_ENABLED       (1U << 4U)
#define MODBUS_STATUS_PWM_READY             (1U << 5U)
#define MODBUS_STATUS_READ_ONLY             (1U << 6U)

static uint8_t modbus_unit_address =
    MODBUS_REGISTER_MAP_UNIT_ADDRESS;

bool ModbusRegisterMap_ConfigureUnitAddress(uint8_t unit_address)
{
    if ((unit_address == 0U) || (unit_address > 247U))
    {
        return false;
    }

    modbus_unit_address = unit_address;
    return true;
}

uint8_t ModbusRegisterMap_GetUnitAddress(void)
{
    return modbus_unit_address;
}

static bool ModbusRegisterMap_IsRangeInside(
    uint16_t start_address,
    uint16_t quantity,
    uint16_t first_address,
    uint16_t last_address
)
{
    uint32_t requested_last;

    if (quantity == 0U)
    {
        return false;
    }

    requested_last =
        (uint32_t)start_address + (uint32_t)quantity - 1U;

    return
        (start_address >= first_address) &&
        (requested_last <= last_address);
}

static bool ModbusRegisterMap_RangeIncludes(
    uint16_t start_address,
    uint16_t quantity,
    uint16_t address
)
{
    uint32_t requested_last;

    if (quantity == 0U)
    {
        return false;
    }

    requested_last =
        (uint32_t)start_address + (uint32_t)quantity - 1U;

    return
        (address >= start_address) &&
        ((uint32_t)address <= requested_last);
}

static uint16_t ModbusRegisterMap_EncodeSystemState(SystemState state)
{
    switch (state)
    {
        case SYSTEM_STATE_INITIALIZING:
            return 0x0000U;

        case SYSTEM_STATE_STANDBY:
            return 0x0001U;

        case SYSTEM_STATE_RUNNING:
            return 0x0002U;

        case SYSTEM_STATE_FAULT:
            return 0x0003U;

        default:
            return 0xFFFFU;
    }
}

static uint16_t ModbusRegisterMap_EncodeFault(FaultId fault)
{
    switch (fault)
    {
        case FAULT_NONE:
            return 0x0000U;

        case FAULT_DIAGNOSTIC_TEST:
            return 0x0001U;

        case FAULT_SAFETY_INPUT:
            return 0x0002U;

        case FAULT_ANALOG_UNDERVOLTAGE:
            return 0x0003U;

        case FAULT_ANALOG_OVERVOLTAGE:
            return 0x0004U;

        case FAULT_OUTPUT_CONTROL:
        case FAULT_ANALOG_MEASUREMENT_INVALID:
            return 0x0007U;

        default:
            return 0xFFFEU;
    }
}

static uint16_t ModbusRegisterMap_EncodeResetCause(ResetCause cause)
{
    switch (cause)
    {
        case RESET_CAUSE_UNKNOWN:
            return 0x0000U;

        case RESET_CAUSE_POWER_ON_OR_BROWNOUT:
            return 0x0001U;

        case RESET_CAUSE_PIN:
            return 0x0002U;

        case RESET_CAUSE_SOFTWARE:
            return 0x0003U;

        case RESET_CAUSE_INDEPENDENT_WATCHDOG:
            return 0x0004U;

        case RESET_CAUSE_MULTIPLE:
            return 0x0005U;

        default:
            return 0xFFFFU;
    }
}

static uint16_t ModbusRegisterMap_EncodeAnalogRange(
    AnalogRangeStatus status
)
{
    switch (status)
    {
        case ANALOG_RANGE_INITIALIZING:
        case ANALOG_RANGE_STALE:
            return 0x0000U;

        case ANALOG_RANGE_NORMAL:
            return 0x0001U;

        case ANALOG_RANGE_UNDERVOLTAGE:
            return 0x0002U;

        case ANALOG_RANGE_OVERVOLTAGE:
            return 0x0003U;

        default:
            return 0xFFFFU;
    }
}

ModbusRegisterReadResult ModbusRegisterMap_ReadHoldingRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
)
{
    uint16_t index;

    (void)context;

    if ((registers == NULL) ||
        !ModbusRegisterMap_IsRangeInside(
            start_address,
            quantity,
            MODBUS_HOLDING_FIRST_ADDRESS,
            MODBUS_HOLDING_LAST_ADDRESS))
    {
        return MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
    }

    for (index = 0U; index < quantity; index++)
    {
        switch ((uint16_t)(start_address + index))
        {
            case 0x0000U:
                registers[index] = MODBUS_REGISTER_MAP_VERSION;
                break;

            case 0x0001U:
                registers[index] = modbus_unit_address;
                break;

            case 0x0002U:
                registers[index] = MODBUS_REGISTER_MAP_BAUD_RATE;
                break;

            case 0x0003U:
                registers[index] = 0x0001U;
                break;

            case 0x0004U:
                registers[index] = 0x0000U;
                break;

            case 0x0005U:
                registers[index] = MODBUS_REGISTER_MAP_T1_5_US;
                break;

            case 0x0006U:
                registers[index] = MODBUS_REGISTER_MAP_T3_5_US;
                break;

            case 0x0007U:
                registers[index] = MODBUS_RTU_MAX_ADU_SIZE;
                break;

            case 0x0008U:
                registers[index] = 0x0003U;
                break;

            default:
                return MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
        }
    }

    return MODBUS_REGISTER_READ_OK;
}

ModbusRegisterReadResult ModbusRegisterMap_ReadInputRegisters(
    void *context,
    uint16_t start_address,
    uint16_t quantity,
    uint16_t *registers
)
{
    AnalogMonitorSnapshot analog_snapshot = {0};
    PwmControlDiagnosticSnapshot pwm_snapshot = {0};
    bool analog_needed;
    bool pwm_needed;
    bool safety_active;
    bool output_ready;
    bool output_enabled;
    uint16_t status_flags = MODBUS_STATUS_READ_ONLY;
    uint16_t index;

    (void)context;

    if (registers == NULL)
    {
        return MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
    }

    if (!ModbusRegisterMap_IsRangeInside(
            start_address,
            quantity,
            MODBUS_INPUT_STATUS_FIRST_ADDRESS,
            MODBUS_INPUT_STATUS_LAST_ADDRESS) &&
        !ModbusRegisterMap_IsRangeInside(
            start_address,
            quantity,
            MODBUS_INPUT_PWM_FIRST_ADDRESS,
            MODBUS_INPUT_PWM_LAST_ADDRESS))
    {
        return MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
    }

    analog_needed =
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x0002U) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x0007U) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x0008U) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x0009U) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x000AU) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x000BU) ||
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x000CU);

    pwm_needed =
        ModbusRegisterMap_RangeIncludes(
            start_address,
            quantity,
            0x0002U) ||
        ModbusRegisterMap_IsRangeInside(
            start_address,
            quantity,
            MODBUS_INPUT_PWM_FIRST_ADDRESS,
            MODBUS_INPUT_PWM_LAST_ADDRESS);

    if (analog_needed && !AnalogMonitor_GetSnapshot(&analog_snapshot))
    {
        return MODBUS_REGISTER_READ_SERVER_FAILURE;
    }

    if (pwm_needed &&
        !PwmControl_GetDiagnosticSnapshot(&pwm_snapshot))
    {
        return MODBUS_REGISTER_READ_SERVER_FAILURE;
    }

    safety_active = SafetyInput_IsActive();
    output_ready = OutputControl_IsReady();
    output_enabled = OutputControl_IsEnabled();

    if (FaultManager_IsActive())
    {
        status_flags |= MODBUS_STATUS_FAULT_ACTIVE;
    }

    if (safety_active)
    {
        status_flags |= MODBUS_STATUS_SAFETY_ACTIVE;
    }

    if (analog_snapshot.measurement_valid)
    {
        status_flags |= MODBUS_STATUS_ANALOG_VALID;
    }

    if (output_ready)
    {
        status_flags |= MODBUS_STATUS_OUTPUT_READY;
    }

    if (output_enabled)
    {
        status_flags |= MODBUS_STATUS_OUTPUT_ENABLED;
    }

    if (pwm_snapshot.ready)
    {
        status_flags |= MODBUS_STATUS_PWM_READY;
    }

    for (index = 0U; index < quantity; index++)
    {
        const uint16_t address = (uint16_t)(start_address + index);

        switch (address)
        {
            case 0x0000U:
                registers[index] = ModbusRegisterMap_EncodeSystemState(
                    SystemStateMachine_GetState()
                );
                break;

            case 0x0001U:
                registers[index] = ModbusRegisterMap_EncodeFault(
                    FaultManager_GetActiveFault()
                );
                break;

            case 0x0002U:
                registers[index] = status_flags;
                break;

            case 0x0003U:
                registers[index] = ModbusRegisterMap_EncodeResetCause(
                    ResetDiagnostics_GetCause()
                );
                break;

            case 0x0004U:
                registers[index] = safety_active ? 1U : 0U;
                break;

            case 0x0005U:
                registers[index] = output_ready ? 1U : 0U;
                break;

            case 0x0006U:
                registers[index] = output_enabled ? 1U : 0U;
                break;

            case 0x0007U:
                registers[index] =
                    analog_snapshot.measurement_valid ? 1U : 0U;
                break;

            case 0x0008U:
                registers[index] = ModbusRegisterMap_EncodeAnalogRange(
                    analog_snapshot.range_status
                );
                break;

            case 0x0009U:
                registers[index] =
                    (uint16_t)(analog_snapshot.voltage_mv >> 16U);
                break;

            case 0x000AU:
                registers[index] =
                    (uint16_t)(analog_snapshot.voltage_mv & 0xFFFFU);
                break;

            case 0x000BU:
                registers[index] = analog_snapshot.latest_raw;
                break;

            case 0x000CU:
                registers[index] = analog_snapshot.filtered_raw;
                break;

            case 0x0010U:
            case 0x0012U:
            case 0x0014U:
            case 0x0016U:
            {
                const uint8_t channel =
                    (uint8_t)((address - 0x0010U) / 2U);
                registers[index] =
                    pwm_snapshot.requested_percent[channel];
                break;
            }

            case 0x0011U:
            case 0x0013U:
            case 0x0015U:
            case 0x0017U:
            {
                const uint8_t channel =
                    (uint8_t)((address - 0x0011U) / 2U);
                registers[index] =
                    pwm_snapshot.applied_percent[channel];
                break;
            }

            case 0x0018U:
                registers[index] = pwm_snapshot.ready ? 1U : 0U;
                break;

            case 0x0019U:
                registers[index] = pwm_snapshot.channel_count;
                break;

            default:
                return MODBUS_REGISTER_READ_ILLEGAL_ADDRESS;
        }
    }

    return MODBUS_REGISTER_READ_OK;
}
