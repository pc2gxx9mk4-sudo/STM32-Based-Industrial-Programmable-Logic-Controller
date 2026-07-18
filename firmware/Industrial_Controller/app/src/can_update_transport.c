/**
 * @file can_update_transport.c
 * @brief Implements bounded CAN transfer into the update coordinator.
 */

#include "can_update_transport.h"

#include "can_addressing.h"
#include "firmware_update_coordinator.h"

#include "stm32f4xx_hal.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define CAN_UPDATE_RESPONSE_QUEUE_CAPACITY 4U
#define CAN_UPDATE_PAGE_BUFFER_CAPACITY 256U
#define CAN_UPDATE_DESCRIPTOR_BLOCK_COUNT \
    ((CAN_UPDATE_DESCRIPTOR_LENGTH + CAN_UPDATE_DATA_BYTES_PER_BLOCK - 1U) / \
     CAN_UPDATE_DATA_BYTES_PER_BLOCK)
#define CAN_UPDATE_MAX_BLOCK_INDEX 0xFFFFFFUL

#ifndef CAN_UPDATE_COUNTER_MAX
#define CAN_UPDATE_COUNTER_MAX UINT32_MAX
#endif

typedef struct
{
    bool valid;
    uint8_t client_id;
    uint8_t sequence;
    uint8_t request[CAN_UPDATE_FRAME_LENGTH];
    CanFrame response;
} CanUpdateControlCache;

typedef struct
{
    bool valid;
    uint8_t token;
    uint32_t block_index;
    uint8_t request[CAN_UPDATE_FRAME_LENGTH];
    CanFrame response;
} CanUpdateDataCache;

static CanUpdateTransportSnapshot transport_snapshot;
static uint8_t descriptor_buffer[CAN_UPDATE_DESCRIPTOR_LENGTH];
static uint8_t page_buffer[CAN_UPDATE_PAGE_BUFFER_CAPACITY];
static CanFrame response_queue[CAN_UPDATE_RESPONSE_QUEUE_CAPACITY];
static uint8_t response_queue_head;
static uint8_t response_queue_tail;
static uint8_t response_queue_count;
static CanUpdateControlCache control_cache;
static CanUpdateDataCache data_cache;
static bool explicit_abort_pending;

_Static_assert(
    CAN_UPDATE_DESCRIPTOR_BLOCK_COUNT == 29U,
    "Descriptor block count changed unexpectedly"
);
_Static_assert(
    CAN_UPDATE_PAGE_BUFFER_CAPACITY == 256U,
    "Page buffer must match staged-image maximum chunk"
);
_Static_assert(
    (STAGED_IMAGE_MAX_LENGTH_BYTES /
     CAN_UPDATE_DATA_BYTES_PER_BLOCK) <= CAN_UPDATE_MAX_BLOCK_INDEX,
    "Maximum staged image does not fit the update block index"
);

static void CanUpdateTransport_Increment(uint32_t *counter)
{
    if ((counter != NULL) && (*counter < CAN_UPDATE_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static uint32_t CanUpdateTransport_ReadU24(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U);
}

static uint32_t CanUpdateTransport_ReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void CanUpdateTransport_WriteU24(
    uint8_t *bytes,
    uint32_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
}

static bool CanUpdateTransport_QueueHasSpace(void)
{
    return response_queue_count < CAN_UPDATE_RESPONSE_QUEUE_CAPACITY;
}

static bool CanUpdateTransport_Enqueue(const CanFrame *frame)
{
    if ((frame == NULL) || !CanUpdateTransport_QueueHasSpace())
    {
        return false;
    }

    response_queue[response_queue_tail] = *frame;
    response_queue_tail = (uint8_t)(
        (response_queue_tail + 1U) %
        CAN_UPDATE_RESPONSE_QUEUE_CAPACITY
    );
    response_queue_count++;
    transport_snapshot.response_queue_depth = response_queue_count;
    return true;
}

static uint16_t CanUpdateTransport_GetStateDetail(void)
{
    if ((transport_snapshot.state ==
         CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR) ||
        (transport_snapshot.state ==
         CAN_UPDATE_STATE_DESCRIPTOR_READY))
    {
        return (uint16_t)transport_snapshot.next_descriptor_block;
    }

    const uint32_t pages =
        transport_snapshot.image_bytes_received / 256U;
    return (uint16_t)((pages > UINT16_MAX) ? UINT16_MAX : pages);
}

static CanFrame CanUpdateTransport_BuildControlResponse(
    uint8_t sequence,
    uint8_t opcode,
    CanUpdateResult result
)
{
    const uint16_t detail = CanUpdateTransport_GetStateDetail();
    CanFrame response = {0};

    response.id = CanAddressing_GetUpdateResponseId();
    response.id_type = CAN_ID_STANDARD;
    response.data_length = CAN_UPDATE_FRAME_LENGTH;
    response.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    response.data[1] = sequence;
    response.data[2] = opcode;
    response.data[3] = (uint8_t)result;
    response.data[4] = transport_snapshot.session_token;
    response.data[5] = (uint8_t)transport_snapshot.state;
    response.data[6] = (uint8_t)(detail & 0xFFU);
    response.data[7] = (uint8_t)((detail >> 8U) & 0xFFU);
    return response;
}

static CanFrame CanUpdateTransport_BuildDataResponse(
    uint32_t received_block,
    uint8_t token,
    CanUpdateResult result,
    uint32_t next_block
)
{
    CanFrame response = {0};

    response.id = CanAddressing_GetUpdateResponseId();
    response.id_type = CAN_ID_STANDARD;
    response.data_length = CAN_UPDATE_FRAME_LENGTH;
    response.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    response.data[1] = (uint8_t)(received_block & 0xFFU);
    response.data[2] = (uint8_t)CAN_UPDATE_OPCODE_DATA_ACK;
    response.data[3] = (uint8_t)result;
    response.data[4] = token;
    CanUpdateTransport_WriteU24(&response.data[5], next_block);
    return response;
}

static CanUpdateResult CanUpdateTransport_MapCoordinatorResult(
    FirmwareUpdateResult result
)
{
    switch (result)
    {
        case FIRMWARE_UPDATE_RESULT_SUCCESS:
        case FIRMWARE_UPDATE_RESULT_IN_PROGRESS:
            return CAN_UPDATE_RESULT_OK;
        case FIRMWARE_UPDATE_RESULT_INVALID_ARGUMENT:
            return CAN_UPDATE_RESULT_INVALID_PARAMETER;
        case FIRMWARE_UPDATE_RESULT_OUT_OF_ORDER:
            return CAN_UPDATE_RESULT_OUT_OF_ORDER;
        case FIRMWARE_UPDATE_RESULT_UNAUTHORIZED:
        case FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST:
            return CAN_UPDATE_RESULT_UNAUTHORIZED;
        case FIRMWARE_UPDATE_RESULT_NOT_READY:
            return CAN_UPDATE_RESULT_NOT_READY;
        case FIRMWARE_UPDATE_RESULT_BUSY:
            return CAN_UPDATE_RESULT_BUSY;
        case FIRMWARE_UPDATE_RESULT_INVALID_SESSION:
            return CAN_UPDATE_RESULT_INVALID_SESSION;
        case FIRMWARE_UPDATE_RESULT_TIMEOUT:
            return CAN_UPDATE_RESULT_TIMEOUT;
        case FIRMWARE_UPDATE_RESULT_CRC_MISMATCH:
        case FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE:
        case FIRMWARE_UPDATE_RESULT_RECOVERY_CONFLICT:
            return CAN_UPDATE_RESULT_STORAGE_FAILURE;
        case FIRMWARE_UPDATE_RESULT_ABORTED:
            return CAN_UPDATE_RESULT_OK;
        case FIRMWARE_UPDATE_RESULT_NONE:
        case FIRMWARE_UPDATE_RESULT_INVALID_CONFIGURATION:
        case FIRMWARE_UPDATE_RESULT_INTERNAL_ERROR:
        default:
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
    }
}

static void CanUpdateTransport_ClearTransfer(void)
{
    memset(descriptor_buffer, 0, sizeof(descriptor_buffer));
    memset(page_buffer, 0, sizeof(page_buffer));
    memset(&data_cache, 0, sizeof(data_cache));
    transport_snapshot.descriptor_active = false;
    transport_snapshot.session_active = false;
    transport_snapshot.client_id = 0U;
    transport_snapshot.session_token = 0U;
    transport_snapshot.target_slot = (uint8_t)STAGED_IMAGE_SLOT_NONE;
    transport_snapshot.descriptor_bytes_received = 0U;
    transport_snapshot.image_bytes_received = 0U;
    transport_snapshot.expected_image_length = 0U;
    transport_snapshot.page_buffer_length = 0U;
    transport_snapshot.next_descriptor_block = 0U;
    transport_snapshot.next_image_block = 0U;
}

static bool CanUpdateTransport_ParseDescriptor(
    StagedImageManifest *manifest
)
{
    if (manifest == NULL)
    {
        return false;
    }

    memset(manifest, 0, sizeof(*manifest));
    manifest->signature_algorithm = descriptor_buffer[0];
    manifest->signing_key_id = descriptor_buffer[1];
    manifest->firmware_version =
        CanUpdateTransport_ReadU32(&descriptor_buffer[2]);
    manifest->target_id =
        CanUpdateTransport_ReadU32(&descriptor_buffer[6]);
    manifest->image_length =
        CanUpdateTransport_ReadU32(&descriptor_buffer[10]);
    manifest->image_crc32 =
        CanUpdateTransport_ReadU32(&descriptor_buffer[14]);
    memcpy(manifest->image_sha256,
           &descriptor_buffer[18],
           STAGED_IMAGE_SHA256_LENGTH);
    memcpy(manifest->signature,
           &descriptor_buffer[50],
           STAGED_IMAGE_SIGNATURE_LENGTH);

    return (manifest->signature_algorithm != 0U) &&
           (manifest->signing_key_id != 0U) &&
           (manifest->firmware_version != 0U) &&
           (manifest->target_id != 0U) &&
           (manifest->image_length != 0U) &&
           (manifest->image_length <= STAGED_IMAGE_MAX_LENGTH_BYTES);
}

static CanUpdateResult CanUpdateTransport_BeginDescriptor(
    const CanFrame *frame
)
{
    FirmwareUpdateCoordinatorSnapshot coordinator;

    if ((frame->data[3] == 0U) ||
        (frame->data[4] != 0U) ||
        (frame->data[5] > (uint8_t)STAGED_IMAGE_SLOT_B))
    {
        return CAN_UPDATE_RESULT_INVALID_PARAMETER;
    }

    if (frame->data[6] != CAN_UPDATE_DESCRIPTOR_FORMAT)
    {
        return CAN_UPDATE_RESULT_INVALID_PARAMETER;
    }

    if (frame->data[7] != 0U)
    {
        return CAN_UPDATE_RESULT_RESERVED_NONZERO;
    }

    if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
    {
        return CAN_UPDATE_RESULT_INTERNAL_ERROR;
    }

    if (!coordinator.authorized_now)
    {
        return CAN_UPDATE_RESULT_UNAUTHORIZED;
    }

    if (!coordinator.ready)
    {
        return CAN_UPDATE_RESULT_NOT_READY;
    }

    if (coordinator.session_active ||
        (coordinator.state == FIRMWARE_UPDATE_STATE_ABORTING) ||
        (coordinator.state == FIRMWARE_UPDATE_STATE_FINALIZING))
    {
        return CAN_UPDATE_RESULT_BUSY;
    }

    CanUpdateTransport_ClearTransfer();
    transport_snapshot.descriptor_active = true;
    transport_snapshot.client_id = frame->data[3];
    transport_snapshot.target_slot = frame->data[5];
    transport_snapshot.state =
        CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR;
    transport_snapshot.last_result = CAN_UPDATE_RESULT_OK;
    explicit_abort_pending = false;
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_Open(
    const CanFrame *frame
)
{
    StagedImageManifest manifest;
    uint8_t token = 0U;

    if ((frame->data[3] == 0U) ||
        (frame->data[4] != 0U))
    {
        return CAN_UPDATE_RESULT_INVALID_PARAMETER;
    }

    if ((frame->data[5] != 0U) ||
        (frame->data[6] != 0U) ||
        (frame->data[7] != 0U))
    {
        return CAN_UPDATE_RESULT_RESERVED_NONZERO;
    }

    if ((transport_snapshot.state !=
         CAN_UPDATE_STATE_DESCRIPTOR_READY) ||
        !transport_snapshot.descriptor_active)
    {
        return CAN_UPDATE_RESULT_NOT_READY;
    }

    if (frame->data[3] != transport_snapshot.client_id)
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if (!CanUpdateTransport_ParseDescriptor(&manifest))
    {
        return CAN_UPDATE_RESULT_INVALID_PARAMETER;
    }

    if (!FirmwareUpdateCoordinator_Open(
            transport_snapshot.client_id,
            (StagedImageSlot)transport_snapshot.target_slot,
            &manifest,
            HAL_GetTick(),
            &token))
    {
        FirmwareUpdateCoordinatorSnapshot coordinator;
        if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
        {
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
        }
        return CanUpdateTransport_MapCoordinatorResult(
            coordinator.last_result
        );
    }

    memset(descriptor_buffer, 0, sizeof(descriptor_buffer));
    memset(&data_cache, 0, sizeof(data_cache));
    transport_snapshot.descriptor_active = false;
    transport_snapshot.session_active = true;
    transport_snapshot.session_token = token;
    transport_snapshot.expected_image_length = manifest.image_length;
    transport_snapshot.image_bytes_received = 0U;
    transport_snapshot.page_buffer_length = 0U;
    transport_snapshot.next_image_block = 0U;
    transport_snapshot.state = CAN_UPDATE_STATE_PREPARING;
    return CAN_UPDATE_RESULT_OK;
}

static bool CanUpdateTransport_ControlOwnerMatches(
    const CanFrame *frame
)
{
    return transport_snapshot.session_active &&
           (frame->data[3] == transport_snapshot.client_id) &&
           (frame->data[4] == transport_snapshot.session_token) &&
           (frame->data[4] != 0U);
}

static CanUpdateResult CanUpdateTransport_KeepAlive(
    const CanFrame *frame
)
{
    if ((frame->data[5] != 0U) ||
        (frame->data[6] != 0U) ||
        (frame->data[7] != 0U))
    {
        return CAN_UPDATE_RESULT_RESERVED_NONZERO;
    }

    if (!CanUpdateTransport_ControlOwnerMatches(frame))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if (!FirmwareUpdateCoordinator_KeepAlive(
            transport_snapshot.client_id,
            transport_snapshot.session_token,
            HAL_GetTick()))
    {
        FirmwareUpdateCoordinatorSnapshot coordinator;
        if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
        {
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
        }
        return CanUpdateTransport_MapCoordinatorResult(
            coordinator.last_result
        );
    }
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_Finalize(
    const CanFrame *frame
)
{
    if ((frame->data[5] != 0U) ||
        (frame->data[6] != 0U) ||
        (frame->data[7] != 0U))
    {
        return CAN_UPDATE_RESULT_RESERVED_NONZERO;
    }

    if (!CanUpdateTransport_ControlOwnerMatches(frame))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if (transport_snapshot.state !=
        CAN_UPDATE_STATE_READY_TO_FINALIZE)
    {
        return CAN_UPDATE_RESULT_BUSY;
    }

    if (!FirmwareUpdateCoordinator_Finalize(
            transport_snapshot.client_id,
            transport_snapshot.session_token,
            HAL_GetTick()))
    {
        FirmwareUpdateCoordinatorSnapshot coordinator;
        if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
        {
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
        }
        return CanUpdateTransport_MapCoordinatorResult(
            coordinator.last_result
        );
    }

    transport_snapshot.state = CAN_UPDATE_STATE_FINALIZING;
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_Abort(
    const CanFrame *frame
)
{
    if ((frame->data[5] != 0U) ||
        (frame->data[6] != 0U) ||
        (frame->data[7] != 0U))
    {
        return CAN_UPDATE_RESULT_RESERVED_NONZERO;
    }

    if (transport_snapshot.descriptor_active &&
        !transport_snapshot.session_active)
    {
        if ((frame->data[3] != transport_snapshot.client_id) ||
            (frame->data[4] != 0U))
        {
            return CAN_UPDATE_RESULT_INVALID_SESSION;
        }

        CanUpdateTransport_ClearTransfer();
        transport_snapshot.state = CAN_UPDATE_STATE_IDLE;
        return CAN_UPDATE_RESULT_OK;
    }

    if (!CanUpdateTransport_ControlOwnerMatches(frame))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if (!FirmwareUpdateCoordinator_Abort(
            transport_snapshot.client_id,
            transport_snapshot.session_token))
    {
        FirmwareUpdateCoordinatorSnapshot coordinator;
        if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
        {
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
        }
        return CanUpdateTransport_MapCoordinatorResult(
            coordinator.last_result
        );
    }

    explicit_abort_pending = true;
    transport_snapshot.state = CAN_UPDATE_STATE_ABORTING;
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_GetStatus(
    const CanFrame *frame
)
{
    if ((frame->data[3] == 0U) ||
        (frame->data[5] != 0U) ||
        (frame->data[6] != 0U) ||
        (frame->data[7] != 0U))
    {
        return CAN_UPDATE_RESULT_INVALID_PARAMETER;
    }

    if ((frame->data[4] != 0U) &&
        !CanUpdateTransport_ControlOwnerMatches(frame))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_ExecuteControl(
    const CanFrame *frame
)
{
    switch ((CanUpdateOpcode)frame->data[2])
    {
        case CAN_UPDATE_OPCODE_BEGIN_DESCRIPTOR:
            return CanUpdateTransport_BeginDescriptor(frame);
        case CAN_UPDATE_OPCODE_OPEN:
            return CanUpdateTransport_Open(frame);
        case CAN_UPDATE_OPCODE_KEEPALIVE:
            return CanUpdateTransport_KeepAlive(frame);
        case CAN_UPDATE_OPCODE_FINALIZE:
            return CanUpdateTransport_Finalize(frame);
        case CAN_UPDATE_OPCODE_ABORT:
            return CanUpdateTransport_Abort(frame);
        case CAN_UPDATE_OPCODE_GET_STATUS:
            return CanUpdateTransport_GetStatus(frame);
        case CAN_UPDATE_OPCODE_DATA_ACK:
        default:
            return CAN_UPDATE_RESULT_UNSUPPORTED_OPCODE;
    }
}

static void CanUpdateTransport_HandleControl(const CanFrame *frame)
{
    CanUpdateResult result;
    CanFrame response;

    CanUpdateTransport_Increment(&transport_snapshot.control_requests);

    if (!CanUpdateTransport_QueueHasSpace())
    {
        CanUpdateTransport_Increment(&transport_snapshot.queue_full_drops);
        return;
    }

    if (frame->data_length != CAN_UPDATE_FRAME_LENGTH)
    {
        response = CanUpdateTransport_BuildControlResponse(
            (frame->data_length > 1U) ? frame->data[1] : 0U,
            (frame->data_length > 2U) ? frame->data[2] : 0U,
            CAN_UPDATE_RESULT_INVALID_LENGTH
        );
        (void)CanUpdateTransport_Enqueue(&response);
        CanUpdateTransport_Increment(&transport_snapshot.malformed_requests);
        return;
    }

    if (control_cache.valid &&
        (control_cache.client_id == frame->data[3]) &&
        (control_cache.sequence == frame->data[1]))
    {
        if (memcmp(control_cache.request, frame->data,
                   CAN_UPDATE_FRAME_LENGTH) == 0)
        {
            (void)CanUpdateTransport_Enqueue(&control_cache.response);
            CanUpdateTransport_Increment(
                &transport_snapshot.duplicate_replays
            );
        }
        else
        {
            response = CanUpdateTransport_BuildControlResponse(
                frame->data[1],
                frame->data[2],
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT
            );
            (void)CanUpdateTransport_Enqueue(&response);
            transport_snapshot.last_result =
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT;
            CanUpdateTransport_Increment(
                &transport_snapshot.duplicate_conflicts
            );
        }
        return;
    }

    if (frame->data[0] != CAN_UPDATE_PROTOCOL_VERSION)
    {
        result = CAN_UPDATE_RESULT_INVALID_VERSION;
        CanUpdateTransport_Increment(&transport_snapshot.malformed_requests);
    }
    else
    {
        result = CanUpdateTransport_ExecuteControl(frame);
        if (result == CAN_UPDATE_RESULT_OK)
        {
            CanUpdateTransport_Increment(
                &transport_snapshot.accepted_control_requests
            );
        }
    }

    transport_snapshot.last_result = result;
    response = CanUpdateTransport_BuildControlResponse(
        frame->data[1], frame->data[2], result
    );
    if (CanUpdateTransport_Enqueue(&response))
    {
        control_cache.valid = true;
        control_cache.client_id = frame->data[3];
        control_cache.sequence = frame->data[1];
        memcpy(control_cache.request, frame->data,
               CAN_UPDATE_FRAME_LENGTH);
        control_cache.response = response;
    }
}

static CanUpdateResult CanUpdateTransport_AcceptDescriptorBlock(
    const CanFrame *frame,
    uint32_t block_index
)
{
    if (!transport_snapshot.descriptor_active ||
        (transport_snapshot.state !=
         CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR) ||
        (frame->data[0] != 0U))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if (block_index != transport_snapshot.next_descriptor_block)
    {
        return CAN_UPDATE_RESULT_OUT_OF_ORDER;
    }

    const uint32_t offset =
        block_index * CAN_UPDATE_DATA_BYTES_PER_BLOCK;
    if (offset >= CAN_UPDATE_DESCRIPTOR_LENGTH)
    {
        return CAN_UPDATE_RESULT_OUT_OF_ORDER;
    }

    uint32_t valid_length =
        CAN_UPDATE_DESCRIPTOR_LENGTH - offset;
    if (valid_length > CAN_UPDATE_DATA_BYTES_PER_BLOCK)
    {
        valid_length = CAN_UPDATE_DATA_BYTES_PER_BLOCK;
    }

    for (uint32_t index = valid_length;
         index < CAN_UPDATE_DATA_BYTES_PER_BLOCK;
         index++)
    {
        if (frame->data[4U + index] != 0U)
        {
            return CAN_UPDATE_RESULT_INVALID_PARAMETER;
        }
    }

    memcpy(&descriptor_buffer[offset], &frame->data[4], valid_length);
    transport_snapshot.descriptor_bytes_received =
        (uint16_t)(offset + valid_length);
    transport_snapshot.next_descriptor_block++;

    if (transport_snapshot.descriptor_bytes_received ==
        CAN_UPDATE_DESCRIPTOR_LENGTH)
    {
        transport_snapshot.state = CAN_UPDATE_STATE_DESCRIPTOR_READY;
    }
    return CAN_UPDATE_RESULT_OK;
}

static CanUpdateResult CanUpdateTransport_AcceptImageBlock(
    const CanFrame *frame,
    uint32_t block_index
)
{
    uint8_t candidate_page[CAN_UPDATE_PAGE_BUFFER_CAPACITY];

    if (!transport_snapshot.session_active ||
        (frame->data[0] == 0U) ||
        (frame->data[0] != transport_snapshot.session_token))
    {
        return CAN_UPDATE_RESULT_INVALID_SESSION;
    }

    if ((transport_snapshot.state !=
         CAN_UPDATE_STATE_READY_FOR_IMAGE) &&
        (transport_snapshot.state !=
         CAN_UPDATE_STATE_RECEIVING_IMAGE))
    {
        return CAN_UPDATE_RESULT_BUSY;
    }

    if (block_index != transport_snapshot.next_image_block)
    {
        return CAN_UPDATE_RESULT_OUT_OF_ORDER;
    }

    if (transport_snapshot.image_bytes_received >=
        transport_snapshot.expected_image_length)
    {
        return CAN_UPDATE_RESULT_OUT_OF_ORDER;
    }

    uint32_t valid_length =
        transport_snapshot.expected_image_length -
        transport_snapshot.image_bytes_received;
    if (valid_length > CAN_UPDATE_DATA_BYTES_PER_BLOCK)
    {
        valid_length = CAN_UPDATE_DATA_BYTES_PER_BLOCK;
    }

    for (uint32_t index = valid_length;
         index < CAN_UPDATE_DATA_BYTES_PER_BLOCK;
         index++)
    {
        if (frame->data[4U + index] != 0U)
        {
            return CAN_UPDATE_RESULT_INVALID_PARAMETER;
        }
    }

    const uint32_t new_buffer_length =
        (uint32_t)transport_snapshot.page_buffer_length + valid_length;
    if (new_buffer_length > CAN_UPDATE_PAGE_BUFFER_CAPACITY)
    {
        return CAN_UPDATE_RESULT_INTERNAL_ERROR;
    }

    const bool flush_page =
        (new_buffer_length == CAN_UPDATE_PAGE_BUFFER_CAPACITY) ||
        ((transport_snapshot.image_bytes_received + valid_length) ==
         transport_snapshot.expected_image_length);

    if (flush_page)
    {
        memcpy(candidate_page, page_buffer,
               transport_snapshot.page_buffer_length);
        memcpy(&candidate_page[transport_snapshot.page_buffer_length],
               &frame->data[4], valid_length);
        const uint32_t page_offset =
            transport_snapshot.image_bytes_received -
            transport_snapshot.page_buffer_length;

        if (!FirmwareUpdateCoordinator_Write(
                transport_snapshot.client_id,
                transport_snapshot.session_token,
                page_offset,
                candidate_page,
                new_buffer_length,
                HAL_GetTick()))
        {
            FirmwareUpdateCoordinatorSnapshot coordinator;
            if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
            {
                return CAN_UPDATE_RESULT_INTERNAL_ERROR;
            }
            return CanUpdateTransport_MapCoordinatorResult(
                coordinator.last_result
            );
        }
    }
    else if (!FirmwareUpdateCoordinator_KeepAlive(
                 transport_snapshot.client_id,
                 transport_snapshot.session_token,
                 HAL_GetTick()))
    {
        FirmwareUpdateCoordinatorSnapshot coordinator;
        if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
        {
            return CAN_UPDATE_RESULT_INTERNAL_ERROR;
        }
        return CanUpdateTransport_MapCoordinatorResult(
            coordinator.last_result
        );
    }

    transport_snapshot.image_bytes_received += valid_length;
    transport_snapshot.next_image_block++;

    if (flush_page)
    {
        memset(page_buffer, 0, sizeof(page_buffer));
        transport_snapshot.page_buffer_length = 0U;
        transport_snapshot.state = CAN_UPDATE_STATE_WRITING;
    }
    else
    {
        memcpy(&page_buffer[transport_snapshot.page_buffer_length],
               &frame->data[4], valid_length);
        transport_snapshot.page_buffer_length =
            (uint16_t)new_buffer_length;
        transport_snapshot.state =
            CAN_UPDATE_STATE_RECEIVING_IMAGE;
    }
    return CAN_UPDATE_RESULT_OK;
}

static void CanUpdateTransport_HandleData(const CanFrame *frame)
{
    CanUpdateResult result;
    CanFrame response;
    uint32_t block_index = 0U;
    uint32_t next_block = 0U;

    CanUpdateTransport_Increment(&transport_snapshot.data_requests);

    if (!CanUpdateTransport_QueueHasSpace())
    {
        CanUpdateTransport_Increment(&transport_snapshot.queue_full_drops);
        return;
    }

    if (frame->data_length == CAN_UPDATE_FRAME_LENGTH)
    {
        block_index = CanUpdateTransport_ReadU24(&frame->data[1]);
    }

    if (frame->data_length != CAN_UPDATE_FRAME_LENGTH)
    {
        result = CAN_UPDATE_RESULT_INVALID_LENGTH;
        CanUpdateTransport_Increment(&transport_snapshot.malformed_requests);
        response = CanUpdateTransport_BuildDataResponse(
            block_index,
            (frame->data_length > 0U) ? frame->data[0] : 0U,
            result,
            0U
        );
        (void)CanUpdateTransport_Enqueue(&response);
        return;
    }

    if (data_cache.valid &&
        (data_cache.token == frame->data[0]) &&
        (data_cache.block_index == block_index))
    {
        if (memcmp(data_cache.request, frame->data,
                   CAN_UPDATE_FRAME_LENGTH) == 0)
        {
            (void)CanUpdateTransport_Enqueue(&data_cache.response);
            CanUpdateTransport_Increment(
                &transport_snapshot.duplicate_replays
            );
        }
        else
        {
            next_block = (frame->data[0] == 0U) ?
                transport_snapshot.next_descriptor_block :
                transport_snapshot.next_image_block;
            response = CanUpdateTransport_BuildDataResponse(
                block_index,
                frame->data[0],
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT,
                next_block
            );
            (void)CanUpdateTransport_Enqueue(&response);
            transport_snapshot.last_result =
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT;
            CanUpdateTransport_Increment(
                &transport_snapshot.duplicate_conflicts
            );
        }
        return;
    }

    if (frame->data[0] == 0U)
    {
        result = CanUpdateTransport_AcceptDescriptorBlock(
            frame, block_index
        );
        next_block = transport_snapshot.next_descriptor_block;
    }
    else
    {
        result = CanUpdateTransport_AcceptImageBlock(
            frame, block_index
        );
        next_block = transport_snapshot.next_image_block;
    }

    if (result == CAN_UPDATE_RESULT_OK)
    {
        CanUpdateTransport_Increment(
            &transport_snapshot.accepted_data_blocks
        );
    }
    else if (result == CAN_UPDATE_RESULT_OUT_OF_ORDER)
    {
        CanUpdateTransport_Increment(
            &transport_snapshot.out_of_order_blocks
        );
    }

    transport_snapshot.last_result = result;
    response = CanUpdateTransport_BuildDataResponse(
        block_index, frame->data[0], result, next_block
    );
    if (CanUpdateTransport_Enqueue(&response) &&
        (result == CAN_UPDATE_RESULT_OK))
    {
        data_cache.valid = true;
        data_cache.token = frame->data[0];
        data_cache.block_index = block_index;
        memcpy(data_cache.request, frame->data,
               CAN_UPDATE_FRAME_LENGTH);
        data_cache.response = response;
    }
}

static void CanUpdateTransport_ObserveCoordinator(void)
{
    FirmwareUpdateCoordinatorSnapshot coordinator;

    if (!FirmwareUpdateCoordinator_GetSnapshot(&coordinator))
    {
        transport_snapshot.state = CAN_UPDATE_STATE_FAILED;
        transport_snapshot.last_result =
            CAN_UPDATE_RESULT_INTERNAL_ERROR;
        transport_snapshot.session_active = false;
        CanUpdateTransport_Increment(
            &transport_snapshot.coordinator_failures
        );
        return;
    }

    if (!transport_snapshot.session_active &&
        !explicit_abort_pending)
    {
        return;
    }

    switch (coordinator.state)
    {
        case FIRMWARE_UPDATE_STATE_PREPARING:
            transport_snapshot.state = CAN_UPDATE_STATE_PREPARING;
            break;
        case FIRMWARE_UPDATE_STATE_READY_FOR_DATA:
            if (transport_snapshot.image_bytes_received ==
                transport_snapshot.expected_image_length)
            {
                transport_snapshot.state =
                    CAN_UPDATE_STATE_READY_TO_FINALIZE;
            }
            else if (transport_snapshot.image_bytes_received == 0U)
            {
                transport_snapshot.state =
                    CAN_UPDATE_STATE_READY_FOR_IMAGE;
            }
            else
            {
                transport_snapshot.state =
                    CAN_UPDATE_STATE_RECEIVING_IMAGE;
            }
            break;
        case FIRMWARE_UPDATE_STATE_WRITING:
            transport_snapshot.state = CAN_UPDATE_STATE_WRITING;
            break;
        case FIRMWARE_UPDATE_STATE_FINALIZING:
            transport_snapshot.state = CAN_UPDATE_STATE_FINALIZING;
            break;
        case FIRMWARE_UPDATE_STATE_ABORTING:
            transport_snapshot.state = CAN_UPDATE_STATE_ABORTING;
            break;
        case FIRMWARE_UPDATE_STATE_COMPLETE:
            transport_snapshot.state = CAN_UPDATE_STATE_COMPLETE;
            transport_snapshot.last_result = CAN_UPDATE_RESULT_OK;
            transport_snapshot.session_active = false;
            transport_snapshot.session_token = 0U;
            memset(page_buffer, 0, sizeof(page_buffer));
            transport_snapshot.page_buffer_length = 0U;
            explicit_abort_pending = false;
            break;
        case FIRMWARE_UPDATE_STATE_FAILED:
            transport_snapshot.state = CAN_UPDATE_STATE_FAILED;
            transport_snapshot.last_result =
                CanUpdateTransport_MapCoordinatorResult(
                    coordinator.last_result
                );
            transport_snapshot.session_active = false;
            transport_snapshot.session_token = 0U;
            memset(page_buffer, 0, sizeof(page_buffer));
            transport_snapshot.page_buffer_length = 0U;
            explicit_abort_pending = false;
            CanUpdateTransport_Increment(
                &transport_snapshot.coordinator_failures
            );
            break;
        case FIRMWARE_UPDATE_STATE_IDLE:
            if (explicit_abort_pending)
            {
                CanUpdateTransport_ClearTransfer();
                transport_snapshot.state = CAN_UPDATE_STATE_IDLE;
                transport_snapshot.last_result = CAN_UPDATE_RESULT_OK;
                explicit_abort_pending = false;
            }
            else if (transport_snapshot.session_active)
            {
                transport_snapshot.state = CAN_UPDATE_STATE_FAILED;
                transport_snapshot.last_result =
                    CanUpdateTransport_MapCoordinatorResult(
                        coordinator.last_result
                    );
                transport_snapshot.session_active = false;
                transport_snapshot.session_token = 0U;
                memset(page_buffer, 0, sizeof(page_buffer));
                transport_snapshot.page_buffer_length = 0U;
                CanUpdateTransport_Increment(
                    &transport_snapshot.coordinator_failures
                );
            }
            break;
        case FIRMWARE_UPDATE_STATE_DISABLED:
        default:
            break;
    }
}

bool CanUpdateTransport_Init(void)
{
    const uint32_t prior_attempts =
        transport_snapshot.initialization_attempts;
    FirmwareUpdateCoordinatorSnapshot coordinator;

    memset(&transport_snapshot, 0, sizeof(transport_snapshot));
    memset(descriptor_buffer, 0, sizeof(descriptor_buffer));
    memset(page_buffer, 0, sizeof(page_buffer));
    memset(response_queue, 0, sizeof(response_queue));
    memset(&control_cache, 0, sizeof(control_cache));
    memset(&data_cache, 0, sizeof(data_cache));
    response_queue_head = 0U;
    response_queue_tail = 0U;
    response_queue_count = 0U;
    explicit_abort_pending = false;
    transport_snapshot.initialization_attempts = prior_attempts;
    CanUpdateTransport_Increment(
        &transport_snapshot.initialization_attempts
    );
    transport_snapshot.state = CAN_UPDATE_STATE_DISABLED;
    transport_snapshot.target_slot =
        (uint8_t)STAGED_IMAGE_SLOT_NONE;

    if (!CanService_IsReady() ||
        !FirmwareUpdateCoordinator_GetSnapshot(&coordinator) ||
        !coordinator.initialized)
    {
        transport_snapshot.last_result = CAN_UPDATE_RESULT_NOT_READY;
        return false;
    }

    transport_snapshot.initialized = true;
    transport_snapshot.ready = true;
    transport_snapshot.state = CAN_UPDATE_STATE_IDLE;
    transport_snapshot.last_result = CAN_UPDATE_RESULT_OK;
    return true;
}

bool CanUpdateTransport_HandleFrame(const CanFrame *frame)
{
    if (frame == NULL)
    {
        return false;
    }

    if ((frame->id_type != CAN_ID_STANDARD) ||
        ((frame->id != CanAddressing_GetUpdateControlRequestId()) &&
         (frame->id != CanAddressing_GetUpdateDataRequestId()) &&
         (frame->id != CanAddressing_GetUpdateResponseId())))
    {
        return false;
    }

    if (frame->id == CanAddressing_GetUpdateResponseId())
    {
        if ((frame->data_length == CAN_UPDATE_FRAME_LENGTH) &&
            (frame->data[0] == CAN_UPDATE_PROTOCOL_VERSION))
        {
            CanUpdateTransport_Increment(
                &transport_snapshot.observed_loopback_responses
            );
        }
        else
        {
            CanUpdateTransport_Increment(
                &transport_snapshot.malformed_requests
            );
        }
        return true;
    }

    if (!transport_snapshot.ready)
    {
        return true;
    }

    if (frame->id == CanAddressing_GetUpdateControlRequestId())
    {
        CanUpdateTransport_HandleControl(frame);
    }
    else
    {
        CanUpdateTransport_HandleData(frame);
    }
    return true;
}

void CanUpdateTransport_Process(void)
{
    if (!transport_snapshot.initialized)
    {
        return;
    }

    if (response_queue_count > 0U)
    {
        CanUpdateTransport_Increment(
            &transport_snapshot.transmit_attempts
        );
        if (CanService_Send(&response_queue[response_queue_head]))
        {
            response_queue_head = (uint8_t)(
                (response_queue_head + 1U) %
                CAN_UPDATE_RESPONSE_QUEUE_CAPACITY
            );
            response_queue_count--;
            transport_snapshot.response_queue_depth =
                response_queue_count;
            CanUpdateTransport_Increment(
                &transport_snapshot.successful_transmissions
            );
        }
        else
        {
            CanUpdateTransport_Increment(
                &transport_snapshot.failed_transmit_attempts
            );
        }
    }

    CanUpdateTransport_ObserveCoordinator();
}

bool CanUpdateTransport_IsReady(void)
{
    return transport_snapshot.ready;
}

bool CanUpdateTransport_GetSnapshot(
    CanUpdateTransportSnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }
    *snapshot = transport_snapshot;
    return true;
}

const char *CanUpdateTransport_StateToString(CanUpdateState state)
{
    switch (state)
    {
        case CAN_UPDATE_STATE_DISABLED: return "DISABLED";
        case CAN_UPDATE_STATE_IDLE: return "IDLE";
        case CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR:
            return "RECEIVING_DESCRIPTOR";
        case CAN_UPDATE_STATE_DESCRIPTOR_READY: return "DESCRIPTOR_READY";
        case CAN_UPDATE_STATE_PREPARING: return "PREPARING";
        case CAN_UPDATE_STATE_READY_FOR_IMAGE: return "READY_FOR_IMAGE";
        case CAN_UPDATE_STATE_RECEIVING_IMAGE: return "RECEIVING_IMAGE";
        case CAN_UPDATE_STATE_WRITING: return "WRITING";
        case CAN_UPDATE_STATE_READY_TO_FINALIZE:
            return "READY_TO_FINALIZE";
        case CAN_UPDATE_STATE_FINALIZING: return "FINALIZING";
        case CAN_UPDATE_STATE_ABORTING: return "ABORTING";
        case CAN_UPDATE_STATE_COMPLETE: return "COMPLETE";
        case CAN_UPDATE_STATE_FAILED: return "FAILED";
        default: return "UNKNOWN";
    }
}

const char *CanUpdateTransport_ResultToString(CanUpdateResult result)
{
    switch (result)
    {
        case CAN_UPDATE_RESULT_OK: return "OK";
        case CAN_UPDATE_RESULT_INVALID_VERSION: return "INVALID_VERSION";
        case CAN_UPDATE_RESULT_INVALID_LENGTH: return "INVALID_LENGTH";
        case CAN_UPDATE_RESULT_UNSUPPORTED_OPCODE:
            return "UNSUPPORTED_OPCODE";
        case CAN_UPDATE_RESULT_INVALID_PARAMETER: return "INVALID_PARAMETER";
        case CAN_UPDATE_RESULT_RESERVED_NONZERO: return "RESERVED_NONZERO";
        case CAN_UPDATE_RESULT_BUSY: return "BUSY";
        case CAN_UPDATE_RESULT_INVALID_SESSION: return "INVALID_SESSION";
        case CAN_UPDATE_RESULT_UNAUTHORIZED: return "UNAUTHORIZED";
        case CAN_UPDATE_RESULT_NOT_READY: return "NOT_READY";
        case CAN_UPDATE_RESULT_OUT_OF_ORDER: return "OUT_OF_ORDER";
        case CAN_UPDATE_RESULT_INTERNAL_ERROR: return "INTERNAL_ERROR";
        case CAN_UPDATE_RESULT_TX_BUSY: return "TX_BUSY";
        case CAN_UPDATE_RESULT_TIMEOUT: return "TIMEOUT";
        case CAN_UPDATE_RESULT_STORAGE_FAILURE: return "STORAGE_FAILURE";
        case CAN_UPDATE_RESULT_DUPLICATE_CONFLICT:
            return "DUPLICATE_CONFLICT";
        default: return "UNKNOWN";
    }
}
