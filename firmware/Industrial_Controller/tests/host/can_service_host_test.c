/**
 * @file can_service_host_test.c
 * @brief Host-unit coverage for CAN mode policy and recovery behavior.
 */

#include "can_service.h"

#include "can.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_REQUEST_ID 0x201U
#define HOST_UPDATE_CONTROL_ID 0x301U
#define HOST_UPDATE_DATA_ID 0x321U

static CAN_TypeDef host_can_registers;
CAN_HandleTypeDef hcan1 =
{
    .Instance = &host_can_registers
};

static HAL_StatusTypeDef host_filter_result;
static HAL_StatusTypeDef host_start_result;
static HAL_StatusTypeDef host_transmit_result;
static HAL_StatusTypeDef host_receive_result;
static uint32_t host_tick_ms;
static uint32_t host_filter_calls;
static uint32_t host_start_calls;
static uint32_t host_transmit_calls;
static uint32_t host_receive_calls;
static uint32_t host_free_mailboxes;
static uint32_t host_receive_fifo_level;
static CAN_FilterTypeDef host_filter;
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

uint32_t HAL_GetTick(void)
{
    return host_tick_ms;
}

HAL_StatusTypeDef HAL_CAN_ConfigFilter(
    CAN_HandleTypeDef *handle,
    CAN_FilterTypeDef *filter
)
{
    (void)handle;
    host_filter_calls++;

    if (filter != NULL)
    {
        host_filter = *filter;
    }

    return host_filter_result;
}

HAL_StatusTypeDef HAL_CAN_Start(
    CAN_HandleTypeDef *handle
)
{
    (void)handle;
    host_start_calls++;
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
    host_transmit_calls++;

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
    host_receive_calls++;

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

static CanServiceConfiguration HostConfiguration(void)
{
    const CanServiceConfiguration configuration =
    {
        .normal_mode_standard_ids =
        {
            HOST_REQUEST_ID,
            HOST_UPDATE_CONTROL_ID,
            HOST_UPDATE_DATA_ID
        },
        .recovery_holdoff_ms =
            CAN_SERVICE_DEFAULT_RECOVERY_HOLDOFF_MS
    };

    return configuration;
}

static void HostResetFakes(void)
{
    memset(&host_can_registers, 0, sizeof(host_can_registers));
    memset(&host_filter, 0, sizeof(host_filter));
    memset(&hcan1.Init, 0, sizeof(hcan1.Init));
    hcan1.Instance = &host_can_registers;
    hcan1.Init.Mode = CAN_MODE_LOOPBACK;
    hcan1.Init.AutoBusOff = DISABLE;
    hcan1.Init.AutoRetransmission = DISABLE;
    host_filter_result = HAL_OK;
    host_start_result = HAL_OK;
    host_transmit_result = HAL_OK;
    host_receive_result = HAL_OK;
    host_tick_ms = 0U;
    host_filter_calls = 0U;
    host_start_calls = 0U;
    host_transmit_calls = 0U;
    host_receive_calls = 0U;
    host_free_mailboxes = 3U;
    host_receive_fifo_level = 0U;
    memset(&host_receive_header, 0, sizeof(host_receive_header));
    memset(host_receive_data, 0, sizeof(host_receive_data));
}

static CanFrame HostCreateFrame(void)
{
    CanFrame frame = {0};

    frame.id = HOST_REQUEST_ID;
    frame.id_type = CAN_ID_STANDARD;
    frame.data_length = CAN_SERVICE_MAX_DATA_LENGTH;
    frame.data[0] = 0x10U;
    return frame;
}

static void HostEnterBusOff(void)
{
    host_can_registers.ESR = CAN_ESR_BOFF;
    CanService_Process();
}

static void HostStartRecoveryAt(uint32_t tick_ms)
{
    host_tick_ms = tick_ms;
    host_can_registers.ESR = 0U;
    CanService_Process();
}

static void TestInvalidInitialization(void)
{
    CanServiceConfiguration configuration = HostConfiguration();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(!CanService_Init(NULL));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);
    HOST_EXPECT(!CanService_IsReady());
    HOST_EXPECT(CanService_GetMode() == CAN_SERVICE_MODE_UNSUPPORTED);
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(!diagnostics.initialized);
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_NOT_INITIALIZED
    );

    HostResetFakes();
    configuration.normal_mode_standard_ids[0] = 0x800U;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    configuration = HostConfiguration();
    configuration.normal_mode_standard_ids[2] = HOST_REQUEST_ID;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    configuration = HostConfiguration();
    configuration.recovery_holdoff_ms = 0U;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    hcan1.Instance = NULL;
    configuration = HostConfiguration();
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);
    HOST_EXPECT(!CanService_GetDiagnostics(NULL));
}

static void TestLoopbackInitialization(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    HOST_EXPECT(CanService_IsReady());
    HOST_EXPECT(
        CanService_GetMode() ==
        CAN_SERVICE_MODE_INTERNAL_LOOPBACK
    );
    HOST_EXPECT(host_filter_calls == 1U);
    HOST_EXPECT(host_start_calls == 1U);
    HOST_EXPECT(host_filter.FilterIdHigh == 0U);
    HOST_EXPECT(host_filter.FilterIdLow == 0U);
    HOST_EXPECT(host_filter.FilterMaskIdHigh == 0U);
    HOST_EXPECT(host_filter.FilterMaskIdLow == 0U);
    HOST_EXPECT(host_filter.FilterMode == CAN_FILTERMODE_IDMASK);
    HOST_EXPECT(host_filter.FilterScale == CAN_FILTERSCALE_32BIT);
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.initialized);
    HOST_EXPECT(diagnostics.ready);
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_OPERATIONAL
    );
}

static void TestNormalInitialization(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    hcan1.Init.Mode = CAN_MODE_NORMAL;
    hcan1.Init.AutoBusOff = ENABLE;
    hcan1.Init.AutoRetransmission = ENABLE;

    HOST_EXPECT(CanService_Init(&configuration));
    HOST_EXPECT(CanService_IsReady());
    HOST_EXPECT(CanService_GetMode() == CAN_SERVICE_MODE_NORMAL);
    HOST_EXPECT(host_filter.FilterMode == CAN_FILTERMODE_IDLIST);
    HOST_EXPECT(host_filter.FilterScale == CAN_FILTERSCALE_16BIT);
    HOST_EXPECT(host_filter.FilterIdHigh == (HOST_REQUEST_ID << 5U));
    HOST_EXPECT(host_filter.FilterIdLow ==
                (HOST_UPDATE_CONTROL_ID << 5U));
    HOST_EXPECT(host_filter.FilterMaskIdHigh ==
                (HOST_UPDATE_DATA_ID << 5U));
    HOST_EXPECT(host_filter.FilterMaskIdLow ==
                (HOST_REQUEST_ID << 5U));
    HOST_EXPECT(host_filter.FilterFIFOAssignment == CAN_RX_FIFO0);
    HOST_EXPECT(host_filter.FilterActivation == ENABLE);
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.mode == CAN_SERVICE_MODE_NORMAL);
}

static void TestRejectedGeneratedPolicies(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();

    HostResetFakes();
    hcan1.Init.Mode = CAN_MODE_NORMAL;
    hcan1.Init.AutoBusOff = DISABLE;
    hcan1.Init.AutoRetransmission = ENABLE;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    hcan1.Init.Mode = CAN_MODE_NORMAL;
    hcan1.Init.AutoBusOff = ENABLE;
    hcan1.Init.AutoRetransmission = DISABLE;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    hcan1.Init.Mode = CAN_MODE_SILENT;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);

    HostResetFakes();
    hcan1.Init.Mode = CAN_MODE_SILENT_LOOPBACK;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(host_filter_calls == 0U);
}

static void TestHalInitializationFailures(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();

    HostResetFakes();
    host_filter_result = HAL_ERROR;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(!CanService_IsReady());
    HOST_EXPECT(host_filter_calls == 1U);
    HOST_EXPECT(host_start_calls == 0U);

    HostResetFakes();
    host_start_result = HAL_ERROR;
    HOST_EXPECT(!CanService_Init(&configuration));
    HOST_EXPECT(!CanService_IsReady());
    HOST_EXPECT(host_filter_calls == 1U);
    HOST_EXPECT(host_start_calls == 1U);
}

static void TestTransmitCounters(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanFrame frame;
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    frame = HostCreateFrame();

    HOST_EXPECT(CanService_Send(&frame));
    HOST_EXPECT(host_transmit_calls == 1U);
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
    const CanServiceConfiguration configuration = HostConfiguration();
    CanFrame frame;
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    host_receive_fifo_level = 1U;
    host_receive_header.StdId = 0x241U;
    host_receive_header.IDE = CAN_ID_STD;
    host_receive_header.DLC = CAN_SERVICE_MAX_DATA_LENGTH;
    host_receive_data[0] = 0x10U;

    HOST_EXPECT(CanService_TryReceive(&frame));
    HOST_EXPECT(frame.id == 0x241U);
    HOST_EXPECT(frame.id_type == CAN_ID_STANDARD);
    HOST_EXPECT(frame.data[0] == 0x10U);
    HOST_EXPECT(host_receive_calls == 1U);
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

    host_receive_header.DLC = CAN_SERVICE_MAX_DATA_LENGTH;
    host_receive_header.RTR = CAN_RTR_REMOTE;
    HOST_EXPECT(!CanService_TryReceive(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_failures == 2U);
    HOST_EXPECT(!CanService_TryReceive(NULL));
}

static void TestBusOffAndRecovery(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanFrame frame = HostCreateFrame();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    host_can_registers.ESR =
        (7U << 24U) |
        (9U << 16U) |
        CAN_ESR_EWGF |
        CAN_ESR_EPVF |
        CAN_ESR_BOFF;
    CanService_Process();

    HOST_EXPECT(!CanService_IsReady());
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.receive_error_counter == 7U);
    HOST_EXPECT(diagnostics.transmit_error_counter == 9U);
    HOST_EXPECT(diagnostics.error_warning_entries == 1U);
    HOST_EXPECT(diagnostics.error_passive_entries == 1U);
    HOST_EXPECT(diagnostics.bus_off_entries == 1U);
    HOST_EXPECT(diagnostics.bus_off_observed);
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_BUS_OFF
    );

    HOST_EXPECT(!CanService_Send(&frame));
    HOST_EXPECT(!CanService_TryReceive(&frame));
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.suppressed_transmissions == 1U);
    HOST_EXPECT(diagnostics.suppressed_receptions == 1U);
    HOST_EXPECT(host_transmit_calls == 0U);
    HOST_EXPECT(host_receive_calls == 0U);

    HostStartRecoveryAt(10U);
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_HOLDOFF
    );
    host_tick_ms = 1009U;
    CanService_Process();
    HOST_EXPECT(!CanService_IsReady());
    host_tick_ms = 1010U;
    CanService_Process();
    HOST_EXPECT(CanService_IsReady());
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.completed_recoveries == 1U);
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_OPERATIONAL
    );
}

static void TestRecoveryInterruptions(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    HostEnterBusOff();
    HostStartRecoveryAt(100U);
    host_tick_ms = 500U;
    host_can_registers.ESR = CAN_ESR_EWGF;
    CanService_Process();
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.recovery_interruptions == 1U);
    HOST_EXPECT(!CanService_IsReady());

    host_tick_ms = 600U;
    host_can_registers.ESR = 0U;
    CanService_Process();
    host_tick_ms = 1599U;
    CanService_Process();
    HOST_EXPECT(!CanService_IsReady());
    host_tick_ms = 1600U;
    CanService_Process();
    HOST_EXPECT(CanService_IsReady());

    HostEnterBusOff();
    HostStartRecoveryAt(2000U);
    host_tick_ms = 2100U;
    host_can_registers.ESR = CAN_ESR_BOFF;
    CanService_Process();
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.bus_off_entries == 2U);
    HOST_EXPECT(diagnostics.recovery_interruptions == 2U);
    HOST_EXPECT(
        diagnostics.recovery_state ==
        CAN_SERVICE_RECOVERY_BUS_OFF
    );
}

static void TestRecoveryTickWrap(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanServiceDiagnostics diagnostics;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    HostEnterBusOff();
    HostStartRecoveryAt(UINT32_MAX - 500U);

    host_tick_ms = 498U;
    CanService_Process();
    HOST_EXPECT(!CanService_IsReady());
    host_tick_ms = 499U;
    CanService_Process();
    HOST_EXPECT(CanService_IsReady());
    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.completed_recoveries == 1U);
}

static void TestCounterSaturation(void)
{
    const CanServiceConfiguration configuration = HostConfiguration();
    CanFrame frame = HostCreateFrame();
    CanServiceDiagnostics diagnostics;
    uint32_t attempt;

    HostResetFakes();
    HOST_EXPECT(CanService_Init(&configuration));
    HostEnterBusOff();

    for (attempt = 0U; attempt < 4U; attempt++)
    {
        HOST_EXPECT(!CanService_Send(&frame));
        HOST_EXPECT(!CanService_TryReceive(&frame));
    }

    HOST_EXPECT(CanService_GetDiagnostics(&diagnostics));
    HOST_EXPECT(diagnostics.suppressed_transmissions == 2U);
    HOST_EXPECT(diagnostics.suppressed_receptions == 2U);
}

static void TestDiagnosticStrings(void)
{
    HOST_EXPECT(
        strcmp(
            CanService_ModeToString(
                CAN_SERVICE_MODE_INTERNAL_LOOPBACK
            ),
            "LOOPBACK"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_ModeToString(CAN_SERVICE_MODE_NORMAL),
            "NORMAL"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_ModeToString(
                CAN_SERVICE_MODE_UNSUPPORTED
            ),
            "UNSUPPORTED"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_RecoveryStateToString(
                CAN_SERVICE_RECOVERY_NOT_INITIALIZED
            ),
            "NOT_INITIALIZED"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_RecoveryStateToString(
                CAN_SERVICE_RECOVERY_OPERATIONAL
            ),
            "OPERATIONAL"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_RecoveryStateToString(
                CAN_SERVICE_RECOVERY_BUS_OFF
            ),
            "BUS_OFF"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_RecoveryStateToString(
                CAN_SERVICE_RECOVERY_HOLDOFF
            ),
            "RECOVERY_HOLDOFF"
        ) == 0
    );
    HOST_EXPECT(
        strcmp(
            CanService_RecoveryStateToString(
                (CanServiceRecoveryState)99
            ),
            "UNKNOWN"
        ) == 0
    );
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
    RunTest("invalid_initialization", TestInvalidInitialization);
    RunTest("loopback_initialization", TestLoopbackInitialization);
    RunTest("normal_initialization", TestNormalInitialization);
    RunTest("rejected_generated_policies", TestRejectedGeneratedPolicies);
    RunTest("hal_initialization_failures", TestHalInitializationFailures);
    RunTest("transmit_counters", TestTransmitCounters);
    RunTest("receive_counters", TestReceiveCounters);
    RunTest("bus_off_recovery", TestBusOffAndRecovery);
    RunTest("recovery_interruptions", TestRecoveryInterruptions);
    RunTest("recovery_tick_wrap", TestRecoveryTickWrap);
    RunTest("counter_saturation", TestCounterSaturation);
    RunTest("diagnostic_strings", TestDiagnosticStrings);

    (void)printf(
        "SUMMARY assertions=%lu failures=%lu\n",
        (unsigned long)host_assertion_count,
        (unsigned long)host_failure_count
    );

    return host_failure_count == 0U ? 0 : 1;
}
