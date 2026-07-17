# Decision: Isolated CAN Physical Layer Baseline

## Decision

Use TI ISO1042DW as the custom-PCB CAN transceiver baseline. Use RECOM
R1SX-3.305/H as the initial isolated 3.3 V-to-5 V power reference, following
the R-REF03-CAN1 implementation. Retain TCAN1042HGV-Q1 only as a possible
non-isolated bench-adapter alternative.

## Status

Accepted for software architecture and preliminary PCB planning. Final BOM,
power, creepage, EMC, availability, and cost approval remain open until
schematic review.

## Context

The controller is intended for an industrial environment, but installation
grounding, cable length, external equipment, and surge category are not yet
known. A non-isolated transceiver would make the product ground part of the CAN
reference network. The available development board has no external CAN
hardware, so the choice must be represented by requirements and HIL gates rather
than claimed as tested.

## Consequences

- PB8 and PB9 remain the only MCU CAN pins.
- No standby GPIO is allocated.
- The custom PCB needs a physical isolation barrier and isolated 5 V domain.
- TXD receives a logic-side recessive pull-up.
- CAN protection and termination live entirely on the isolated bus side.
- Normal-mode software requires ABOM and automatic retransmission.
- External CAN verification requires a second node and reviewed hardware.

## References

- [TI ISO1042 product and datasheet](https://www.ti.com/product/ISO1042)
- [RECOM R-REF03-CAN1 reference design](https://recom-power.com/pdf/Eval-Boards/R-REF03-CAN1.pdf)
- [TI TCAN1042HGV-Q1 alternative](https://www.ti.com/product/TCAN1042HGV-Q1)
