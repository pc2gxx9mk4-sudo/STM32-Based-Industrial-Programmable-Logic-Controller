# Decision: Preliminary Industrial Analog Input Front End

## Status

Status: PROVISIONAL — SCHEMATIC AND ISOLATION GATES OPEN

Date: 2026-07-17

## Decision

Use STM32F446 ADC1 for the cost-oriented baseline with two protected buffers:

| Signal | MCU input | Preliminary conversion | Nominal ADC span |
|---|---|---|---|
| 0–10 V | PA0 / ADC1_IN0 | 100 kOhm / 33.2 kOhm divider + TLV9002 buffer | 0–2.49 V |
| 4–20 mA | PA1 / ADC1_IN1 | 120 Ohm precision shunt + TLV9002 buffer | 0.48–2.40 V |

Both paths require connector-side limiting/transient protection, local clamps,
RC filtering, reviewed analog grounding, and VDDA/VSSA decoupling. Exact
protection and filter components are not frozen here.

## Rationale

- Two slow channels do not inherently require an external high-speed ADC.
- The ranges use useful 12-bit ADC span while preserving diagnostic headroom.
- A high-impedance divider avoids excessive loading; its buffer isolates ADC
  sample-and-hold drive requirements.
- The 120 Ohm shunt creates 2.4 V burden and approximately 48 mW at 20 mA.
- TLV9002 offers two 1.8–5.5 V rail-to-rail, unity-gain-stable channels with
  input RFI/EMI filtering. It is a buffer, not a surge/isolation device.
- Per-device integer gain/offset calibration can compensate conversion errors
  only after a complete electrical error budget and production fixture exist.

TI TIPD164 demonstrates conditioned 0–10 V and 4–20 mA industrial inputs. ST
AN2834 requires source-impedance, sampling, reference noise, injection-current,
decoupling and layout review for ADC accuracy.

## Isolation Gate

The baseline shares field return with controller analog ground and is not yet
approved for production. Before schematic release decide common-mode range,
ground-potential difference, sensor power, channel/controller isolation,
insulation rating, test voltage, cable environment and surge class.

If isolation is required, use an isolated AFE/ADC architecture rather than
adding an unverified digital isolator after the internal ADC. Analog Devices
CN0414 is retained as a reference for an isolated AD4111-class PLC AFE.

## Required Schematic Work

- Complete worst-case accuracy and temperature error budget.
- Select divider/shunt tolerance, tempco, package, voltage/pulse/power ratings
  and Kelvin routing.
- Select terminal TVS, series impedance, clamps and any resettable fuse.
- Prove powered, unpowered, reverse, miswire, overvoltage and overcurrent cases.
- Select ADC RC networks from op-amp stability and acquisition calculations.
- Review VDDA/VSSA and reference measurement/calibration.
- Decide field return, shield, chassis and isolation boundaries.

## Rejected Alternatives

- Direct high-impedance divider to ADC: requires a less robust acquisition-
  settling boundary; the buffer is retained.
- Treat TLV9002 as field protection: its ratings do not replace surge design.
- Freeze non-isolated production hardware now: grounding is unresolved.
- Add a universal isolated 24-bit ADC now: deferred until accuracy/isolation
  requirements justify isolated power, SPI, cost and firmware complexity.

## Authoritative References

- [TI TLV9002](https://www.ti.com/product/TLV9002)
- [TI TIPD164](https://www.ti.com/tool/TIPD164)
- [ST AN2834](https://www.st.com/resource/en/application_note/an2834-how-to-optimize-the-adc-accuracy-in-the-stm32-mcus-stmicroelectronics.pdf)
- [Analog Devices CN0414](https://www.analog.com/en/resources/reference-designs/circuits-from-the-lab/cn0414.html)
