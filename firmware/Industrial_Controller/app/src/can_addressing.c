/**
 * @file can_addressing.c
 * @brief Implements one startup-only CAN node identifier owner.
 */

#include "can_addressing.h"

#include "can_protocol_definition.h"
#include "can_update_transport.h"

static uint8_t active_node_id = CAN_PROTOCOL_NODE_ID;

_Static_assert(
    CAN_PROTOCOL_NODE_ID >= CAN_ADDRESSING_MIN_NODE_ID &&
    CAN_PROTOCOL_NODE_ID <= CAN_ADDRESSING_MAX_NODE_ID,
    "Default CAN node is outside the runtime range"
);

bool CanAddressing_Init(uint8_t node_id)
{
    if ((node_id < CAN_ADDRESSING_MIN_NODE_ID) ||
        (node_id > CAN_ADDRESSING_MAX_NODE_ID))
    {
        return false;
    }

    active_node_id = node_id;
    return true;
}

uint8_t CanAddressing_GetNodeId(void)
{
    return active_node_id;
}

uint16_t CanAddressing_GetRequestId(void)
{
    return (uint16_t)(CAN_PROTOCOL_REQUEST_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetResponseId(void)
{
    return (uint16_t)(CAN_PROTOCOL_RESPONSE_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetStatusId(void)
{
    return (uint16_t)(CAN_PROTOCOL_STATUS_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetAnalogId(void)
{
    return (uint16_t)(CAN_PROTOCOL_ANALOG_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetFaultEventId(void)
{
    return (uint16_t)(CAN_PROTOCOL_FAULT_EVENT_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetDiagnosticId(void)
{
    return (uint16_t)(CAN_PROTOCOL_DIAGNOSTIC_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetUpdateControlRequestId(void)
{
    return (uint16_t)(CAN_UPDATE_CONTROL_REQUEST_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetUpdateDataRequestId(void)
{
    return (uint16_t)(CAN_UPDATE_DATA_REQUEST_BASE_ID + active_node_id);
}

uint16_t CanAddressing_GetUpdateResponseId(void)
{
    return (uint16_t)(CAN_UPDATE_RESPONSE_BASE_ID + active_node_id);
}
