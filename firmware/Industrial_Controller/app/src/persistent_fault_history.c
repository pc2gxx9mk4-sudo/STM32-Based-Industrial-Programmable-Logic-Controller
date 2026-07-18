/**
 * @file persistent_fault_history.c
 * @brief Implements a deferred CRC-protected circular F-RAM fault journal.
 */

#include "persistent_fault_history.h"

#include "fram_device.h"

#include <limits.h>
#include <string.h>

#ifndef PERSISTENT_FAULT_HISTORY_COUNTER_MAX
#define PERSISTENT_FAULT_HISTORY_COUNTER_MAX UINT32_MAX
#endif

#define PFH_JOURNAL_BASE_ADDRESS       0x1000U
#define PFH_JOURNAL_END_ADDRESS        0x7FFFU
#define PFH_JOURNAL_LENGTH             0x7000U
#define PFH_SLOT_LENGTH                32U
#define PFH_SCAN_CHUNK_LENGTH          256U
#define PFH_SLOTS_PER_SCAN_CHUNK       8U
#define PFH_VALIDITY_BITMAP_LENGTH     112U

#define PFH_MAGIC                      0x544C4649UL
#define PFH_MEDIA_VERSION              1U
#define PFH_RECORD_LENGTH              32U
#define PFH_VALID_COMMIT               0xA65AC33CUL
#define PFH_INVALID_COMMIT             0x00000000UL
#define PFH_SERIAL_HALF_RANGE          0x80000000UL

#define PFH_MAGIC_OFFSET               0U
#define PFH_MEDIA_VERSION_OFFSET       4U
#define PFH_RECORD_LENGTH_OFFSET       6U
#define PFH_SEQUENCE_OFFSET            8U
#define PFH_BOOT_SESSION_OFFSET        12U
#define PFH_TIMESTAMP_OFFSET           16U
#define PFH_FAULT_CODE_OFFSET          20U
#define PFH_EVENT_CODE_OFFSET          21U
#define PFH_STATE_CODE_OFFSET          22U
#define PFH_RESERVED_OFFSET            23U
#define PFH_CRC_OFFSET                 24U
#define PFH_CRC_INPUT_LENGTH           24U
#define PFH_COMMIT_OFFSET              28U
#define PFH_BODY_LENGTH                28U
#define PFH_COMMIT_LENGTH              4U

#define PFH_EVENT_CODE_ACTIVATED       1U
#define PFH_EVENT_CODE_CLEARED         2U
#define PFH_STATE_CODE_STANDBY         1U
#define PFH_STATE_CODE_FAULT           3U

#define PFH_CRC_POLYNOMIAL             0xEDB88320UL
#define PFH_CRC_INITIAL                0xFFFFFFFFUL
#define PFH_CRC_FINAL_XOR              0xFFFFFFFFUL

typedef enum
{
    PFH_DECODE_VALID = 0,
    PFH_DECODE_UNCOMMITTED,
    PFH_DECODE_FORMAT_FAILURE,
    PFH_DECODE_SEMANTIC_FAILURE,
    PFH_DECODE_CRC_FAILURE
} PersistentFaultHistoryDecodeResult;

static PersistentFaultHistorySnapshot journal_snapshot;
static FaultHistoryRecord pending_queue[
    PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY
];
static uint8_t queue_head;
static uint8_t queue_tail;
static uint8_t queue_count;
static uint8_t slot_validity[PFH_VALIDITY_BITMAP_LENGTH];
static uint8_t scan_buffer[PFH_SCAN_CHUNK_LENGTH];
static uint8_t verify_buffer[PFH_SLOT_LENGTH];
static uint8_t active_encoded_record[PFH_SLOT_LENGTH];
static PersistentFaultHistoryRecord active_record;
static uint16_t active_slot_index;

_Static_assert(
    (PFH_JOURNAL_END_ADDRESS - PFH_JOURNAL_BASE_ADDRESS + 1U) ==
    PFH_JOURNAL_LENGTH,
    "Persistent fault journal address range must be exact"
);

_Static_assert(
    (PFH_JOURNAL_LENGTH / PFH_SLOT_LENGTH) ==
    PERSISTENT_FAULT_HISTORY_SLOT_COUNT,
    "Persistent fault journal slot count must match the memory map"
);

_Static_assert(
    (PERSISTENT_FAULT_HISTORY_SLOT_COUNT / 8U) ==
    PFH_VALIDITY_BITMAP_LENGTH,
    "Persistent fault slot validity bitmap must cover every slot"
);

_Static_assert(
    (PFH_SCAN_CHUNK_LENGTH / PFH_SLOT_LENGTH) ==
    PFH_SLOTS_PER_SCAN_CHUNK,
    "Persistent fault scan chunks must contain complete slots"
);

_Static_assert(
    (PFH_COMMIT_OFFSET + PFH_COMMIT_LENGTH) == PFH_SLOT_LENGTH,
    "Persistent fault commit marker must end the slot"
);

_Static_assert(
    PFH_JOURNAL_END_ADDRESS < FRAM_DEVICE_CAPACITY_BYTES,
    "Persistent fault journal must fit the selected F-RAM"
);

static void PersistentFaultHistory_Increment(uint32_t *counter)
{
    if ((counter != NULL) &&
        (*counter < (uint32_t)PERSISTENT_FAULT_HISTORY_COUNTER_MAX))
    {
        (*counter)++;
    }
}

static uint16_t PersistentFaultHistory_DecodeU16(
    const uint8_t *bytes
)
{
    return (uint16_t)bytes[0] |
           ((uint16_t)bytes[1] << 8U);
}

static uint32_t PersistentFaultHistory_DecodeU32(
    const uint8_t *bytes
)
{
    return (uint32_t)bytes[0] |
           ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void PersistentFaultHistory_EncodeU16(
    uint8_t *bytes,
    uint16_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)(value >> 8U);
}

static void PersistentFaultHistory_EncodeU32(
    uint8_t *bytes,
    uint32_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint32_t PersistentFaultHistory_CalculateCrc32(
    const uint8_t *data,
    size_t length
)
{
    uint32_t crc = PFH_CRC_INITIAL;

    for (size_t index = 0U; index < length; index++)
    {
        crc ^= (uint32_t)data[index];

        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1U) ^ PFH_CRC_POLYNOMIAL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }

    return crc ^ PFH_CRC_FINAL_XOR;
}

static bool PersistentFaultHistory_EncodeFault(
    FaultId fault,
    uint8_t *fault_code
)
{
    if (fault_code == NULL)
    {
        return false;
    }

    switch (fault)
    {
        case FAULT_DIAGNOSTIC_TEST:
            *fault_code = 1U;
            return true;

        case FAULT_SAFETY_INPUT:
            *fault_code = 2U;
            return true;

        case FAULT_ANALOG_UNDERVOLTAGE:
            *fault_code = 3U;
            return true;

        case FAULT_ANALOG_OVERVOLTAGE:
            *fault_code = 4U;
            return true;

        case FAULT_OUTPUT_CONTROL:
            *fault_code = 5U;
            return true;

        case FAULT_ANALOG_MEASUREMENT_INVALID:
            *fault_code = 6U;
            return true;

        case FAULT_NONE:
        default:
            return false;
    }
}

static bool PersistentFaultHistory_DecodeFault(
    uint8_t fault_code,
    FaultId *fault
)
{
    if (fault == NULL)
    {
        return false;
    }

    switch (fault_code)
    {
        case 1U:
            *fault = FAULT_DIAGNOSTIC_TEST;
            return true;

        case 2U:
            *fault = FAULT_SAFETY_INPUT;
            return true;

        case 3U:
            *fault = FAULT_ANALOG_UNDERVOLTAGE;
            return true;

        case 4U:
            *fault = FAULT_ANALOG_OVERVOLTAGE;
            return true;

        case 5U:
            *fault = FAULT_OUTPUT_CONTROL;
            return true;

        case 6U:
            *fault = FAULT_ANALOG_MEASUREMENT_INVALID;
            return true;

        default:
            return false;
    }
}

static bool PersistentFaultHistory_EncodeSemantics(
    FaultId fault,
    FaultHistoryEventType event_type,
    SystemState state_after_event,
    uint8_t *fault_code,
    uint8_t *event_code,
    uint8_t *state_code
)
{
    if (!PersistentFaultHistory_EncodeFault(fault, fault_code) ||
        (event_code == NULL) ||
        (state_code == NULL))
    {
        return false;
    }

    if ((event_type == FAULT_HISTORY_EVENT_ACTIVATED) &&
        (state_after_event == SYSTEM_STATE_FAULT))
    {
        *event_code = PFH_EVENT_CODE_ACTIVATED;
        *state_code = PFH_STATE_CODE_FAULT;
        return true;
    }

    if ((event_type == FAULT_HISTORY_EVENT_CLEARED) &&
        (state_after_event == SYSTEM_STATE_STANDBY))
    {
        *event_code = PFH_EVENT_CODE_CLEARED;
        *state_code = PFH_STATE_CODE_STANDBY;
        return true;
    }

    return false;
}

static bool PersistentFaultHistory_DecodeSemantics(
    const uint8_t *bytes,
    PersistentFaultHistoryRecord *record
)
{
    if ((bytes == NULL) ||
        (record == NULL) ||
        !PersistentFaultHistory_DecodeFault(
            bytes[PFH_FAULT_CODE_OFFSET],
            &record->fault))
    {
        return false;
    }

    const uint8_t event_code = bytes[PFH_EVENT_CODE_OFFSET];
    const uint8_t state_code = bytes[PFH_STATE_CODE_OFFSET];

    if ((event_code == PFH_EVENT_CODE_ACTIVATED) &&
        (state_code == PFH_STATE_CODE_FAULT))
    {
        record->event_type = FAULT_HISTORY_EVENT_ACTIVATED;
        record->state_after_event = SYSTEM_STATE_FAULT;
        return true;
    }

    if ((event_code == PFH_EVENT_CODE_CLEARED) &&
        (state_code == PFH_STATE_CODE_STANDBY))
    {
        record->event_type = FAULT_HISTORY_EVENT_CLEARED;
        record->state_after_event = SYSTEM_STATE_STANDBY;
        return true;
    }

    return false;
}

static PersistentFaultHistoryDecodeResult
PersistentFaultHistory_DecodeRecord(
    const uint8_t *bytes,
    PersistentFaultHistoryRecord *record
)
{
    if ((bytes == NULL) || (record == NULL))
    {
        return PFH_DECODE_FORMAT_FAILURE;
    }

    if (PersistentFaultHistory_DecodeU32(
            &bytes[PFH_COMMIT_OFFSET]) != PFH_VALID_COMMIT)
    {
        return PFH_DECODE_UNCOMMITTED;
    }

    if ((PersistentFaultHistory_DecodeU32(
             &bytes[PFH_MAGIC_OFFSET]) != PFH_MAGIC) ||
        (PersistentFaultHistory_DecodeU16(
             &bytes[PFH_MEDIA_VERSION_OFFSET]) != PFH_MEDIA_VERSION) ||
        (PersistentFaultHistory_DecodeU16(
             &bytes[PFH_RECORD_LENGTH_OFFSET]) != PFH_RECORD_LENGTH) ||
        (PersistentFaultHistory_DecodeU32(
             &bytes[PFH_BOOT_SESSION_OFFSET]) == 0U) ||
        (bytes[PFH_RESERVED_OFFSET] != 0U))
    {
        return PFH_DECODE_FORMAT_FAILURE;
    }

    memset(record, 0, sizeof(*record));
    record->sequence = PersistentFaultHistory_DecodeU32(
        &bytes[PFH_SEQUENCE_OFFSET]
    );
    record->boot_session_id = PersistentFaultHistory_DecodeU32(
        &bytes[PFH_BOOT_SESSION_OFFSET]
    );
    record->timestamp_ms = PersistentFaultHistory_DecodeU32(
        &bytes[PFH_TIMESTAMP_OFFSET]
    );

    if (!PersistentFaultHistory_DecodeSemantics(bytes, record))
    {
        return PFH_DECODE_SEMANTIC_FAILURE;
    }

    if (PersistentFaultHistory_DecodeU32(
            &bytes[PFH_CRC_OFFSET]) !=
        PersistentFaultHistory_CalculateCrc32(
            bytes,
            PFH_CRC_INPUT_LENGTH))
    {
        return PFH_DECODE_CRC_FAILURE;
    }

    return PFH_DECODE_VALID;
}

static uint16_t PersistentFaultHistory_SlotAddress(uint16_t slot_index)
{
    return (uint16_t)(PFH_JOURNAL_BASE_ADDRESS +
                      ((uint32_t)slot_index * PFH_SLOT_LENGTH));
}

static bool PersistentFaultHistory_IsSlotValid(uint16_t slot_index)
{
    const uint16_t byte_index = (uint16_t)(slot_index / 8U);
    const uint8_t mask = (uint8_t)(1U << (slot_index % 8U));
    return (slot_validity[byte_index] & mask) != 0U;
}

static void PersistentFaultHistory_SetSlotValid(
    uint16_t slot_index,
    bool valid
)
{
    const uint16_t byte_index = (uint16_t)(slot_index / 8U);
    const uint8_t mask = (uint8_t)(1U << (slot_index % 8U));

    if (valid)
    {
        slot_validity[byte_index] |= mask;
    }
    else
    {
        slot_validity[byte_index] &= (uint8_t)~mask;
    }
}

static void PersistentFaultHistory_RecordDecodeResult(
    PersistentFaultHistoryDecodeResult result
)
{
    switch (result)
    {
        case PFH_DECODE_UNCOMMITTED:
            PersistentFaultHistory_Increment(
                &journal_snapshot.scanned_uncommitted_records
            );
            break;

        case PFH_DECODE_FORMAT_FAILURE:
            PersistentFaultHistory_Increment(
                &journal_snapshot.scan_format_failures
            );
            break;

        case PFH_DECODE_SEMANTIC_FAILURE:
            PersistentFaultHistory_Increment(
                &journal_snapshot.scan_semantic_failures
            );
            break;

        case PFH_DECODE_CRC_FAILURE:
            PersistentFaultHistory_Increment(
                &journal_snapshot.scan_crc_failures
            );
            break;

        case PFH_DECODE_VALID:
        default:
            break;
    }
}

static bool PersistentFaultHistory_ConsiderCandidate(
    const PersistentFaultHistoryRecord *record,
    uint16_t slot_index,
    bool *candidate_valid,
    PersistentFaultHistoryRecord *candidate,
    uint16_t *candidate_slot,
    uint32_t *maximum_age
)
{
    if ((record == NULL) ||
        (candidate_valid == NULL) ||
        (candidate == NULL) ||
        (candidate_slot == NULL) ||
        (maximum_age == NULL))
    {
        return false;
    }

    if (!*candidate_valid)
    {
        *candidate_valid = true;
        *candidate = *record;
        *candidate_slot = slot_index;
        *maximum_age = 0U;
        return true;
    }

    const uint32_t forward_delta = record->sequence - candidate->sequence;

    if ((forward_delta == 0U) ||
        (forward_delta == PFH_SERIAL_HALF_RANGE))
    {
        return false;
    }

    if (forward_delta < PFH_SERIAL_HALF_RANGE)
    {
        if ((uint64_t)forward_delta + (uint64_t)(*maximum_age) >=
            (uint64_t)PFH_SERIAL_HALF_RANGE)
        {
            return false;
        }

        *maximum_age += forward_delta;
        *candidate = *record;
        *candidate_slot = slot_index;
        return true;
    }

    const uint32_t record_age = candidate->sequence - record->sequence;

    if (record_age > *maximum_age)
    {
        *maximum_age = record_age;
    }

    return true;
}

static bool PersistentFaultHistory_Scan(void)
{
    bool candidate_valid = false;
    bool sequence_set_valid = true;
    PersistentFaultHistoryRecord candidate;
    uint16_t candidate_slot = 0U;
    uint32_t maximum_age = 0U;

    memset(&candidate, 0, sizeof(candidate));

    for (uint32_t chunk_offset = 0U;
         chunk_offset < PFH_JOURNAL_LENGTH;
         chunk_offset += PFH_SCAN_CHUNK_LENGTH)
    {
        if (!FramDevice_Read(
                (uint16_t)(PFH_JOURNAL_BASE_ADDRESS + chunk_offset),
                scan_buffer,
                sizeof(scan_buffer)))
        {
            PersistentFaultHistory_Increment(
                &journal_snapshot.recovery_io_failures
            );
            return false;
        }

        PersistentFaultHistory_Increment(
            &journal_snapshot.scan_chunks_read
        );

        for (uint16_t local_slot = 0U;
             local_slot < PFH_SLOTS_PER_SCAN_CHUNK;
             local_slot++)
        {
            const uint16_t slot_index =
                (uint16_t)((chunk_offset / PFH_SLOT_LENGTH) +
                           local_slot);
            const uint8_t *const slot_bytes =
                &scan_buffer[(size_t)local_slot * PFH_SLOT_LENGTH];
            PersistentFaultHistoryRecord decoded;
            const PersistentFaultHistoryDecodeResult result =
                PersistentFaultHistory_DecodeRecord(
                    slot_bytes,
                    &decoded
                );

            if (result != PFH_DECODE_VALID)
            {
                PersistentFaultHistory_RecordDecodeResult(result);
                continue;
            }

            PersistentFaultHistory_SetSlotValid(slot_index, true);
            journal_snapshot.valid_record_count++;
            PersistentFaultHistory_Increment(
                &journal_snapshot.scanned_valid_records
            );

            if (sequence_set_valid &&
                !PersistentFaultHistory_ConsiderCandidate(
                    &decoded,
                    slot_index,
                    &candidate_valid,
                    &candidate,
                    &candidate_slot,
                    &maximum_age))
            {
                sequence_set_valid = false;
            }
        }
    }

    if (!sequence_set_valid)
    {
        journal_snapshot.recovery_conflict = true;
        return false;
    }

    if (!candidate_valid)
    {
        journal_snapshot.next_slot_index = 0U;
        journal_snapshot.next_sequence = 1U;
        journal_snapshot.boot_session_id = 1U;
        return true;
    }

    journal_snapshot.newest_record_valid = true;
    journal_snapshot.newest_record = candidate;
    journal_snapshot.next_slot_index =
        (uint16_t)((candidate_slot + 1U) %
                   PERSISTENT_FAULT_HISTORY_SLOT_COUNT);
    journal_snapshot.next_sequence = candidate.sequence + 1U;
    journal_snapshot.boot_session_id = candidate.boot_session_id + 1U;

    if (journal_snapshot.boot_session_id == 0U)
    {
        journal_snapshot.boot_session_id = 1U;
    }

    return true;
}

static void PersistentFaultHistory_RemoveQueueHead(void)
{
    if (queue_count == 0U)
    {
        return;
    }

    memset(&pending_queue[queue_head], 0, sizeof(pending_queue[queue_head]));
    queue_head++;

    if (queue_head >= PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY)
    {
        queue_head = 0U;
    }

    queue_count--;
    journal_snapshot.queue_depth = queue_count;
}

static void PersistentFaultHistory_AdvanceTarget(void)
{
    journal_snapshot.next_slot_index =
        (uint16_t)((journal_snapshot.next_slot_index + 1U) %
                   PERSISTENT_FAULT_HISTORY_SLOT_COUNT);
    journal_snapshot.next_sequence++;
}

static void PersistentFaultHistory_ResetActive(void)
{
    memset(&active_record, 0, sizeof(active_record));
    memset(active_encoded_record, 0, sizeof(active_encoded_record));
    active_slot_index = PERSISTENT_FAULT_HISTORY_NO_SLOT;
    journal_snapshot.active_slot_index =
        PERSISTENT_FAULT_HISTORY_NO_SLOT;
    journal_snapshot.append_active = false;
    journal_snapshot.phase = PERSISTENT_FAULT_HISTORY_PHASE_IDLE;
}

static void PersistentFaultHistory_FinishFailure(bool verification_failure)
{
    PersistentFaultHistory_Increment(&journal_snapshot.failed_appends);

    if (verification_failure)
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.verification_failures
        );
    }
    else
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.append_io_failures
        );
    }

    PersistentFaultHistory_AdvanceTarget();
    PersistentFaultHistory_RemoveQueueHead();
    PersistentFaultHistory_ResetActive();
}

static void PersistentFaultHistory_FinishSuccess(void)
{
    if (!PersistentFaultHistory_IsSlotValid(active_slot_index))
    {
        PersistentFaultHistory_SetSlotValid(active_slot_index, true);

        if (journal_snapshot.valid_record_count <
            PERSISTENT_FAULT_HISTORY_SLOT_COUNT)
        {
            journal_snapshot.valid_record_count++;
        }
    }

    journal_snapshot.newest_record_valid = true;
    journal_snapshot.newest_record = active_record;
    PersistentFaultHistory_Increment(&journal_snapshot.successful_appends);
    PersistentFaultHistory_AdvanceTarget();
    PersistentFaultHistory_RemoveQueueHead();
    PersistentFaultHistory_ResetActive();
}

static bool PersistentFaultHistory_SerializeActive(void)
{
    uint8_t fault_code;
    uint8_t event_code;
    uint8_t state_code;

    if (!PersistentFaultHistory_EncodeSemantics(
            active_record.fault,
            active_record.event_type,
            active_record.state_after_event,
            &fault_code,
            &event_code,
            &state_code))
    {
        return false;
    }

    memset(active_encoded_record, 0, sizeof(active_encoded_record));
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_MAGIC_OFFSET],
        PFH_MAGIC
    );
    PersistentFaultHistory_EncodeU16(
        &active_encoded_record[PFH_MEDIA_VERSION_OFFSET],
        PFH_MEDIA_VERSION
    );
    PersistentFaultHistory_EncodeU16(
        &active_encoded_record[PFH_RECORD_LENGTH_OFFSET],
        PFH_RECORD_LENGTH
    );
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_SEQUENCE_OFFSET],
        active_record.sequence
    );
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_BOOT_SESSION_OFFSET],
        active_record.boot_session_id
    );
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_TIMESTAMP_OFFSET],
        active_record.timestamp_ms
    );
    active_encoded_record[PFH_FAULT_CODE_OFFSET] = fault_code;
    active_encoded_record[PFH_EVENT_CODE_OFFSET] = event_code;
    active_encoded_record[PFH_STATE_CODE_OFFSET] = state_code;
    active_encoded_record[PFH_RESERVED_OFFSET] = 0U;
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_CRC_OFFSET],
        PersistentFaultHistory_CalculateCrc32(
            active_encoded_record,
            PFH_CRC_INPUT_LENGTH)
    );
    PersistentFaultHistory_EncodeU32(
        &active_encoded_record[PFH_COMMIT_OFFSET],
        PFH_VALID_COMMIT
    );
    return true;
}

static void PersistentFaultHistory_StartAppend(void)
{
    if ((queue_count == 0U) || !journal_snapshot.ready)
    {
        return;
    }

    const FaultHistoryRecord *const pending = &pending_queue[queue_head];
    memset(&active_record, 0, sizeof(active_record));
    active_record.sequence = journal_snapshot.next_sequence;
    active_record.boot_session_id = journal_snapshot.boot_session_id;
    active_record.timestamp_ms = pending->timestamp_ms;
    active_record.fault = pending->fault;
    active_record.event_type = pending->event_type;
    active_record.state_after_event = pending->state_after_event;
    active_slot_index = journal_snapshot.next_slot_index;

    if (!PersistentFaultHistory_SerializeActive())
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.unsupported_record_count
        );
        PersistentFaultHistory_AdvanceTarget();
        PersistentFaultHistory_RemoveQueueHead();
        PersistentFaultHistory_ResetActive();
        return;
    }

    journal_snapshot.append_active = true;
    journal_snapshot.active_slot_index = active_slot_index;
    journal_snapshot.phase = PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE;
    PersistentFaultHistory_Increment(&journal_snapshot.append_attempts);
}

bool PersistentFaultHistory_Init(void)
{
    memset(&journal_snapshot, 0, sizeof(journal_snapshot));
    memset(pending_queue, 0, sizeof(pending_queue));
    memset(slot_validity, 0, sizeof(slot_validity));
    memset(scan_buffer, 0, sizeof(scan_buffer));
    memset(verify_buffer, 0, sizeof(verify_buffer));
    queue_head = 0U;
    queue_tail = 0U;
    queue_count = 0U;
    active_slot_index = PERSISTENT_FAULT_HISTORY_NO_SLOT;
    journal_snapshot.active_slot_index =
        PERSISTENT_FAULT_HISTORY_NO_SLOT;
    journal_snapshot.phase = PERSISTENT_FAULT_HISTORY_PHASE_IDLE;
    journal_snapshot.initialized = true;

    FramDeviceSnapshot device_snapshot;

    if (!FramDevice_GetSnapshot(&device_snapshot) ||
        !device_snapshot.ready ||
        !PersistentFaultHistory_Scan())
    {
        return false;
    }

    journal_snapshot.ready = true;

    const size_t ram_record_count = FaultHistory_GetCount();

    for (size_t index = 0U; index < ram_record_count; index++)
    {
        FaultHistoryRecord record;

        if (!FaultHistory_GetRecord(index, &record) ||
            !PersistentFaultHistory_QueueRecord(&record))
        {
            continue;
        }

        PersistentFaultHistory_Increment(
            &journal_snapshot.backfilled_records
        );
    }

    return true;
}

bool PersistentFaultHistory_QueueRecord(
    const FaultHistoryRecord *record
)
{
    uint8_t fault_code;
    uint8_t event_code;
    uint8_t state_code;

    if (!journal_snapshot.initialized || !journal_snapshot.ready)
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.unavailable_queue_attempts
        );
        return false;
    }

    if ((record == NULL) ||
        !PersistentFaultHistory_EncodeSemantics(
            record->fault,
            record->event_type,
            record->state_after_event,
            &fault_code,
            &event_code,
            &state_code))
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.unsupported_record_count
        );
        return false;
    }

    if (queue_count >= PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY)
    {
        PersistentFaultHistory_Increment(
            &journal_snapshot.queue_drop_count
        );
        return false;
    }

    pending_queue[queue_tail] = *record;
    queue_tail++;

    if (queue_tail >= PERSISTENT_FAULT_HISTORY_QUEUE_CAPACITY)
    {
        queue_tail = 0U;
    }

    queue_count++;
    journal_snapshot.queue_depth = queue_count;
    PersistentFaultHistory_Increment(&journal_snapshot.queued_records);
    return true;
}

void PersistentFaultHistory_Process(void)
{
    if (!journal_snapshot.ready)
    {
        return;
    }

    if (journal_snapshot.phase == PERSISTENT_FAULT_HISTORY_PHASE_IDLE)
    {
        PersistentFaultHistory_StartAppend();
        return;
    }

    const uint16_t slot_address =
        PersistentFaultHistory_SlotAddress(active_slot_index);

    switch (journal_snapshot.phase)
    {
        case PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE:
        {
            const uint8_t invalid_marker[PFH_COMMIT_LENGTH] = {0U};

            if (!FramDevice_Write(
                    (uint16_t)(slot_address + PFH_COMMIT_OFFSET),
                    invalid_marker,
                    sizeof(invalid_marker)))
            {
                PersistentFaultHistory_FinishFailure(false);
                return;
            }

            if (PersistentFaultHistory_IsSlotValid(active_slot_index))
            {
                PersistentFaultHistory_SetSlotValid(
                    active_slot_index,
                    false
                );

                if (journal_snapshot.valid_record_count > 0U)
                {
                    journal_snapshot.valid_record_count--;
                }
            }

            journal_snapshot.phase =
                PERSISTENT_FAULT_HISTORY_PHASE_WRITE_BODY;
            return;
        }

        case PERSISTENT_FAULT_HISTORY_PHASE_WRITE_BODY:
            if (!FramDevice_Write(
                    slot_address,
                    active_encoded_record,
                    PFH_BODY_LENGTH))
            {
                PersistentFaultHistory_FinishFailure(false);
                return;
            }

            journal_snapshot.phase =
                PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_BODY;
            return;

        case PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_BODY:
            if (!FramDevice_Read(
                    slot_address,
                    verify_buffer,
                    sizeof(verify_buffer)))
            {
                PersistentFaultHistory_FinishFailure(false);
                return;
            }

            if ((memcmp(
                     verify_buffer,
                     active_encoded_record,
                     PFH_BODY_LENGTH) != 0) ||
                (PersistentFaultHistory_DecodeU32(
                     &verify_buffer[PFH_COMMIT_OFFSET]) !=
                 PFH_INVALID_COMMIT))
            {
                PersistentFaultHistory_FinishFailure(true);
                return;
            }

            journal_snapshot.phase =
                PERSISTENT_FAULT_HISTORY_PHASE_COMMIT;
            return;

        case PERSISTENT_FAULT_HISTORY_PHASE_COMMIT:
            if (!FramDevice_Write(
                    (uint16_t)(slot_address + PFH_COMMIT_OFFSET),
                    &active_encoded_record[PFH_COMMIT_OFFSET],
                    PFH_COMMIT_LENGTH))
            {
                PersistentFaultHistory_FinishFailure(false);
                return;
            }

            journal_snapshot.phase =
                PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_COMMIT;
            return;

        case PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_COMMIT:
            if (!FramDevice_Read(
                    slot_address,
                    verify_buffer,
                    sizeof(verify_buffer)))
            {
                PersistentFaultHistory_FinishFailure(false);
                return;
            }

            if (memcmp(
                    verify_buffer,
                    active_encoded_record,
                    sizeof(verify_buffer)) != 0)
            {
                PersistentFaultHistory_FinishFailure(true);
                return;
            }

            PersistentFaultHistory_FinishSuccess();
            return;

        case PERSISTENT_FAULT_HISTORY_PHASE_IDLE:
        default:
            PersistentFaultHistory_ResetActive();
            return;
    }
}

bool PersistentFaultHistory_HasPendingWork(void)
{
    return journal_snapshot.ready &&
           ((queue_count > 0U) || journal_snapshot.append_active);
}

bool PersistentFaultHistory_GetSnapshot(
    PersistentFaultHistorySnapshot *snapshot
)
{
    if (snapshot == NULL)
    {
        return false;
    }

    *snapshot = journal_snapshot;
    return true;
}

bool PersistentFaultHistory_GetNewestRecord(
    PersistentFaultHistoryRecord *record
)
{
    if ((record == NULL) || !journal_snapshot.newest_record_valid)
    {
        return false;
    }

    *record = journal_snapshot.newest_record;
    return true;
}

const char *PersistentFaultHistory_PhaseToString(
    PersistentFaultHistoryPhase phase
)
{
    switch (phase)
    {
        case PERSISTENT_FAULT_HISTORY_PHASE_IDLE:
            return "IDLE";

        case PERSISTENT_FAULT_HISTORY_PHASE_INVALIDATE:
            return "INVALIDATE";

        case PERSISTENT_FAULT_HISTORY_PHASE_WRITE_BODY:
            return "WRITE_BODY";

        case PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_BODY:
            return "VERIFY_BODY";

        case PERSISTENT_FAULT_HISTORY_PHASE_COMMIT:
            return "COMMIT";

        case PERSISTENT_FAULT_HISTORY_PHASE_VERIFY_COMMIT:
            return "VERIFY_COMMIT";

        default:
            return "UNKNOWN";
    }
}
