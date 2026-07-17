/**
 * @file can_service_host_test.c
 * @brief Host-unit coverage for CAN transport diagnostic ownership.
 */

#include "can_service.h"

#include "can.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static CAN_TypeDef host_can_registers;
CAN_HandleTypeDef hcan1 = {&host_can_registers};

static HAL_StatusTypeDef host_filter_result;
static HAL_StatusTypeDef host_start_result;
static HAL_StatusTypeDef host_transmit_result;
static HAL_StatusTypeDef host_receive_result;
static uint32_t host_free_mailboxes;
static uint32_t host_receive_fifo_level;
static CAN_RxHeaderTypeDef host_receive_header;
static uint8_t host_receive_data[CAN_SERVICE_MAX_DATA_LENGTH];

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
        (void)printf(
            "FAIL line=%d expression=%s\n",
            line,
            expression
        );
    }
}

HAL_StatusTypeDef HAL_CAN_ConfigFilter(
    CAN_HandleTypeDef *handle,
    CAN_FilterTypeDef *filter
)
{
    (void)handle;
    (void)filter;
    return host_filter_result;
}

HAL_StatusTypeDef HAL_CAN_Start(
    CAN_HandleTypeDef *handle
)
{
    (void)handle;
    return host_start_result;
}

uint32_t HAL_CAN_GetTxMailboxesFreeLevel(
    CAN_HandleTypeDef *handle
)
{
    (void)handle;
    return host_free_mailboxes;
}

HAL_StatusTypeDef HAL_CAN_AddTxMessage(
    CAN_HandleTypeDef *handle,
    CAN_TxHeaderTypeDef *header,
    uint8_t data[],
    uint32_t *mailbox
)
{
    (void)handle;
    (void)header;
    (void)data;

    if (mailbox != NULL)
    {
        *mailbox = 0U;
    }

    return host_transmit_result;
}

uint32_t HAL_CAN_GetRxFifoFillLevel(
    CAN_HandleTypeDef *handle,
    uint32_t fifo
)
{
    (void)handle;
    (void)fifo;
    return host_receive_fifo_level;
}

HAL_StatusTypeDef HAL_CAN_GetRxMessage(
    CAN_HandleTypeDef *handle,
    uint32_t fifo,
    CAN_RxHeaderTypeDef *header,
    uint8_t data[]
)
{
    (void)handle;
    (void)fifo;

    if (host_receive_result != HAL_OK)
    {
        return host_receive_result;
    }

    *header = host_receive_header;
    memcpy(
        data,
        host_receive_data,
        CAN_SERVICE_MAX_DATA_LENGTH
    );

    return HAL_OK;
}

static void HostResetFakes(void)
{
    memset(&host_can_registers, 0, sizeof(host_can_registers));
    hcan1.Instance = &host_can_registers;
    host_filter_result = HAL_OK;
    host_start_result = HAL_OK;
    host_transmit_result = HAL_OK;
    host_receive_result = HAL_OK;
    host_free_mailboxes = 3U;
    host_receive_fifo_level = 0U;
    memset(&host_receive_header, 0, sizeof(host_receive_header));
    memset(host_receive_data, 0, sizeof(host_receive_data));
}

static CanFrame HostCreateFrame(void)
{
    CanFrame frame = {0};

    frame.id = 0x201U;
    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_SERVICE_MAX_DATA_LENGTH;
    frame.data[0] = 0x10U;
    return frame;
}

static void TestInitialization(void)
{
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init());
    HOST_EXPECT(CanService_IsReady());
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.ready);

    HostResetFakes();
    host_filter_result = HAL_ERROR;
    HOST_EXPECT(!CanService_Init());
    HOST_EXPECT(!CanService_IsReady());

    HostResetFakes();
    host_start_result = HAL_ERROR;
    HOST_EXPECT(!CanService_Init());
    HOST_EXPECT(!CanService_IsReady());
}

static void TestTransmitCounters(void)
{
    CanFrame frame;
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init());
    frame = HostCreateFrame();

    HOST_EXPECT(CanService_Send(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.successful_transmissions == 1U);

    host_free_mailboxes = 0U;
    HOST_EXPECT(!CanService_Send(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.transmit_mailbox_unavailable == 1U);

    host_free_mailboxes = 1U;
    host_transmit_result = HAL_ERROR;
    HOST_EXPECT(!CanService_Send(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.transmit_failures == 1U);

    frame.id = 0x800U;
    HOST_EXPECT(!CanService_Send(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.invalid_transmit_requests == 1U);
}

static void TestReceiveCounters(void)
{
    CanFrame frame;
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init());
    host_receive_fifo_level = 1U;
    host_receive_header.StdId = 0x241U;
    host_receive_header.IDE = CAN_ID_STD;
    host_receive_header.DLC = CAN_SERVICE_MAX_DATA_LENGTH;
    host_receive_data[0] = 0x10U;

    HOST_EXPECT(CanService_TryReceive(&frame));
    HOST_EXPECT(frame.id == 0x241U);
    HOST_EXPECT(frame.id_type == CAN_ID_STANDARD);
    HOST_EXPECT(frame.data[0] == 0x10U);
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.successful_receptions == 1U);

    host_receive_result = HAL_ERROR;
    HOST_EXPECT(!CanService_TryReceive(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_failures == 1U);

    host_receive_result = HAL_OK;
    host_receive_header.DLC = CAN_SERVICE_MAX_DATA_LENGTH + 1U;
    HOST_EXPECT(!CanService_TryReceive(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_failures == 2U);
}

static void TestErrorStateTransitions(void)
{
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init());

    host_can_registers.ESR =
        (7U << 24U) |
        (9U << 16U) |
        CAN_ESR_EWGF |
        CAN_ESR_EPVF |
        CAN_ESR_BOFF;

    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_error_counter == 7U);
    HOST_EXPECT(diagnostics.transmit_error_counter == 9U);
    HOST_EXPECT(diagnostics.error_warning_active);
    HOST_EXPECT(diagnostics.error_passive_active);
    HOST_EXPECT(diagnostics.bus_off_active);
    HOST_EXPECT(diagnostics.bus_off_observed);
    HOST_EXPECT(diagnostics.error_warning_entries == 1U);
    HOST_EXPECT(diagnostics.error_passive_entries == 1U);
    HOST_EXPECT(diagnostics.bus_off_entries == 1U);

    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.bus_off_entries == 1U);

    host_can_registers.ESR = 0U;
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(!diagnostics.bus_off_active);
    HOST_EXPECT(diagnostics.bus_off_observed);

    host_can_registers.ESR = CAN_ESR_BOFF;
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.bus_off_entries == 2U);
}

static void RunTest(
    const char *name,
    void (*test_function)(void)
)
{
    const uint32_t failures_before = host_failure_count;

    test_function();

    (void)printf(
        "%s: %s\n",
        name,
        host_failure_count == failures_before ? "PASS" : "FAIL"
    );
}

int main(void)
{
    RunTest("initialization", TestInitialization);
    RunTest("transmit_counters", TestTransmitCounters);
    RunTest("receive_counters", TestReceiveCounters);
    RunTest("error_transitions", TestErrorStateTransitions);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
