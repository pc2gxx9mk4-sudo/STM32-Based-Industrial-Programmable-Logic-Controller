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
 * @brief CAN identifier formats supported by CAN 2.0B.
 */
typedef enum
{
    CAN_ID_STANDARD = 0,
    CAN_ID_EXTENDED
} CanIdType;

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
 * @brief Configures CAN filters and starts the CAN peripheral.
 *
 * MX_CAN1_Init() must already have completed before this function is called.
 *
 * @return true if the CAN service started successfully; otherwise false.
 */
bool CanService_Init(void);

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

#endif /* CAN_SERVICE_H */