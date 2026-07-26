/**
 * @file can.h
 * @brief Minimal bxCAN HAL fake used by CanService host tests.
 */

#ifndef HOST_TEST_FAKE_CAN_H
#define HOST_TEST_FAKE_CAN_H

#include <stdint.h>

#ifndef HOST_TEST_HAL_STATUS_TYPE_DEFINED
#define HOST_TEST_HAL_STATUS_TYPE_DEFINED
typedef enum
{
    HAL_OK = 0,
    HAL_ERROR = 1
} HAL_StatusTypeDef;
#endif

typedef struct
{
    uint32_t ESR;
} CAN_TypeDef;

typedef struct
{
    uint32_t Prescaler;
    uint32_t Mode;
    uint32_t SyncJumpWidth;
    uint32_t TimeSeg1;
    uint32_t TimeSeg2;
    uint32_t TimeTriggeredMode;
    uint32_t AutoBusOff;
    uint32_t AutoWakeUp;
    uint32_t AutoRetransmission;
    uint32_t ReceiveFifoLocked;
    uint32_t TransmitFifoPriority;
} CAN_InitTypeDef;

typedef struct
{
    CAN_TypeDef *Instance;
    CAN_InitTypeDef Init;
} CAN_HandleTypeDef;

typedef struct
{
    uint32_t FilterBank;
    uint32_t FilterMode;
    uint32_t FilterScale;
    uint32_t FilterIdHigh;
    uint32_t FilterIdLow;
    uint32_t FilterMaskIdHigh;
    uint32_t FilterMaskIdLow;
    uint32_t FilterFIFOAssignment;
    uint32_t FilterActivation;
    uint32_t SlaveStartFilterBank;
} CAN_FilterTypeDef;

typedef struct
{
    uint32_t StdId;
    uint32_t ExtId;
    uint32_t IDE;
    uint32_t RTR;
    uint32_t DLC;
    uint32_t TransmitGlobalTime;
} CAN_TxHeaderTypeDef;

typedef struct
{
    uint32_t StdId;
    uint32_t ExtId;
    uint32_t IDE;
    uint32_t RTR;
    uint32_t DLC;
} CAN_RxHeaderTypeDef;

#define CAN_FILTERMODE_IDMASK     0U
#define CAN_FILTERMODE_IDLIST     1U
#define CAN_FILTERSCALE_16BIT     0U
#define CAN_FILTERSCALE_32BIT     1U
#define CAN_RX_FIFO0              0U
#define ENABLE                    1U
#define DISABLE                   0U
#define CAN_RTR_DATA              0U
#define CAN_RTR_REMOTE            2U
#define CAN_ID_STD                0U
#define CAN_ID_EXT                1U
#define CAN_MODE_NORMAL           0U
#define CAN_MODE_LOOPBACK         1U
#define CAN_MODE_SILENT           2U
#define CAN_MODE_SILENT_LOOPBACK  3U
#define CAN_SJW_1TQ               1U
#define CAN_BS1_11TQ              11U
#define CAN_BS2_2TQ               2U

#define CAN_ESR_EWGF  (1U << 0U)
#define CAN_ESR_EPVF  (1U << 1U)
#define CAN_ESR_BOFF  (1U << 2U)

extern CAN_HandleTypeDef hcan1;
extern CAN_TypeDef host_can1_instance;

#define CAN1 (&host_can1_instance)

uint32_t HAL_GetTick(void);

HAL_StatusTypeDef HAL_CAN_ConfigFilter(
    CAN_HandleTypeDef *handle,
    CAN_FilterTypeDef *filter
);

HAL_StatusTypeDef HAL_CAN_Start(
    CAN_HandleTypeDef *handle
);

uint32_t HAL_CAN_GetTxMailboxesFreeLevel(
    CAN_HandleTypeDef *handle
);

HAL_StatusTypeDef HAL_CAN_AddTxMessage(
    CAN_HandleTypeDef *handle,
    CAN_TxHeaderTypeDef *header,
    uint8_t data[],
    uint32_t *mailbox
);

uint32_t HAL_CAN_GetRxFifoFillLevel(
    CAN_HandleTypeDef *handle,
    uint32_t fifo
);

HAL_StatusTypeDef HAL_CAN_GetRxMessage(
    CAN_HandleTypeDef *handle,
    uint32_t fifo,
    CAN_RxHeaderTypeDef *header,
    uint8_t data[]
);

#endif /* HOST_TEST_FAKE_CAN_H */
