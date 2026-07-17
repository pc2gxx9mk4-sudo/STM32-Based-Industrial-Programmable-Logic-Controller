/**
 * @file can_control_lease.c
 * @brief Implements exclusive time-limited CAN remote-control ownership.
 */

#include "can_control_lease.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(
    CAN_CONTROL_LEASE_MIN_DURATION_MS > 0U,
    "Control lease minimum duration must be nonzero"
);

_Static_assert(
    CAN_CONTROL_LEASE_MIN_DURATION_MS <=
        CAN_CONTROL_LEASE_DEFAULT_DURATION_MS,
    "Control lease default is below the minimum"
);

_Static_assert(
    CAN_CONTROL_LEASE_DEFAULT_DURATION_MS <=
        CAN_CONTROL_LEASE_MAX_DURATION_MS,
    "Control lease default exceeds the maximum"
);

_Static_assert(
    CAN_CONTROL_LEASE_MAX_DURATION_MS <= UINT16_MAX,
    "Control lease duration exceeds wire encoding"
);

/**
 * @brief Internal control-lease runtime state.
 */
typedef struct
{
    bool initialized;
    bool active;
    bool expiration_event_pending;

    uint8_t client_id;
    uint8_t session_token;
    uint8_t next_session_token;

    uint16_t lease_duration_ms;

    uint32_t last_refresh_tick_ms;

    uint32_t acquired_count;
    uint32_t renewed_count;
    uint32_t released_count;
    uint32_t expired_count;
    uint32_t forced_invalidation_count;
    uint32_t rejected_count;
} CanControlLeaseState;

/**
 * @brief Private control-lease state.
 */
static CanControlLeaseState lease_state;

/**
 * @brief Increments one counter without unsigned wraparound.
 *
 * @param counter Counter to increment.
 */
static void CanControlLease_IncrementCounter(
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
 * @brief Records one rejected lease operation.
 */
static void CanControlLease_RecordRejection(void)
{
    CanControlLease_IncrementCounter(
        &lease_state.rejected_count
    );
}

/**
 * @brief Clears active ownership without clearing statistics.
 */
static void CanControlLease_ClearOwnership(void)
{
    lease_state.active = false;
    lease_state.client_id = 0U;
    lease_state.session_token = 0U;
    lease_state.lease_duration_ms = 0U;
    lease_state.last_refresh_tick_ms = 0U;
}

/**
 * @brief Generates the next nonzero session token.
 *
 * The token supports request correctness and stale-session rejection.
 * It is not intended to provide cryptographic authentication.
 *
 * @return Newly generated nonzero session token.
 */
static uint8_t CanControlLease_GenerateSessionToken(void)
{
    uint8_t token =
        lease_state.next_session_token;

    if (token == 0U)
    {
        token = 1U;
    }

    lease_state.next_session_token =
        (uint8_t)(token + 1U);

    if (lease_state.next_session_token == 0U)
    {
        lease_state.next_session_token = 1U;
    }

    return token;
}

/**
 * @brief Resolves and validates a requested lease duration.
 *
 * A request of zero selects the default duration.
 *
 * @param requested_duration_ms Requested duration.
 * @param effective_duration_ms Destination for resolved duration.
 *
 * @return true when the duration is valid.
 */
static bool CanControlLease_ResolveDuration(
    uint16_t requested_duration_ms,
    uint16_t *effective_duration_ms
)
{
    uint16_t resolved_duration_ms;

    if (effective_duration_ms == NULL)
    {
        return false;
    }

    if (requested_duration_ms == 0U)
    {
        resolved_duration_ms =
            CAN_CONTROL_LEASE_DEFAULT_DURATION_MS;
    }
    else
    {
        resolved_duration_ms =
            requested_duration_ms;
    }

    if ((resolved_duration_ms <
         CAN_CONTROL_LEASE_MIN_DURATION_MS) ||
        (resolved_duration_ms >
         CAN_CONTROL_LEASE_MAX_DURATION_MS))
    {
        return false;
    }

    *effective_duration_ms =
        resolved_duration_ms;

    return true;
}

/**
 * @brief Updates expiration state using wraparound-safe tick arithmetic.
 */
static void CanControlLease_UpdateExpiration(void)
{
    uint32_t elapsed_time_ms;

    if (!lease_state.initialized ||
        !lease_state.active)
    {
        return;
    }

    elapsed_time_ms =
        HAL_GetTick() -
        lease_state.last_refresh_tick_ms;

    if (elapsed_time_ms <
        (uint32_t)lease_state.lease_duration_ms)
    {
        return;
    }

    CanControlLease_ClearOwnership();

    lease_state.expiration_event_pending =
        true;

    CanControlLease_IncrementCounter(
        &lease_state.expired_count
    );
}

/**
 * @brief Validates credentials against the active lease.
 *
 * @param client_id Client identifier.
 * @param session_token Session token.
 *
 * @return Detailed validation result.
 */
static CanControlLeaseResult
CanControlLease_ValidateOwner(
    uint8_t client_id,
    uint8_t session_token
)
{
    CanControlLease_UpdateExpiration();

    if (!lease_state.initialized)
    {
        return
            CAN_CONTROL_LEASE_RESULT_NOT_INITIALIZED;
    }

    if (!lease_state.active)
    {
        return
            CAN_CONTROL_LEASE_RESULT_NOT_ACTIVE;
    }

    if (client_id !=
        lease_state.client_id)
    {
        return
            CAN_CONTROL_LEASE_RESULT_NOT_OWNER;
    }

    if ((session_token == 0U) ||
        (session_token !=
         lease_state.session_token))
    {
        return
            CAN_CONTROL_LEASE_RESULT_INVALID_TOKEN;
    }

    return
        CAN_CONTROL_LEASE_RESULT_OK;
}

void CanControlLease_Init(void)
{
    memset(
        &lease_state,
        0,
        sizeof(lease_state)
    );

    lease_state.initialized = true;
    lease_state.next_session_token = 1U;
}

CanControlLeaseResult CanControlLease_Acquire(
    uint8_t client_id,
    uint16_t requested_duration_ms,
    uint8_t *session_token,
    uint16_t *effective_duration_ms
)
{
    uint16_t resolved_duration_ms;

    CanControlLease_UpdateExpiration();

    if (!lease_state.initialized)
    {
        return
            CAN_CONTROL_LEASE_RESULT_NOT_INITIALIZED;
    }

    if ((session_token == NULL) ||
        (effective_duration_ms == NULL))
    {
        CanControlLease_RecordRejection();

        return
            CAN_CONTROL_LEASE_RESULT_INVALID_DURATION;
    }

    *session_token = 0U;
    *effective_duration_ms = 0U;

    if (client_id == 0U)
    {
        CanControlLease_RecordRejection();

        return
            CAN_CONTROL_LEASE_RESULT_INVALID_CLIENT;
    }

    /*
     * The previous timeout must first be handled by the protocol layer.
     * This prevents a newly acquired lease from being immediately affected
     * by a stale fail-safe expiration event.
     */
    if (lease_state.expiration_event_pending)
    {
        CanControlLease_RecordRejection();

        return
            CAN_CONTROL_LEASE_RESULT_EXPIRATION_PENDING;
    }

    if (lease_state.active)
    {
        CanControlLease_RecordRejection();

        return
            CAN_CONTROL_LEASE_RESULT_BUSY;
    }

    if (!CanControlLease_ResolveDuration(
            requested_duration_ms,
            &resolved_duration_ms))
    {
        CanControlLease_RecordRejection();

        return
            CAN_CONTROL_LEASE_RESULT_INVALID_DURATION;
    }

    lease_state.active = true;
    lease_state.client_id = client_id;

    lease_state.session_token =
        CanControlLease_GenerateSessionToken();

    lease_state.lease_duration_ms =
        resolved_duration_ms;

    lease_state.last_refresh_tick_ms =
        HAL_GetTick();

    CanControlLease_IncrementCounter(
        &lease_state.acquired_count
    );

    *session_token =
        lease_state.session_token;

    *effective_duration_ms =
        lease_state.lease_duration_ms;

    return
        CAN_CONTROL_LEASE_RESULT_OK;
}

CanControlLeaseResult CanControlLease_Renew(
    uint8_t client_id,
    uint8_t session_token
)
{
    const CanControlLeaseResult validation_result =
        CanControlLease_ValidateOwner(
            client_id,
            session_token
        );

    if (validation_result !=
        CAN_CONTROL_LEASE_RESULT_OK)
    {
        CanControlLease_RecordRejection();

        return validation_result;
    }

    lease_state.last_refresh_tick_ms =
        HAL_GetTick();

    CanControlLease_IncrementCounter(
        &lease_state.renewed_count
    );

    return
        CAN_CONTROL_LEASE_RESULT_OK;
}

CanControlLeaseResult CanControlLease_Release(
    uint8_t client_id,
    uint8_t session_token
)
{
    const CanControlLeaseResult validation_result =
        CanControlLease_ValidateOwner(
            client_id,
            session_token
        );

    if (validation_result !=
        CAN_CONTROL_LEASE_RESULT_OK)
    {
        CanControlLease_RecordRejection();

        return validation_result;
    }

    CanControlLease_ClearOwnership();

    CanControlLease_IncrementCounter(
        &lease_state.released_count
    );

    return
        CAN_CONTROL_LEASE_RESULT_OK;
}

bool CanControlLease_ForceInvalidate(void)
{
    CanControlLease_UpdateExpiration();

    if (!lease_state.initialized ||
        !lease_state.active)
    {
        return false;
    }

    CanControlLease_ClearOwnership();

    CanControlLease_IncrementCounter(
        &lease_state.forced_invalidation_count
    );

    return true;
}

void CanControlLease_Process(void)
{
    CanControlLease_UpdateExpiration();
}

bool CanControlLease_IsOwnedBy(
    uint8_t client_id,
    uint8_t session_token
)
{
    return
        CanControlLease_ValidateOwner(
            client_id,
            session_token
        ) ==
        CAN_CONTROL_LEASE_RESULT_OK;
}

bool CanControlLease_ConsumeExpirationEvent(void)
{
    if (!lease_state.initialized ||
        !lease_state.expiration_event_pending)
    {
        return false;
    }

    lease_state.expiration_event_pending =
        false;

    return true;
}

bool CanControlLease_GetSnapshot(
    CanControlLeaseSnapshot *snapshot
)
{
    uint32_t elapsed_time_ms;
    uint32_t remaining_duration_ms = 0U;

    if (snapshot == NULL)
    {
        return false;
    }

    CanControlLease_UpdateExpiration();

    if (lease_state.active)
    {
        elapsed_time_ms =
            HAL_GetTick() -
            lease_state.last_refresh_tick_ms;

        if (elapsed_time_ms <
            (uint32_t)lease_state.lease_duration_ms)
        {
            remaining_duration_ms =
                (uint32_t)lease_state.lease_duration_ms -
                elapsed_time_ms;
        }
    }

    memset(
        snapshot,
        0,
        sizeof(*snapshot)
    );

    snapshot->initialized =
        lease_state.initialized;

    snapshot->active =
        lease_state.active;

    snapshot->expiration_event_pending =
        lease_state.expiration_event_pending;

    snapshot->client_id =
        lease_state.client_id;

    snapshot->session_token =
        lease_state.session_token;

    snapshot->lease_duration_ms =
        lease_state.lease_duration_ms;

    if (remaining_duration_ms >
        UINT16_MAX)
    {
        snapshot->remaining_duration_ms =
            UINT16_MAX;
    }
    else
    {
        snapshot->remaining_duration_ms =
            (uint16_t)remaining_duration_ms;
    }

    snapshot->acquired_count =
        lease_state.acquired_count;

    snapshot->renewed_count =
        lease_state.renewed_count;

    snapshot->released_count =
        lease_state.released_count;

    snapshot->expired_count =
        lease_state.expired_count;

    snapshot->forced_invalidation_count =
        lease_state.forced_invalidation_count;

    snapshot->rejected_count =
        lease_state.rejected_count;

    return true;
}
