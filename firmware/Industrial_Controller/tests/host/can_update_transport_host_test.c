#include "can_update_transport.h"

#include "can_addressing.h"
#include "firmware_update_coordinator.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t assertion_count;
static uint32_t host_tick_ms;
static bool can_ready;
static bool send_succeeds;
static uint32_t send_attempt_count;
static uint32_t successful_send_count;
static CanFrame last_attempted_frame;
static CanFrame sent_frames[512];
static FirmwareUpdateCoordinatorSnapshot coordinator_snapshot;
static bool coordinator_snapshot_available;
static bool open_succeeds;
static bool keepalive_succeeds;
static bool write_succeeds;
static bool finalize_succeeds;
static bool abort_succeeds;
static uint32_t open_call_count;
static uint32_t keepalive_call_count;
static uint32_t write_call_count;
static uint32_t finalize_call_count;
static uint32_t abort_call_count;
static uint8_t captured_client;
static StagedImageSlot captured_slot;
static StagedImageManifest captured_manifest;
static uint32_t captured_write_offset;
static size_t captured_write_length;
static uint8_t captured_write_data[256];

#define HOST_EXPECT(condition)                                            \
    do                                                                    \
    {                                                                     \
        assertion_count++;                                                \
        if (!(condition))                                                 \
        {                                                                 \
            (void)fprintf(stderr, "FAIL %s:%d: %s\n",                    \
                          __FILE__, __LINE__, #condition);                 \
            exit(EXIT_FAILURE);                                           \
        }                                                                 \
    } while (0)

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

bool CanService_IsReady(void)
{
    return can_ready;
}

bool CanService_Send(const CanFrame *frame)
{
    HOST_EXPECT(frame != NULL);
    send_attempt_count++;
    last_attempted_frame = *frame;

    if (send_succeeds)
    {
        HOST_EXPECT(successful_send_count <
                    (sizeof(sent_frames) / sizeof(sent_frames[0])));
        sent_frames[successful_send_count] = *frame;
        successful_send_count++;
        return true;
    }
    return false;
}

bool FirmwareUpdateCoordinator_GetSnapshot(
    FirmwareUpdateCoordinatorSnapshot *snapshot
)
{
    if (!coordinator_snapshot_available || (snapshot == NULL))
    {
        return false;
    }
    *snapshot = coordinator_snapshot;
    return true;
}

bool FirmwareUpdateCoordinator_Open(
    uint8_t client_id,
    StagedImageSlot slot,
    const StagedImageManifest *manifest,
    uint32_t now_ms,
    uint8_t *session_token
)
{
    HOST_EXPECT(now_ms == host_tick_ms);
    open_call_count++;
    captured_client = client_id;
    captured_slot = slot;
    if (manifest != NULL)
    {
        captured_manifest = *manifest;
    }

    if (open_succeeds && (session_token != NULL))
    {
        *session_token = 0x5AU;
        coordinator_snapshot.session_active = true;
        coordinator_snapshot.client_id = client_id;
        coordinator_snapshot.session_token = 0x5AU;
        coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_PREPARING;
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
        coordinator_snapshot.expected_length = manifest->image_length;
    }
    return open_succeeds;
}

bool FirmwareUpdateCoordinator_KeepAlive(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
)
{
    HOST_EXPECT(client_id == captured_client);
    HOST_EXPECT(session_token == 0x5AU);
    HOST_EXPECT(now_ms == host_tick_ms);
    keepalive_call_count++;
    return keepalive_succeeds;
}

bool FirmwareUpdateCoordinator_Write(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t offset,
    const uint8_t *data,
    size_t length,
    uint32_t now_ms
)
{
    HOST_EXPECT(client_id == captured_client);
    HOST_EXPECT(session_token == 0x5AU);
    HOST_EXPECT(now_ms == host_tick_ms);
    write_call_count++;
    captured_write_offset = offset;
    captured_write_length = length;
    if ((data != NULL) && (length <= sizeof(captured_write_data)))
    {
        memcpy(captured_write_data, data, length);
    }

    if (write_succeeds)
    {
        coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_WRITING;
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
    }
    return write_succeeds;
}

bool FirmwareUpdateCoordinator_Finalize(
    uint8_t client_id,
    uint8_t session_token,
    uint32_t now_ms
)
{
    HOST_EXPECT(client_id == captured_client);
    HOST_EXPECT(session_token == 0x5AU);
    HOST_EXPECT(now_ms == host_tick_ms);
    finalize_call_count++;
    if (finalize_succeeds)
    {
        coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_FINALIZING;
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_IN_PROGRESS;
    }
    return finalize_succeeds;
}

bool FirmwareUpdateCoordinator_Abort(
    uint8_t client_id,
    uint8_t session_token
)
{
    HOST_EXPECT(client_id == captured_client);
    HOST_EXPECT(session_token == 0x5AU);
    abort_call_count++;
    if (abort_succeeds)
    {
        coordinator_snapshot.session_active = false;
        coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_ABORTING;
        coordinator_snapshot.last_result =
            FIRMWARE_UPDATE_RESULT_ABORTED;
    }
    return abort_succeeds;
}

static void Host_WriteU32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)((value >> 24U) & 0xFFU);
}

static void Host_Reset(void)
{
    HOST_EXPECT(CanAddressing_Init(CAN_PROTOCOL_NODE_ID));
    host_tick_ms = 100U;
    can_ready = true;
    send_succeeds = true;
    send_attempt_count = 0U;
    successful_send_count = 0U;
    memset(&last_attempted_frame, 0, sizeof(last_attempted_frame));
    memset(sent_frames, 0, sizeof(sent_frames));
    memset(&coordinator_snapshot, 0, sizeof(coordinator_snapshot));
    coordinator_snapshot.initialized = true;
    coordinator_snapshot.ready = true;
    coordinator_snapshot.authorized_now = true;
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_IDLE;
    coordinator_snapshot.last_result = FIRMWARE_UPDATE_RESULT_SUCCESS;
    coordinator_snapshot_available = true;
    open_succeeds = true;
    keepalive_succeeds = true;
    write_succeeds = true;
    finalize_succeeds = true;
    abort_succeeds = true;
    open_call_count = 0U;
    keepalive_call_count = 0U;
    write_call_count = 0U;
    finalize_call_count = 0U;
    abort_call_count = 0U;
    captured_client = 0U;
    captured_slot = STAGED_IMAGE_SLOT_NONE;
    memset(&captured_manifest, 0, sizeof(captured_manifest));
    captured_write_offset = 0U;
    captured_write_length = 0U;
    memset(captured_write_data, 0, sizeof(captured_write_data));
}

static CanFrame Host_Control(
    uint8_t sequence,
    uint8_t opcode,
    uint8_t client,
    uint8_t token
)
{
    CanFrame frame = {0};
    frame.id = CAN_UPDATE_CONTROL_REQUEST_ID;
    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_UPDATE_FRAME_LENGTH;
    frame.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    frame.data[1] = sequence;
    frame.data[2] = opcode;
    frame.data[3] = client;
    frame.data[4] = token;
    return frame;
}

static CanFrame Host_Begin(uint8_t sequence)
{
    CanFrame frame = Host_Control(
        sequence,
        (uint8_t)CAN_UPDATE_OPCODE_BEGIN_DESCRIPTOR,
        7U,
        0U
    );
    frame.data[5] = (uint8_t)STAGED_IMAGE_SLOT_A;
    frame.data[6] = CAN_UPDATE_DESCRIPTOR_FORMAT;
    return frame;
}

static CanFrame Host_Data(
    uint8_t token,
    uint32_t block,
    const uint8_t payload[4]
)
{
    CanFrame frame = {0};
    frame.id = CAN_UPDATE_DATA_REQUEST_ID;
    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_UPDATE_FRAME_LENGTH;
    frame.data[0] = token;
    frame.data[1] = (uint8_t)(block & 0xFFU);
    frame.data[2] = (uint8_t)((block >> 8U) & 0xFFU);
    frame.data[3] = (uint8_t)((block >> 16U) & 0xFFU);
    memcpy(&frame.data[4], payload, 4U);
    return frame;
}

static CanUpdateTransportSnapshot Host_Snapshot(void)
{
    CanUpdateTransportSnapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    HOST_EXPECT(CanUpdateTransport_GetSnapshot(&snapshot));
    return snapshot;
}

static CanFrame Host_DrainOne(void)
{
    const uint32_t prior = successful_send_count;
    CanUpdateTransport_Process();
    HOST_EXPECT(successful_send_count == (prior + 1U));
    return sent_frames[prior];
}

static CanFrame Host_HandleAndDrain(const CanFrame *frame)
{
    HOST_EXPECT(CanUpdateTransport_HandleFrame(frame));
    return Host_DrainOne();
}

static void Host_BuildDescriptor(
    uint8_t descriptor[CAN_UPDATE_DESCRIPTOR_LENGTH],
    uint32_t image_length
)
{
    memset(descriptor, 0, CAN_UPDATE_DESCRIPTOR_LENGTH);
    descriptor[0] = 1U;
    descriptor[1] = 2U;
    Host_WriteU32(&descriptor[2], 0x01020304UL);
    Host_WriteU32(&descriptor[6], 0x46443436UL);
    Host_WriteU32(&descriptor[10], image_length);
    Host_WriteU32(&descriptor[14], 0x89ABCDEFUL);
    for (uint32_t index = 0U; index < 32U; index++)
    {
        descriptor[18U + index] = (uint8_t)(0x20U + index);
    }
    for (uint32_t index = 0U; index < 64U; index++)
    {
        descriptor[50U + index] = (uint8_t)(0x80U + index);
    }
}

static void Host_TransferDescriptor(
    const uint8_t descriptor[CAN_UPDATE_DESCRIPTOR_LENGTH]
)
{
    for (uint32_t block = 0U; block < 29U; block++)
    {
        uint8_t payload[4] = {0};
        const uint32_t offset = block * 4U;
        uint32_t length = CAN_UPDATE_DESCRIPTOR_LENGTH - offset;
        if (length > 4U)
        {
            length = 4U;
        }
        memcpy(payload, &descriptor[offset], length);
        CanFrame frame = Host_Data(0U, block, payload);
        const CanFrame response = Host_HandleAndDrain(&frame);
        HOST_EXPECT(response.data[2] == CAN_UPDATE_OPCODE_DATA_ACK);
        HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
        HOST_EXPECT(response.data[5] == (uint8_t)(block + 1U));
    }
}

static uint8_t Host_OpenSession(uint32_t image_length)
{
    uint8_t descriptor[CAN_UPDATE_DESCRIPTOR_LENGTH];
    const uint32_t prior_open_calls = open_call_count;
    CanFrame begin = Host_Begin(1U);
    CanFrame response = Host_HandleAndDrain(&begin);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    Host_BuildDescriptor(descriptor, image_length);
    Host_TransferDescriptor(descriptor);

    CanFrame open = Host_Control(
        2U, (uint8_t)CAN_UPDATE_OPCODE_OPEN, 7U, 0U
    );
    response = Host_HandleAndDrain(&open);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(response.data[4] == 0x5AU);
    HOST_EXPECT(open_call_count == (prior_open_calls + 1U));
    return response.data[4];
}

static void TestInitializationAndMalformedFrames(void)
{
    CanFrame frame;
    CanFrame response;
    CanUpdateTransportSnapshot snapshot;

    Host_Reset();
    can_ready = false;
    HOST_EXPECT(!CanUpdateTransport_Init());
    HOST_EXPECT(!CanUpdateTransport_IsReady());
    can_ready = true;
    coordinator_snapshot_available = false;
    HOST_EXPECT(!CanUpdateTransport_Init());

    coordinator_snapshot_available = true;
    coordinator_snapshot.initialized = false;
    HOST_EXPECT(!CanUpdateTransport_Init());
    coordinator_snapshot.initialized = true;
    HOST_EXPECT(CanUpdateTransport_Init());
    HOST_EXPECT(CanUpdateTransport_IsReady());
    snapshot = Host_Snapshot();
    HOST_EXPECT(snapshot.state == CAN_UPDATE_STATE_IDLE);
    HOST_EXPECT(snapshot.initialization_attempts == 4U);
    HOST_EXPECT(!CanUpdateTransport_GetSnapshot(NULL));
    HOST_EXPECT(!CanUpdateTransport_HandleFrame(NULL));

    frame = Host_Begin(1U);
    frame.id = 0x555U;
    HOST_EXPECT(!CanUpdateTransport_HandleFrame(&frame));
    frame.id = CAN_UPDATE_CONTROL_REQUEST_ID;
    frame.id_type = CAN_ID_EXTENDED;
    HOST_EXPECT(!CanUpdateTransport_HandleFrame(&frame));

    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = 7U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_LENGTH);

    frame = Host_Begin(2U);
    frame.data[0] = 0x11U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_VERSION);
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_IDLE);
}

static void TestBeginAuthorizationAndControlValidation(void)
{
    CanFrame frame;
    CanFrame response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    coordinator_snapshot.authorized_now = false;
    frame = Host_Begin(1U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_UNAUTHORIZED);

    coordinator_snapshot.authorized_now = true;
    coordinator_snapshot.ready = false;
    frame = Host_Begin(2U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_NOT_READY);

    coordinator_snapshot.ready = true;
    frame = Host_Begin(3U);
    frame.data[7] = 1U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_RESERVED_NONZERO);

    frame = Host_Begin(4U);
    frame.data[6] = 2U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_PARAMETER);

    frame = Host_Begin(5U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(response.data[5] ==
                CAN_UPDATE_STATE_RECEIVING_DESCRIPTOR);
    HOST_EXPECT(Host_Snapshot().descriptor_active);
}

static void TestDescriptorOrderingPaddingAndDuplicates(void)
{
    uint8_t descriptor[CAN_UPDATE_DESCRIPTOR_LENGTH];
    CanFrame frame;
    CanFrame response;
    CanFrame duplicate_response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    frame = Host_Begin(9U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);

    duplicate_response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(memcmp(&response, &duplicate_response,
                       sizeof(response)) == 0);
    HOST_EXPECT(Host_Snapshot().duplicate_replays == 1U);

    frame.data[5] = 1U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] ==
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT);

    Host_BuildDescriptor(descriptor, 260U);
    uint8_t payload[4];
    memcpy(payload, descriptor, 4U);
    frame = Host_Data(0U, 1U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OUT_OF_ORDER);
    HOST_EXPECT(Host_Snapshot().descriptor_bytes_received == 0U);

    frame = Host_Data(0U, 0U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    duplicate_response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(memcmp(&response, &duplicate_response,
                       sizeof(response)) == 0);
    HOST_EXPECT(Host_Snapshot().descriptor_bytes_received == 4U);

    frame.data[4] ^= 1U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] ==
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT);
    HOST_EXPECT(Host_Snapshot().descriptor_bytes_received == 4U);

    for (uint32_t block = 1U; block < 28U; block++)
    {
        memcpy(payload, &descriptor[block * 4U], 4U);
        frame = Host_Data(0U, block, payload);
        response = Host_HandleAndDrain(&frame);
        HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    }

    payload[0] = descriptor[112];
    payload[1] = descriptor[113];
    payload[2] = 1U;
    payload[3] = 0U;
    frame = Host_Data(0U, 28U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_PARAMETER);
    HOST_EXPECT(Host_Snapshot().descriptor_bytes_received == 112U);

    payload[2] = 0U;
    frame = Host_Data(0U, 28U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(Host_Snapshot().state ==
                CAN_UPDATE_STATE_DESCRIPTOR_READY);
    HOST_EXPECT(Host_Snapshot().descriptor_bytes_received == 114U);
}

static void TestDescriptorDecodeAndOpenFailure(void)
{
    uint8_t descriptor[CAN_UPDATE_DESCRIPTOR_LENGTH];
    CanFrame frame;
    CanFrame response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    (void)Host_HandleAndDrain(&(CanFrame){
        .id = CAN_UPDATE_CONTROL_REQUEST_ID,
        .id_type = CAN_ID_STANDARD,
        .data_length = 8U,
        .data = {0x10U, 1U, 1U, 7U, 0U, 0U, 1U, 0U}
    });
    Host_BuildDescriptor(descriptor, 260U);
    Host_TransferDescriptor(descriptor);

    frame = Host_Control(2U, CAN_UPDATE_OPCODE_OPEN, 8U, 0U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_SESSION);
    HOST_EXPECT(open_call_count == 0U);

    open_succeeds = false;
    coordinator_snapshot.last_result = FIRMWARE_UPDATE_RESULT_BUSY;
    frame = Host_Control(3U, CAN_UPDATE_OPCODE_OPEN, 7U, 0U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_BUSY);
    HOST_EXPECT(open_call_count == 1U);

    open_succeeds = true;
    frame = Host_Control(4U, CAN_UPDATE_OPCODE_OPEN, 7U, 0U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(captured_client == 7U);
    HOST_EXPECT(captured_slot == STAGED_IMAGE_SLOT_A);
    HOST_EXPECT(captured_manifest.signature_algorithm == 1U);
    HOST_EXPECT(captured_manifest.signing_key_id == 2U);
    HOST_EXPECT(captured_manifest.firmware_version == 0x01020304UL);
    HOST_EXPECT(captured_manifest.target_id == 0x46443436UL);
    HOST_EXPECT(captured_manifest.image_length == 260U);
    HOST_EXPECT(captured_manifest.image_crc32 == 0x89ABCDEFUL);
    HOST_EXPECT(captured_manifest.image_sha256[31] == 0x3FU);
    HOST_EXPECT(captured_manifest.signature[63] == 0xBFU);
}

static void TestImagePageAndFinalizeLifecycle(void)
{
    CanFrame response;
    uint8_t payload[4];

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    const uint8_t token = Host_OpenSession(260U);
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_READY_FOR_IMAGE);

    for (uint32_t block = 0U; block < 64U; block++)
    {
        for (uint32_t index = 0U; index < 4U; index++)
        {
            payload[index] = (uint8_t)((block * 4U + index) & 0xFFU);
        }
        CanFrame frame = Host_Data(token, block, payload);
        response = Host_HandleAndDrain(&frame);
        HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    }

    HOST_EXPECT(write_call_count == 1U);
    HOST_EXPECT(keepalive_call_count == 63U);
    HOST_EXPECT(captured_write_offset == 0U);
    HOST_EXPECT(captured_write_length == 256U);
    for (uint32_t index = 0U; index < 256U; index++)
    {
        HOST_EXPECT(captured_write_data[index] == (uint8_t)index);
    }
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_WRITING);
    HOST_EXPECT(Host_Snapshot().page_buffer_length == 0U);

    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
    coordinator_snapshot.received_length = 256U;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state ==
                CAN_UPDATE_STATE_RECEIVING_IMAGE);

    payload[0] = 0xA1U;
    payload[1] = 0xA2U;
    payload[2] = 0xA3U;
    payload[3] = 0xA4U;
    CanFrame frame = Host_Data(token, 64U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(write_call_count == 2U);
    HOST_EXPECT(captured_write_offset == 256U);
    HOST_EXPECT(captured_write_length == 4U);
    HOST_EXPECT(memcmp(captured_write_data, payload, 4U) == 0);

    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
    coordinator_snapshot.received_length = 260U;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state ==
                CAN_UPDATE_STATE_READY_TO_FINALIZE);

    frame = Host_Control(10U, CAN_UPDATE_OPCODE_KEEPALIVE, 7U, token);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);

    frame = Host_Control(11U, CAN_UPDATE_OPCODE_FINALIZE, 7U, token);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(finalize_call_count == 1U);
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_FINALIZING);

    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_COMPLETE;
    coordinator_snapshot.session_active = false;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_COMPLETE);
    HOST_EXPECT(!Host_Snapshot().session_active);
    HOST_EXPECT(Host_Snapshot().session_token == 0U);
}

static void TestImageRejectionsAndShortFinalPage(void)
{
    uint8_t payload[4] = {1U, 2U, 3U, 4U};
    CanFrame frame;
    CanFrame response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    const uint8_t token = Host_OpenSession(6U);
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_READY_FOR_DATA;
    CanUpdateTransport_Process();

    frame = Host_Data((uint8_t)(token + 1U), 0U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_SESSION);

    frame = Host_Data(token, 1U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OUT_OF_ORDER);
    HOST_EXPECT(Host_Snapshot().image_bytes_received == 0U);

    frame = Host_Data(token, 0xFFFFFFUL, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OUT_OF_ORDER);
    HOST_EXPECT(response.data[1] == 0xFFU);
    HOST_EXPECT(Host_Snapshot().image_bytes_received == 0U);

    frame = Host_Data(token, 0U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(Host_Snapshot().page_buffer_length == 4U);
    const uint32_t keepalives = keepalive_call_count;
    CanFrame duplicate = Host_HandleAndDrain(&frame);
    HOST_EXPECT(memcmp(&response, &duplicate, sizeof(response)) == 0);
    HOST_EXPECT(keepalive_call_count == keepalives);

    frame.data[4] ^= 0x80U;
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] ==
                CAN_UPDATE_RESULT_DUPLICATE_CONFLICT);
    HOST_EXPECT(Host_Snapshot().image_bytes_received == 4U);

    payload[0] = 5U;
    payload[1] = 6U;
    payload[2] = 1U;
    payload[3] = 0U;
    frame = Host_Data(token, 1U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_INVALID_PARAMETER);
    HOST_EXPECT(write_call_count == 0U);

    payload[2] = 0U;
    frame = Host_Data(token, 1U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(write_call_count == 1U);
    HOST_EXPECT(captured_write_length == 6U);
    const uint8_t expected[6] = {1U, 2U, 3U, 4U, 5U, 6U};
    HOST_EXPECT(memcmp(captured_write_data, expected, sizeof(expected)) == 0);

    frame = Host_Data(token, 2U, payload);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_BUSY);
}

static void TestAbortStatusQueueAndTransmitRetry(void)
{
    CanFrame frame;
    CanFrame response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    frame = Host_Begin(1U);
    (void)Host_HandleAndDrain(&frame);
    frame = Host_Control(2U, CAN_UPDATE_OPCODE_ABORT, 7U, 0U);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_IDLE);
    HOST_EXPECT(abort_call_count == 0U);

    for (uint8_t sequence = 10U; sequence < 14U; sequence++)
    {
        frame = Host_Control(sequence, CAN_UPDATE_OPCODE_GET_STATUS, 1U, 0U);
        HOST_EXPECT(CanUpdateTransport_HandleFrame(&frame));
    }
    HOST_EXPECT(Host_Snapshot().response_queue_depth == 4U);
    frame = Host_Control(14U, CAN_UPDATE_OPCODE_GET_STATUS, 1U, 0U);
    HOST_EXPECT(CanUpdateTransport_HandleFrame(&frame));
    HOST_EXPECT(Host_Snapshot().queue_full_drops == 1U);
    HOST_EXPECT(Host_Snapshot().response_queue_depth == 4U);

    send_succeeds = false;
    CanUpdateTransport_Process();
    CanFrame retained = last_attempted_frame;
    HOST_EXPECT(Host_Snapshot().response_queue_depth == 4U);
    send_succeeds = true;
    CanUpdateTransport_Process();
    HOST_EXPECT(memcmp(&retained, &last_attempted_frame,
                       sizeof(retained)) == 0);
    HOST_EXPECT(Host_Snapshot().response_queue_depth == 3U);
    (void)Host_DrainOne();
    (void)Host_DrainOne();
    (void)Host_DrainOne();

    frame.id = CAN_UPDATE_RESPONSE_ID;
    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_UPDATE_FRAME_LENGTH;
    frame.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    const uint32_t before_controls = Host_Snapshot().control_requests;
    HOST_EXPECT(CanUpdateTransport_HandleFrame(&frame));
    HOST_EXPECT(Host_Snapshot().observed_loopback_responses == 1U);
    HOST_EXPECT(Host_Snapshot().control_requests == before_controls);
}

static void TestActiveAbortAndCoordinatorFailure(void)
{
    CanFrame frame;
    CanFrame response;

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    const uint8_t token = Host_OpenSession(4U);
    frame = Host_Control(8U, CAN_UPDATE_OPCODE_ABORT, 7U, token);
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);
    HOST_EXPECT(abort_call_count == 1U);
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_ABORTING);

    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_IDLE;
    coordinator_snapshot.last_result = FIRMWARE_UPDATE_RESULT_ABORTED;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_IDLE);
    HOST_EXPECT(!Host_Snapshot().session_active);

    const uint8_t next_token = Host_OpenSession(4U);
    HOST_EXPECT(next_token == token);
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_FAILED;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_MEDIA_FAILURE;
    coordinator_snapshot.session_active = false;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_FAILED);
    HOST_EXPECT(Host_Snapshot().last_result ==
                CAN_UPDATE_RESULT_STORAGE_FAILURE);
    HOST_EXPECT(!Host_Snapshot().session_active);
}

static void TestCoordinatorTimeoutAndAuthorizationLoss(void)
{
    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    (void)Host_OpenSession(4U);
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_IDLE;
    coordinator_snapshot.last_result = FIRMWARE_UPDATE_RESULT_TIMEOUT;
    coordinator_snapshot.session_active = false;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_FAILED);
    HOST_EXPECT(Host_Snapshot().last_result == CAN_UPDATE_RESULT_TIMEOUT);
    HOST_EXPECT(!Host_Snapshot().session_active);

    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    (void)Host_OpenSession(4U);
    coordinator_snapshot.state = FIRMWARE_UPDATE_STATE_IDLE;
    coordinator_snapshot.last_result =
        FIRMWARE_UPDATE_RESULT_AUTHORIZATION_LOST;
    coordinator_snapshot.session_active = false;
    CanUpdateTransport_Process();
    HOST_EXPECT(Host_Snapshot().state == CAN_UPDATE_STATE_FAILED);
    HOST_EXPECT(Host_Snapshot().last_result ==
                CAN_UPDATE_RESULT_UNAUTHORIZED);
    HOST_EXPECT(!Host_Snapshot().session_active);
}

static void TestStringsAndCounterSaturation(void)
{
    Host_Reset();
    HOST_EXPECT(CanUpdateTransport_Init());
    CanFrame response = {0};
    response.id = CAN_UPDATE_RESPONSE_ID;
    response.id_type = CAN_ID_STANDARD;
    response.data_length = CAN_UPDATE_FRAME_LENGTH;
    response.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    for (uint32_t count = 0U; count < 120U; count++)
    {
        HOST_EXPECT(CanUpdateTransport_HandleFrame(&response));
    }
    HOST_EXPECT(Host_Snapshot().observed_loopback_responses == 100U);
    HOST_EXPECT(strcmp(CanUpdateTransport_StateToString(
                           CAN_UPDATE_STATE_READY_TO_FINALIZE),
                       "READY_TO_FINALIZE") == 0);
    HOST_EXPECT(strcmp(CanUpdateTransport_StateToString(
                           (CanUpdateState)0xFEU),
                       "UNKNOWN") == 0);
    HOST_EXPECT(strcmp(CanUpdateTransport_ResultToString(
                           CAN_UPDATE_RESULT_DUPLICATE_CONFLICT),
                       "DUPLICATE_CONFLICT") == 0);
    HOST_EXPECT(strcmp(CanUpdateTransport_ResultToString(
                           (CanUpdateResult)0xFEU),
                       "UNKNOWN") == 0);
}

static void TestRuntimeNodeRouting(void)
{
    CanFrame frame;
    CanFrame response;
    const uint8_t payload[4] = {0U, 0U, 0U, 0U};

    Host_Reset();
    HOST_EXPECT(CanAddressing_Init(31U));
    HOST_EXPECT(CanUpdateTransport_Init());

    frame = Host_Begin(1U);
    frame.id = CanAddressing_GetUpdateControlRequestId();
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.id == 0x35FU);
    HOST_EXPECT(response.data[3] == CAN_UPDATE_RESULT_OK);

    frame = Host_Data(0U, 0U, payload);
    frame.id = CanAddressing_GetUpdateDataRequestId();
    response = Host_HandleAndDrain(&frame);
    HOST_EXPECT(response.id == 0x35FU);

    frame = Host_Control(2U, CAN_UPDATE_OPCODE_GET_STATUS, 7U, 0U);
    HOST_EXPECT(!CanUpdateTransport_HandleFrame(&frame));

    frame.id = CanAddressing_GetUpdateResponseId();
    frame.data_length = CAN_UPDATE_FRAME_LENGTH;
    frame.data[0] = CAN_UPDATE_PROTOCOL_VERSION;
    HOST_EXPECT(CanUpdateTransport_HandleFrame(&frame));
    frame.id = CAN_UPDATE_RESPONSE_ID;
    HOST_EXPECT(!CanUpdateTransport_HandleFrame(&frame));
}

int main(void)
{
    TestInitializationAndMalformedFrames();
    TestBeginAuthorizationAndControlValidation();
    TestDescriptorOrderingPaddingAndDuplicates();
    TestDescriptorDecodeAndOpenFailure();
    TestImagePageAndFinalizeLifecycle();
    TestImageRejectionsAndShortFinalPage();
    TestAbortStatusQueueAndTransmitRetry();
    TestActiveAbortAndCoordinatorFailure();
    TestCoordinatorTimeoutAndAuthorizationLoss();
    TestStringsAndCounterSaturation();
    TestRuntimeNodeRouting();

    (void)printf(
        "CAN update transport host tests: PASS assertions=%lu\n",
        (unsigned long)assertion_count
    );
    return EXIT_SUCCESS;
}
