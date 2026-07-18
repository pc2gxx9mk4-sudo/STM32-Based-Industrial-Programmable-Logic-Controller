/**
 * @file can_service.h
 * @brief Provides non-blocking CAN frame transmission and reception.
 */

#ifndef CAN_SERVICE_H
#define CAN_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Maximum number of data bytes in a classic CAN frame.
 */
#define CAN_SERVICE_MAX_DATA_LENGTH 8U // 8 bytes

/**
 * @brief Default error-free holdoff after bxCAN exits bus-off.
 */
#define CAN_SERVICE_DEFAULT_RECOVERY_HOLDOFF_MS 1000U

/** @brief Number of exact standard data identifiers accepted in normal mode. */
#define CAN_SERVICE_NORMAL_FILTER_ID_COUNT 3U

/**
 * @brief CAN identifier formats supported by CAN 2.0B.
 */
typedef enum
{
    CAN_ID_STANDARD = 0,
    CAN_ID_EXTENDED
} CanIdType;

/**
 * @brief CAN operating profiles accepted from CubeMX-generated configuration.
 */
typedef enum
{
    CAN_SERVICE_MODE_UNSUPPORTED = 0,
    CAN_SERVICE_MODE_INTERNAL_LOOPBACK,
    CAN_SERVICE_MODE_NORMAL
} CanServiceMode;

/**
 * @brief Runtime communication-recovery state.
 */
typedef enum
{
    CAN_SERVICE_RECOVERY_NOT_INITIALIZED = 0,
    CAN_SERVICE_RECOVERY_OPERATIONAL,
    CAN_SERVICE_RECOVERY_BUS_OFF,
    CAN_SERVICE_RECOVERY_HOLDOFF
} CanServiceRecoveryState;

/**
 * @brief Fixed CAN service policy supplied by the application.
 */
typedef struct
{
    uint16_t normal_mode_standard_ids[
        CAN_SERVICE_NORMAL_FILTER_ID_COUNT
    ];
    uint32_t recovery_holdoff_ms;
} CanServiceConfiguration;

/**
 * @brief Application-level representation of one classic CAN frame.
 */
typedef struct
{
    uint32_t id;
    CanIdType id_type;
    uint8_t data_length;
    uint8_t data[CAN_SERVICE_MAX_DATA_LENGTH];
} CanFrame;

/**
 * @brief Read-only CAN transport and hardware-error diagnostics.
 */
typedef struct
{
    bool initialized;
    bool ready;

    CanServiceMode mode;
    CanServiceRecoveryState recovery_state;

    uint8_t receive_error_counter;
    uint8_t transmit_error_counter;

    bool error_warning_active;
    bool error_passive_active;
    bool bus_off_active;
    bool bus_off_observed;

    uint32_t successful_transmissions;
    uint32_t successful_receptions;
    uint32_t transmit_mailbox_unavailable;
    uint32_t transmit_failures;
    uint32_t receive_failures;
    uint32_t invalid_transmit_requests;
    uint32_t error_warning_entries;
    uint32_t error_passive_entries;
    uint32_t bus_off_entries;
    uint32_t completed_recoveries;
    uint32_t recovery_interruptions;
    uint32_t suppressed_transmissions;
    uint32_t suppressed_receptions;
} CanServiceDiagnostics;

/**
 * @brief Configures CAN filters and starts the CAN peripheral.
 *
 * MX_CAN1_Init() must already have completed before this function is called.
 *
 * @param configuration Fixed service policy.
 * @return true if the CAN service started successfully; otherwise false.
 */
bool CanService_Init(
    const CanServiceConfiguration *configuration
);

/**
 * @brief Updates hardware diagnostics and the non-blocking recovery state.
 */
void CanService_Process(void);

/**
 * @brief Attempts to place one CAN frame into a transmit mailbox.
 *
 * This function validates the identifier and data length before accessing
 * the STM32 HAL CAN driver.
 *
 * @param frame Frame to transmit.
 * @return true if the frame was accepted for transmission; otherwise false.
 */
bool CanService_Send(const CanFrame *frame);

/**
 * @brief Attempts to retrieve one frame from the CAN receive FIFO.
 *
 * The function returns immediately when no frame is available.
 *
 * @param frame Destination for the received frame.
 * @return true if one frame was received; otherwise false.
 */
bool CanService_TryReceive(CanFrame *frame);

/**
 * @brief Reports whether the CAN service has started successfully.
 *
 * @return true if CAN is ready for communication; otherwise false.
 */
bool CanService_IsReady(void);

/**
 * @brief Returns the active CAN operating profile.
 *
 * @return Current mode, or CAN_SERVICE_MODE_UNSUPPORTED before initialization.
 */
CanServiceMode CanService_GetMode(void);

/**
 * @brief Converts a CAN service mode to a stable diagnostic string.
 *
 * @param mode Mode to convert.
 * @return Static English diagnostic string.
 */
const char *CanService_ModeToString(CanServiceMode mode);

/**
 * @brief Converts a recovery state to a stable diagnostic string.
 *
 * @param state Recovery state to convert.
 * @return Static English diagnostic string.
 */
const char *CanService_RecoveryStateToString(
    CanServiceRecoveryState state
);

/**
 * @brief Copies CAN transport counters and the current bxCAN error state.
 *
 * Reading hardware error registers is owned by CanService. Historical
 * counters saturate rather than wrapping.
 *
 * @param diagnostics Destination for the diagnostic snapshot.
 * @return true when the snapshot was copied; otherwise false.
 */
bool CanService_GetDiagnostics(
    CanServiceDiagnostics *diagnostics
);

#endif /* CAN_SERVICE_H */
