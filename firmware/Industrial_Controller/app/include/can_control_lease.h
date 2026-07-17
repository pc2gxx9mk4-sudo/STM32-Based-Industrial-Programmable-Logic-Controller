/**
 * @file can_control_lease.h
 * @brief Provides exclusive time-limited CAN remote-control ownership.
 */

#ifndef CAN_CONTROL_LEASE_H
#define CAN_CONTROL_LEASE_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Minimum accepted remote-control lease duration.
 */
#define CAN_CONTROL_LEASE_MIN_DURATION_MS      100U

/**
 * @brief Maximum accepted remote-control lease duration.
 */
#define CAN_CONTROL_LEASE_MAX_DURATION_MS      5000U

/**
 * @brief Lease duration selected when the requester specifies zero.
 */
#define CAN_CONTROL_LEASE_DEFAULT_DURATION_MS  1000U

/**
 * @brief Results returned by control-lease operations.
 */
typedef enum
{
    CAN_CONTROL_LEASE_RESULT_OK = 0,
    CAN_CONTROL_LEASE_RESULT_NOT_INITIALIZED,
    CAN_CONTROL_LEASE_RESULT_INVALID_CLIENT,
    CAN_CONTROL_LEASE_RESULT_INVALID_DURATION,
    CAN_CONTROL_LEASE_RESULT_BUSY,
    CAN_CONTROL_LEASE_RESULT_NOT_ACTIVE,
    CAN_CONTROL_LEASE_RESULT_NOT_OWNER,
    CAN_CONTROL_LEASE_RESULT_INVALID_TOKEN,
    CAN_CONTROL_LEASE_RESULT_EXPIRATION_PENDING
} CanControlLeaseResult;

/**
 * @brief Read-only snapshot of the current control lease.
 */
typedef struct
{
    bool initialized;
    bool active;
    bool expiration_event_pending;

    uint8_t client_id;
    uint8_t session_token;

    uint16_t lease_duration_ms;
    uint16_t remaining_duration_ms;

    uint32_t acquired_count;
    uint32_t renewed_count;
    uint32_t released_count;
    uint32_t expired_count;
    uint32_t forced_invalidation_count;
    uint32_t rejected_count;
} CanControlLeaseSnapshot;

/**
 * @brief Initializes remote-control lease state.
 *
 * Initialization starts with no active owner and no valid session token.
 */
void CanControlLease_Init(void);

/**
 * @brief Attempts to acquire exclusive remote-control ownership.
 *
 * A requested duration of zero selects
 * CAN_CONTROL_LEASE_DEFAULT_DURATION_MS.
 *
 * @param client_id Nonzero supervisory client identifier.
 * @param requested_duration_ms Requested lease duration in milliseconds.
 * @param session_token Destination for the newly generated session token.
 * @param effective_duration_ms Destination for the accepted lease duration.
 *
 * @return Detailed lease-operation result.
 */
CanControlLeaseResult CanControlLease_Acquire(
    uint8_t client_id,
    uint16_t requested_duration_ms,
    uint8_t *session_token,
    uint16_t *effective_duration_ms
);

/**
 * @brief Renews the active control lease.
 *
 * @param client_id Client claiming ownership.
 * @param session_token Current session token.
 *
 * @return Detailed lease-operation result.
 */
CanControlLeaseResult CanControlLease_Renew(
    uint8_t client_id,
    uint8_t session_token
);

/**
 * @brief Releases the active control lease.
 *
 * @param client_id Client claiming ownership.
 * @param session_token Current session token.
 *
 * @return Detailed lease-operation result.
 */
CanControlLeaseResult CanControlLease_Release(
    uint8_t client_id,
    uint8_t session_token
);

/**
 * @brief Invalidates the active lease for a local communication-safety event.
 *
 * This operation does not represent a client release and does not create a
 * normal command response. It is intended for conditions such as CAN bus off.
 *
 * @return true when an active owner was invalidated; otherwise false.
 */
bool CanControlLease_ForceInvalidate(void);

/**
 * @brief Updates lease expiration state.
 *
 * This function is non-blocking and shall be called repeatedly from the
 * application main loop.
 */
void CanControlLease_Process(void);

/**
 * @brief Checks whether a client and token own the active lease.
 *
 * @param client_id Client identifier to validate.
 * @param session_token Session token to validate.
 *
 * @return true when the supplied credentials own the active lease.
 */
bool CanControlLease_IsOwnedBy(
    uint8_t client_id,
    uint8_t session_token
);

/**
 * @brief Consumes one pending lease-expiration event.
 *
 * The expiration event remains pending until explicitly consumed, allowing
 * the protocol layer to perform fail-safe state handling exactly once.
 *
 * @return true when an expiration event was consumed.
 */
bool CanControlLease_ConsumeExpirationEvent(void);

/**
 * @brief Copies the current control-lease state and counters.
 *
 * @param snapshot Destination for the lease snapshot.
 *
 * @return true when the snapshot was copied; otherwise false.
 */
bool CanControlLease_GetSnapshot(
    CanControlLeaseSnapshot *snapshot
);

#endif /* CAN_CONTROL_LEASE_H */
