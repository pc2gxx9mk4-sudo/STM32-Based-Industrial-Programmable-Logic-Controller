/**
 * @file can_service.c
 * @brief Implements non-blocking classic CAN communication through CAN1.
 */

#include "can_service.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "can.h"

#define CAN_SERVICE_STANDARD_ID_MAX             0x7FFU
#define CAN_SERVICE_EXTENDED_ID_MAX             0x1FFFFFFFU

#ifdef CAN_SERVICE_TEST_COUNTER_MAX
#define CAN_SERVICE_COUNTER_MAX CAN_SERVICE_TEST_COUNTER_MAX
#else
#define CAN_SERVICE_COUNTER_MAX UINT32_MAX
#endif

/**
 * @brief Indicates whether CAN1 was configured and started successfully.
 *
 * Only this module owns the CAN service readiness state.
 */
static bool can_service_initialized = false;
static bool can_service_ready = false;
static CanServiceMode can_service_mode =
    CAN_SERVICE_MODE_UNSUPPORTED;
static CanServiceRecoveryState can_service_recovery_state =
    CAN_SERVICE_RECOVERY_NOT_INITIALIZED;
static CanServiceConfiguration can_service_configuration;
static bool can_service_recovery_timer_active = false;
static uint32_t can_service_recovery_started_ms = 0U;

/**
 * @brief Transport counters and last observed hardware-error state.
 */
static CanServiceDiagnostics can_service_diagnostics;

_Static_assert(
    CAN_SERVICE_MAX_DATA_LENGTH == 8U,
    "Classic CAN payload size must remain eight bytes"
);

/**
 * @brief Increments a historical counter without allowing wraparound.
 */
static void CanService_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < CAN_SERVICE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

/**
 * @brief Copies internal service state into the diagnostic snapshot.
 */
static void CanService_SynchronizeStateDiagnostics(void)
{
    can_service_diagnostics.initialized =
        can_service_initialized;
    can_service_diagnostics.ready =
        can_service_ready;
    can_service_diagnostics.mode =
        can_service_mode;
    can_service_diagnostics.recovery_state =
        can_service_recovery_state;
}

/**
 * @brief Updates live bxCAN error state and transition-entry counters.
 */
static void CanService_UpdateHardwareDiagnostics(void)
{
    uint32_t error_status;
    bool warning_active;
    bool passive_active;
    bool bus_off_active;

    CanService_SynchronizeStateDiagnostics();

    if (!can_service_initialized ||
        (hcan1.Instance == NULL))
    {
        can_service_diagnostics.receive_error_counter = 0U;
        can_service_diagnostics.transmit_error_counter = 0U;
        can_service_diagnostics.error_warning_active = false;
        can_service_diagnostics.error_passive_active = false;
        can_service_diagnostics.bus_off_active = false;
        return;
    }

    error_status = hcan1.Instance->ESR;

    can_service_diagnostics.receive_error_counter =
        (uint8_t)((error_status >> 24U) & 0xFFU);

    can_service_diagnostics.transmit_error_counter =
        (uint8_t)((error_status >> 16U) & 0xFFU);

    warning_active =
        (error_status & CAN_ESR_EWGF) != 0U;

    passive_active =
        (error_status & CAN_ESR_EPVF) != 0U;

    bus_off_active =
        (error_status & CAN_ESR_BOFF) != 0U;

    if (warning_active &&
        !can_service_diagnostics.error_warning_active)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.error_warning_entries
        );
    }

    if (passive_active &&
        !can_service_diagnostics.error_passive_active)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.error_passive_entries
        );
    }

    if (bus_off_active &&
        !can_service_diagnostics.bus_off_active)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.bus_off_entries
        );

        can_service_diagnostics.bus_off_observed = true;
    }

    can_service_diagnostics.error_warning_active =
        warning_active;

    can_service_diagnostics.error_passive_active =
        passive_active;

    can_service_diagnostics.bus_off_active =
        bus_off_active;
}

/**
 * @brief Selects the supported service profile from generated HAL settings.
 */
static CanServiceMode CanService_DetectMode(void)
{
    if (hcan1.Init.Mode == CAN_MODE_LOOPBACK)
    {
        return CAN_SERVICE_MODE_INTERNAL_LOOPBACK;
    }

    if (hcan1.Init.Mode == CAN_MODE_NORMAL)
    {
        return CAN_SERVICE_MODE_NORMAL;
    }

    return CAN_SERVICE_MODE_UNSUPPORTED;
}

/**
 * @brief Validates application policy and CubeMX-generated CAN settings.
 */
static bool CanService_IsConfigurationValid(
    const CanServiceConfiguration *configuration,
    CanServiceMode mode
)
{
    if ((configuration == NULL) ||
        (configuration->recovery_holdoff_ms == 0U))
    {
        return false;
    }

    for (uint32_t index = 0U;
         index < CAN_SERVICE_NORMAL_FILTER_ID_COUNT;
         index++)
    {
        if (configuration->normal_mode_standard_ids[index] >
            CAN_SERVICE_STANDARD_ID_MAX)
        {
            return false;
        }

        for (uint32_t prior = 0U; prior < index; prior++)
        {
            if (configuration->normal_mode_standard_ids[index] ==
                configuration->normal_mode_standard_ids[prior])
            {
                return false;
            }
        }
    }

    if (mode == CAN_SERVICE_MODE_INTERNAL_LOOPBACK)
    {
        return true;
    }

    if (mode != CAN_SERVICE_MODE_NORMAL)
    {
        return false;
    }

    return
        (hcan1.Init.AutoBusOff == ENABLE) &&
        (hcan1.Init.AutoRetransmission == ENABLE);
}

/**
 * @brief Populates the single mode-specific FIFO0 hardware filter.
 */
static void CanService_BuildFilter(
    CAN_FilterTypeDef *filter,
    const CanServiceConfiguration *configuration,
    CanServiceMode mode
)
{
    memset(filter, 0, sizeof(*filter));

    filter->FilterBank = 0U;
    filter->FilterFIFOAssignment = CAN_RX_FIFO0;
    filter->FilterActivation = ENABLE;
    filter->SlaveStartFilterBank = 14U;

    if (mode == CAN_SERVICE_MODE_NORMAL)
    {
        filter->FilterMode = CAN_FILTERMODE_IDLIST;
        filter->FilterScale = CAN_FILTERSCALE_16BIT;
        filter->FilterIdHigh =
            (uint32_t)configuration->normal_mode_standard_ids[0] << 5U;
        filter->FilterIdLow =
            (uint32_t)configuration->normal_mode_standard_ids[1] << 5U;
        filter->FilterMaskIdHigh =
            (uint32_t)configuration->normal_mode_standard_ids[2] << 5U;
        filter->FilterMaskIdLow =
            (uint32_t)configuration->normal_mode_standard_ids[0] << 5U;
    }
    else
    {
        filter->FilterMode = CAN_FILTERMODE_IDMASK;
        filter->FilterScale = CAN_FILTERSCALE_32BIT;
    }
}

/**
 * @brief Checks whether an application-level CAN frame is valid.
 *
 * @param frame Frame to validate.
 * @return true when the frame fields are valid; otherwise false.
 */
static bool CanService_IsFrameValid(const CanFrame *frame)
{
    if (frame == NULL)
    {
        return false;
    }

    if (frame->data_length > CAN_SERVICE_MAX_DATA_LENGTH)
    {
        return false;
    }

    if ((frame->id_type == CAN_ID_STANDARD) &&
        (frame->id > CAN_SERVICE_STANDARD_ID_MAX))
    {
        return false;
    }

    if ((frame->id_type == CAN_ID_EXTENDED) &&
        (frame->id > CAN_SERVICE_EXTENDED_ID_MAX))
    {
        return false;
    }

    if ((frame->id_type != CAN_ID_STANDARD) &&
        (frame->id_type != CAN_ID_EXTENDED))
    {
        return false;
    }

    return true;
}

bool CanService_Init(
    const CanServiceConfiguration *configuration
)
{
    CAN_FilterTypeDef filter = {0};
    CanServiceMode requested_mode;

    can_service_initialized = false;
    can_service_ready = false;
    can_service_mode = CAN_SERVICE_MODE_UNSUPPORTED;
    can_service_recovery_state =
        CAN_SERVICE_RECOVERY_NOT_INITIALIZED;
    can_service_recovery_timer_active = false;
    can_service_recovery_started_ms = 0U;

    memset(
        &can_service_configuration,
        0,
        sizeof(can_service_configuration)
    );

    memset(
        &can_service_diagnostics,
        0,
        sizeof(can_service_diagnostics)
    );

    if (hcan1.Instance == NULL)
    {
        CanService_SynchronizeStateDiagnostics();
        return false;
    }

    requested_mode = CanService_DetectMode();

    if (!CanService_IsConfigurationValid(
            configuration,
            requested_mode))
    {
        CanService_SynchronizeStateDiagnostics();
        return false;
    }

    can_service_configuration = *configuration;
    can_service_mode = requested_mode;

    CanService_BuildFilter(
        &filter,
        configuration,
        requested_mode
    );

    if (HAL_CAN_ConfigFilter(&hcan1, &filter) != HAL_OK)
    {
        can_service_mode = CAN_SERVICE_MODE_UNSUPPORTED;
        CanService_SynchronizeStateDiagnostics();
        return false;
    }

    if (HAL_CAN_Start(&hcan1) != HAL_OK)
    {
        can_service_mode = CAN_SERVICE_MODE_UNSUPPORTED;
        CanService_SynchronizeStateDiagnostics();
        return false;
    }

    can_service_initialized = true;
    can_service_ready = true;
    can_service_recovery_state =
        CAN_SERVICE_RECOVERY_OPERATIONAL;
    CanService_UpdateHardwareDiagnostics();
    return true;
}

void CanService_Process(void)
{
    const uint32_t current_tick_ms = HAL_GetTick();

    if (!can_service_initialized)
    {
        CanService_SynchronizeStateDiagnostics();
        return;
    }

    CanService_UpdateHardwareDiagnostics();

    if (can_service_diagnostics.bus_off_active)
    {
        if (can_service_recovery_state ==
            CAN_SERVICE_RECOVERY_HOLDOFF)
        {
            CanService_IncrementCounter(
                &can_service_diagnostics.recovery_interruptions
            );
        }

        can_service_ready = false;
        can_service_recovery_state =
            CAN_SERVICE_RECOVERY_BUS_OFF;
        can_service_recovery_timer_active = false;
        CanService_SynchronizeStateDiagnostics();
        return;
    }

    if (can_service_recovery_state ==
        CAN_SERVICE_RECOVERY_BUS_OFF)
    {
        can_service_ready = false;
        can_service_recovery_state =
            CAN_SERVICE_RECOVERY_HOLDOFF;
        can_service_recovery_timer_active =
            !can_service_diagnostics.error_warning_active &&
            !can_service_diagnostics.error_passive_active;

        if (can_service_recovery_timer_active)
        {
            can_service_recovery_started_ms =
                current_tick_ms;
        }

        CanService_SynchronizeStateDiagnostics();
        return;
    }

    if (can_service_recovery_state !=
        CAN_SERVICE_RECOVERY_HOLDOFF)
    {
        CanService_SynchronizeStateDiagnostics();
        return;
    }

    can_service_ready = false;

    if (can_service_diagnostics.error_warning_active ||
        can_service_diagnostics.error_passive_active)
    {
        if (can_service_recovery_timer_active)
        {
            CanService_IncrementCounter(
                &can_service_diagnostics.recovery_interruptions
            );
        }

        can_service_recovery_timer_active = false;
        CanService_SynchronizeStateDiagnostics();
        return;
    }

    if (!can_service_recovery_timer_active)
    {
        can_service_recovery_timer_active = true;
        can_service_recovery_started_ms = current_tick_ms;
        CanService_SynchronizeStateDiagnostics();
        return;
    }

    if ((uint32_t)(current_tick_ms -
                   can_service_recovery_started_ms) >=
        can_service_configuration.recovery_holdoff_ms)
    {
        can_service_ready = true;
        can_service_recovery_state =
            CAN_SERVICE_RECOVERY_OPERATIONAL;
        can_service_recovery_timer_active = false;
        CanService_IncrementCounter(
            &can_service_diagnostics.completed_recoveries
        );
    }

    CanService_SynchronizeStateDiagnostics();
}

bool CanService_Send(const CanFrame *frame)
{
    CAN_TxHeaderTypeDef tx_header = {0};
    uint8_t tx_data[CAN_SERVICE_MAX_DATA_LENGTH] = {0};
    uint32_t mailbox = 0U;

    CanService_Process();

    if (!CanService_IsFrameValid(frame))
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.invalid_transmit_requests
        );

        return false;
    }

    if (!can_service_ready)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.suppressed_transmissions
        );
        return false;
    }

    /*
     * Returning immediately when all mailboxes are occupied keeps this
     * service non-blocking and prevents CAN traffic from delaying the
     * watchdog, safety input, or command-processing paths.
     */
    if (HAL_CAN_GetTxMailboxesFreeLevel(&hcan1) == 0U)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics
                .transmit_mailbox_unavailable
        );

        return false;
    }

    tx_header.DLC = frame->data_length;
    tx_header.RTR = CAN_RTR_DATA;
    tx_header.TransmitGlobalTime = DISABLE;

    if (frame->id_type == CAN_ID_STANDARD)
    {
        tx_header.IDE = CAN_ID_STD;
        tx_header.StdId = frame->id;
    }
    else
    {
        tx_header.IDE = CAN_ID_EXT;
        tx_header.ExtId = frame->id;
    }

    if (frame->data_length > 0U)
    {
        memcpy(tx_data, frame->data, frame->data_length);
    }

    if (HAL_CAN_AddTxMessage(&hcan1,
                             &tx_header,
                             tx_data,
                             &mailbox) != HAL_OK)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.transmit_failures
        );

        return false;
    }

    CanService_IncrementCounter(
        &can_service_diagnostics.successful_transmissions
    );

    return true;
}

bool CanService_TryReceive(CanFrame *frame)
{
    CAN_RxHeaderTypeDef rx_header = {0};
    uint8_t rx_data[CAN_SERVICE_MAX_DATA_LENGTH] = {0};

    CanService_Process();

    if (frame == NULL)
    {
        return false;
    }

    if (!can_service_ready)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.suppressed_receptions
        );
        return false;
    }

    /*
     * Checking the FIFO level before reading prevents HAL_CAN_GetRxMessage()
     * from being used when no complete frame is available.
     */
    if (HAL_CAN_GetRxFifoFillLevel(&hcan1, CAN_RX_FIFO0) == 0U)
    {
        return false;
    }

    if (HAL_CAN_GetRxMessage(&hcan1,
                             CAN_RX_FIFO0,
                             &rx_header,
                             rx_data) != HAL_OK)
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.receive_failures
        );

        return false;
    }

    if ((rx_header.RTR != CAN_RTR_DATA) ||
        (rx_header.DLC > CAN_SERVICE_MAX_DATA_LENGTH))
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.receive_failures
        );

        return false;
    }

    frame->data_length = (uint8_t)rx_header.DLC;

    if (rx_header.IDE == CAN_ID_STD)
    {
        frame->id_type = CAN_ID_STANDARD;
        frame->id = rx_header.StdId;
    }
    else
    {
        frame->id_type = CAN_ID_EXTENDED;
        frame->id = rx_header.ExtId;
    }

    memset(frame->data, 0, sizeof(frame->data));

    if (frame->data_length > 0U)
    {
        memcpy(frame->data, rx_data, frame->data_length);
    }

    CanService_IncrementCounter(
        &can_service_diagnostics.successful_receptions
    );

    return true;
}

bool CanService_IsReady(void)
{
    return can_service_ready;
}

CanServiceMode CanService_GetMode(void)
{
    return can_service_mode;
}

const char *CanService_ModeToString(CanServiceMode mode)
{
    switch (mode)
    {
        case CAN_SERVICE_MODE_INTERNAL_LOOPBACK:
            return "LOOPBACK";

        case CAN_SERVICE_MODE_NORMAL:
            return "NORMAL";

        case CAN_SERVICE_MODE_UNSUPPORTED:
        default:
            return "UNSUPPORTED";
    }
}

const char *CanService_RecoveryStateToString(
    CanServiceRecoveryState state
)
{
    switch (state)
    {
        case CAN_SERVICE_RECOVERY_NOT_INITIALIZED:
            return "NOT_INITIALIZED";

        case CAN_SERVICE_RECOVERY_OPERATIONAL:
            return "OPERATIONAL";

        case CAN_SERVICE_RECOVERY_BUS_OFF:
            return "BUS_OFF";

        case CAN_SERVICE_RECOVERY_HOLDOFF:
            return "RECOVERY_HOLDOFF";

        default:
            return "UNKNOWN";
    }
}

bool CanService_GetDiagnostics(
    CanServiceDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    CanService_Process();

    *diagnostics =
        can_service_diagnostics;

    return true;
}
