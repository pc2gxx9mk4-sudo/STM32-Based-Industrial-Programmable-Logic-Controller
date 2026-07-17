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

/**
 * @brief Indicates whether CAN1 was configured and started successfully.
 *
 * Only this module owns the CAN service readiness state.
 */
static bool can_service_ready = false;

/**
 * @brief Transport counters and last observed hardware-error state.
 */
static CanServiceDiagnostics can_service_diagnostics;

/**
 * @brief Increments a historical counter without allowing wraparound.
 */
static void CanService_IncrementCounter(
    uint32_t *counter
)
{
    if ((counter != NULL) &&
        (*counter < UINT32_MAX))
    {
        (*counter)++;
    }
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

    can_service_diagnostics.ready =
        can_service_ready;

    if (!can_service_ready ||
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

    if ((frame->id_type == CAN_ID_STANDARD) && (frame->id > 0x7FFU))
    {
        return false;
    }

    if ((frame->id_type == CAN_ID_EXTENDED) && (frame->id > 0x1FFFFFFFU))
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

bool CanService_Init(void)
{
    CAN_FilterTypeDef filter = {0};

    can_service_ready = false;

    memset(
        &can_service_diagnostics,
        0,
        sizeof(can_service_diagnostics)
    );

    /*
     * The initial loopback test accepts every standard and extended frame.
     * Product firmware may later replace this with restrictive filters so
     * irrelevant bus traffic does not consume application processing time.
     */
    filter.FilterBank = 0U;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0U;
    filter.FilterIdLow = 0U;
    filter.FilterMaskIdHigh = 0U;
    filter.FilterMaskIdLow = 0U;
    filter.FilterFIFOAssignment = CAN_RX_FIFO0;
    filter.FilterActivation = ENABLE;
    filter.SlaveStartFilterBank = 14U;

    if (HAL_CAN_ConfigFilter(&hcan1, &filter) != HAL_OK)
    {
        can_service_ready = false;
        return false;
    }

    if (HAL_CAN_Start(&hcan1) != HAL_OK)
    {
        can_service_ready = false;
        return false;
    }

    can_service_ready = true;
    CanService_UpdateHardwareDiagnostics();
    return true;
}

bool CanService_Send(const CanFrame *frame)
{
    CAN_TxHeaderTypeDef tx_header = {0};
    uint8_t tx_data[CAN_SERVICE_MAX_DATA_LENGTH] = {0};
    uint32_t mailbox = 0U;

    CanService_UpdateHardwareDiagnostics();

    if (!can_service_ready || !CanService_IsFrameValid(frame))
    {
        CanService_IncrementCounter(
            &can_service_diagnostics.invalid_transmit_requests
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

    CanService_UpdateHardwareDiagnostics();

    if (!can_service_ready || (frame == NULL))
    {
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

    if (rx_header.DLC > CAN_SERVICE_MAX_DATA_LENGTH)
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

bool CanService_GetDiagnostics(
    CanServiceDiagnostics *diagnostics
)
{
    if (diagnostics == NULL)
    {
        return false;
    }

    CanService_UpdateHardwareDiagnostics();

    *diagnostics =
        can_service_diagnostics;

    return true;
}
