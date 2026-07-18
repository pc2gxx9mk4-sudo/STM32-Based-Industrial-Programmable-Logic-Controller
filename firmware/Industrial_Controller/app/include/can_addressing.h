/**
 * @file can_addressing.h
 * @brief Owns the immutable runtime CAN node and derived identifiers.
 */

#ifndef CAN_ADDRESSING_H
#define CAN_ADDRESSING_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Lowest and highest protocol-1.0 node identifiers. */
#define CAN_ADDRESSING_MIN_NODE_ID  1U
#define CAN_ADDRESSING_MAX_NODE_ID  31U

/** @brief Applies one startup node identifier to every CAN consumer. */
bool CanAddressing_Init(uint8_t node_id);

/** @brief Returns the active node identifier. */
uint8_t CanAddressing_GetNodeId(void);

uint16_t CanAddressing_GetRequestId(void);
uint16_t CanAddressing_GetResponseId(void);
uint16_t CanAddressing_GetStatusId(void);
uint16_t CanAddressing_GetAnalogId(void);
uint16_t CanAddressing_GetFaultEventId(void);
uint16_t CanAddressing_GetDiagnosticId(void);
uint16_t CanAddressing_GetUpdateControlRequestId(void);
uint16_t CanAddressing_GetUpdateDataRequestId(void);
uint16_t CanAddressing_GetUpdateResponseId(void);

#endif /* CAN_ADDRESSING_H */
