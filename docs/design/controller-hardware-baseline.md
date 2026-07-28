# Controller Hardware Baseline Design

## Document Status

Status: USER-FROZEN AND PROCURED; CUSTOM-PROFILE INTEGRATION AND HIL OPEN

Date: 2026-07-18

Procurement update: the user confirmed on 2026-07-26 that the PCB and complete
material set were ordered. The design below is retained as the as-ordered
prototype baseline. Remaining review findings are bring-up/HIL risks, not
authorization to silently change the manufactured nets or footprints.

## Architecture Position

This design closes the boundary between the completed bare-metal firmware
architecture and the future four-layer controller PCB. It deliberately keeps
the current NUCLEO-F446RE generated project as the directly flashable
development profile while defining a second future `STM32F446VE_CUSTOM_PCB`
profile for user generation in CubeMX after schematic review.

```text
24 V / field signals
        |
protection, isolation, scaling, drivers and buffers
        |
STM32F446VET6 LQFP100
        |
existing cooperative firmware modules and diagnostics
```

No RTOS is introduced. The existing cooperative main-loop, bounded queues,
fixed storage and `HAL_GetTick()` state machines remain the production-oriented
architecture for this feature set.

## MCU and Package Decision

The custom PCB uses `STM32F446VET6` in LQFP100. The exact RET6 LQFP64 used on
the NUCLEO was unavailable at the inventory snapshot, while the VET6 was active
and stocked. Both have the required 512 KiB Flash and STM32F446 peripheral
architecture; the larger package exposes more routing space and spare pins.

This is not an authorization to replace the current `.ioc` device manually.
The user will create/regenerate the custom-board CubeMX profile after the
schematic review. Application modules remain package-independent.

## Power Architecture

```text
J1 +24V
  -> 3 A / 60 V resettable fuse
  -> 3 A / 100 V series Schottky
  -> +24V_PROTECTED
       +-> SMBJ33A to POWER_GND
       +-> LMR36510 buck -> +5V_MAIN
            +-> TLV76733 LDO -> +3V3
            +-> R05C1TF05S converter A -> CAN_5V_ISO / CAN_GND
            +-> R05C1TF05S converter B -> RS485_5V_ISO / RS485_GND
       +-> DRV8803 VM/VCLAMP
       +-> two 500 mA branch PTCs -> output load-feed terminals

+3V3 -> MCU, logic, storage, analog buffer and USB bridge
```

The LMR36510 is configured for 5.0 V at 400 kHz using the manufacturer's
recommended 22 uH, 100 kOhm/24.9 kOhm feedback and ceramic input/output
network. A TLV76733 fixed 3.3 V LDO creates the logic rail from `+5V_MAIN`.
The allocated steady-state `+3V3` load is limited to 250 mA, so the LDO
dissipation budget is 0.425 W at a 5.0 V input; copper area and thermal
characterization remain required. The 1 A buck rating is for controller
electronics only; field-load current does not flow through the buck.

Each isolated bus uses its own regulated RECOM `R05C1TF05S-R` converter from
`+5V_MAIN`. VSEL is connected to VOUT+ for the fixed 5 V setting and CTRL is
connected to VIN+. This replaces the earlier unregulated R1SX proposal: the
R1SX load-regulation tolerance did not provide a worst-case guarantee below
the transceivers' 5.5 V maximum. The R05C1TF05S output is specified at
4.9-5.1 V, supplies up to 200 mA, and keeps the two isolated grounds separate.
The worst-case bus-side allocations are 73.4 mA for ISO1042 and 160 mA for
ISO1410; the complete 5 V rail remains below the 1 A buck budget after
converter loss and the 250 mA logic allocation. This budget must be measured
at minimum input voltage and maximum qualified ambient temperature.

## Ground and Isolation Domains

| Net | Scope | Permitted connection |
|---|---|---|
| `POWER_GND` / `DGND` | power input, buck, MCU logic, low-side outputs | one low-impedance controller domain |
| `AGND` | analog divider, shunt, op amp, VDDA return | quiet star to `DGND` at MCU analog-power entry |
| `DI_COM` | all four ISO1212 field channels | isolated from controller ground |
| `CAN_GND` | ISO1042 bus side and CAN connector reference | isolated from all other grounds |
| `RS485_GND` | ISO1410 bus side and RS-485 connector reference | isolated from all other grounds |
| `CHASSIS` | cable shields and plated enclosure bond points | no default DC bond to logic or bus grounds |

Optional high-voltage capacitive or resistive chassis bonds are DNP until the
enclosure and EMC plan are approved. Isolation barrier copper must not cross
under ISO1212, ISO1042, ISO1410 or the two R05C1TF05S modules.

## Digital Inputs

Two ISO1212 devices implement four group-isolated sinking inputs. For each
channel:

```text
DIx terminal -> 1 kOhm pulse-capable RTHR -> SENSEx
SENSEx -> 10 nF / 50 V -> DI_COM
SENSEx -> 562 Ohm RSENSE -> INx
FGNDx -> DI_COM
```

This is the TI Type 3 network: approximately 2.25 mA current limit and the
Type 3 voltage threshold family. ISO1212 provides ±60 V input tolerance and
reverse-polarity protection. The four field grounds are intentionally joined
to one `DI_COM`; channel-to-channel isolation is not claimed. SUB1 and SUB2
each receive only the manufacturer-recommended isolated 2 mm x 2 mm floating
copper island and are never connected to each other or a net.

VCC1 and EN are tied to +3V3, GND1 pins to DGND, and each VCC1 has 100 nF local
decoupling. PC0–PC3 are driven directly by OUT1/OUT2. PC0 polarity is made
healthy-high by field wiring and system semantics, not by an analog inversion.

## Digital Outputs

DRV8803 OUT1/OUT2 provide sinking outputs. PB6/PB7 drive IN1/IN2 through
small series resistors with 100 kOhm pull-downs. PB5 drives active-low nENBL;
a 10 kOhm pull-up to +3V3 guarantees reset disable. PB4 reads open-drain
nFAULT with a 10 kOhm pull-up. RESET is held low by 10 kOhm and has a test pad
for controlled fault reset. IN3/IN4 are tied low and OUT3/OUT4 are not routed.

VM and VCLAMP use +24V_PROTECTED. A 100 nF ceramic and 100 uF/50 V bulk
capacitor sit at the driver. Each load is wired between its separately PTC-
protected +24 V feed and the corresponding sinking OUT terminal. The exposed
pad and both GND pins connect to a copper heat spreader with thermal vias.

The firmware remains the primary functional limit at 500 mA target load; the
PTC and DRV8803 protections are not precision current regulators. Thermal,
inrush and inductive-energy tests are mandatory before rating the outputs.

## Analog Inputs

The cost baseline is non-isolated and shares AGND/controller ground.

### 0–10 V

The terminal is protected by a 12 V TVS to AGND and then divided by 100 kOhm
over 33.2 kOhm. The nominal 10 V level becomes 2.492 V. A 10 nF capacitor
filters the divider node. Low-leakage rail clamps protect the TLV9002 input.
The first TLV9002 channel is a unity-gain follower. Its output feeds PA0 through
1 kOhm with 100 nF at the ADC pin.

### 4–20 mA

The positive terminal passes through a 60 V, 50 mA-hold PTC before a precision
120 Ohm, 0.1% Kelvin-routed shunt to AGND. A 5 V TVS is placed across the shunt
side of the PTC. The nominal range is 0.48–2.40 V. The second TLV9002 follower
feeds PA1 through 1 kOhm with 100 nF at the ADC pin.

The PTC resistance adds loop burden but not shunt conversion error. Final
accuracy uses the existing versioned gain/offset calibration. Miswire,
settling, op-amp stability, source impedance, leakage and temperature remain
HIL/characterization gates.

## PWM Outputs

One SN74LVC244A at +3V3 buffers all eight timer channels. Both active-low output
enables are tied low, so output safety comes from 100 kOhm pull-downs on every
buffer input and from the firmware's immediate CCR-zero path. This avoids a
new enable GPIO dependency and remains safe while the MCU is high impedance.

Each buffer output has 33 Ohm series damping and goes to a keyed 2x5 header.
Pins are interleaved as eight PWM signals plus two grounds. These are 3.3 V
logic signals only. The buffer is not a field-output driver.

## CAN

ISO1042 uses +3V3/DGND on side 1 and `CAN_5V_ISO`/`CAN_GND` on side 2.
PB9 drives TXD and PB8 receives RXD. Local 100 nF plus 1 uF decoupling is
provided on both supply domains. The bus path is:

```text
ISO1042 CANH/CANL -> 51 uH common-mode choke -> CAN TVS -> connector
```

A selectable split termination uses 60.4 Ohm from CANH to midpoint and
60.4 Ohm from midpoint to CANL, with 4.7 nF from midpoint to CAN_GND. It is DNP
by default. Shield connects only to CHASSIS.

## RS-485

ISO1410 uses +3V3/DGND on side 1 and `RS485_5V_ISO`/`RS485_GND` on side 2.
PC10 drives D, PC11 receives R, and PC12 drives DE and active-low RE together:
Low selects receive/driver-off; High selects transmit/receiver-off. A 100 kOhm
pull-down keeps receive mode through reset.

A and B pass through 10 Ohm series resistors, an asymmetric SM712-class TVS,
and then the connector. A selectable 120 Ohm termination is DNP by default.
External failsafe bias is omitted because ISO1410 provides idle/open/short
failsafe operation. Connector A/B polarity must be verified with a second node
during HIL; labels follow the ISO1410 datasheet, not legacy vendor reversal.

## USB Diagnostic Bridge

CP2102N is self-powered from +3V3. Its TXD connects to PA3/USART2_RX and its
RXD connects to PA2/USART2_TX. USB-C is USB 2.0 device-only: A6/B6 are joined
as D+, A7/B7 are joined as D-, and CC1/CC2 each use 5.1 kOhm pull-downs.
VBUS is sense-only through the CP2102N divider and never powers +3V3.

Production provisioning must program the CP2102N descriptor as self-powered.
The USB shield joins CHASSIS. D+/D- use a USBLC6-2SC6 placed at the connector.

## Storage

FM25V02A-GTR and W25Q128JVSIM share SPI2 clock/MISO/MOSI. PA4 and PC4 are
independent active-low chip selects with 10 kOhm pull-ups. Each device has
100 nF decoupling. WP and HOLD/RESET pins have 10 kOhm pull-ups. The two SOIC-8
packages require distinct footprints because their body widths differ.

The F-RAM driver accepts only the exact FM25V02A and legacy CY15B256Q identity
sequences already covered by host tests; unknown IDs fail closed.

## MCU Power, Reset and Clock

- Every LQFP100 VDD pin receives +3V3 and one local 100 nF capacitor; one
  4.7 uF bulk capacitor serves the MCU cluster.
- VSS pins connect to DGND.
- +3V3 passes through a ferrite bead to `+3V3_A`; VDDA connects to +3V3_A,
  VSSA to AGND, and VREF+ to +3V3_A. VDDA and VREF+ each have 100 nF plus
  1 uF local decoupling.
- VCAP1 and VCAP2 each connect only to a 2.2 uF low-ESR ceramic to DGND.
- VBAT is tied to +3V3 through an assembly link; optional battery population
  requires a later review.
- NRST uses 10 kOhm pull-up, 100 nF to DGND, reset button and SWD header.
- BOOT0 uses 100 kOhm pull-down and a service jumper/button to +3V3.
- HSE and LSE footprints are DNP. The current HSI/LSI clock tree remains.
- LQFP100 has no external VDDUSB pin; the device internally connects VDDUSB
  to VDD. PA11, PA12, PB14 and PB15 therefore require the 3.3 V VDD domain.

## Initialization and Main-Loop Order

No application sequencing changes are required. The board must support the
existing order:

```text
HAL/CubeMX safe GPIO levels
-> storage identity and persistence initialization
-> safety/fault/state/output/PWM initialization
-> communication services and dispatcher
-> cooperative Process() calls
```

The custom CubeMX generation must set nENBL disabled, IN1/IN2 low, RS-485 DE
low, both storage CS pins high and every timer compare zero before application
initialization.

## Concurrency and ISR Considerations

Hardware choices do not change ownership rules. CanDispatcher remains the only
`CanService_TryReceive()` caller. ISRs latch minimal flags or HAL state; no
console printing, storage transaction, protocol processing or blocking waits
are added. Output and PWM shutdown APIs remain synchronous and immediate.

## Diagnostics

- Existing UART commands provide storage identity, output/PWM snapshot, raw
  CAN loopback and protocol diagnostics without automatically entering RUNNING.
- External CAN, RS-485, digital input, output load, analog calibration and
  isolated-supply diagnostics remain HIL-required.
- Diagnostic test totals are obtained from their snapshots; no fixed test
  count is permitted.

## Resource Limits

- No heap and no RTOS.
- One LQFP100 MCU, one shared SPI bus, two isolated DC/DC modules.
- Eight PWM channels in two fixed-frequency banks.
- Two populated low-side output channels, four digital inputs, two analog
  inputs, one CAN and one RS-485 port.
- The controller-electronics procurement estimate must remain within CAD
  150–200 under the accounting basis in `docs/bom.md`.

## Rejected Alternatives

- **Out-of-stock RET6 for the custom PCB:** preserves the NUCLEO package but
  creates procurement risk and less routing margin.
- **Native STM32 USB:** conflicts with PA11 TIM1_CH4 and is unnecessary with
  the existing USART2 console.
- **5 V PWM buffer:** requires another non-isolated rail and implies a drive
  capability not required by the product. Buffered 3.3 V logic is clearer.
- **One isolated power module shared by CAN and RS-485:** couples two field
  buses and defeats their independent ground domains.
- **Unregulated R1SX isolated power:** an available reference board proves a
  useful prototype combination, but its load-regulation envelope does not
  freeze a 5.5 V maximum across this controller's complete load range.
- **Non-isolated CAN/RS-485 to reduce cost:** rejected because it changes the
  frozen field-ground architecture.
- **FreeRTOS:** the current deterministic cooperative design fits the measured
  memory/timing budget and does not benefit from added scheduler complexity.

## Authoritative References

- [STM32F446xC/E datasheet](https://www.st.com/resource/en/datasheet/stm32f446ze.pdf)
- [STM32F446 reference manual](https://www.st.com/resource/en/reference_manual/dm00135183.pdf)
- [TI ISO1211/ISO1212](https://www.ti.com/lit/ds/symlink/iso1211.pdf)
- [TI DRV8803](https://www.ti.com/lit/ds/symlink/drv8803.pdf)
- [TI ISO1042](https://www.ti.com/lit/ds/symlink/iso1042.pdf)
- [TI ISO1410](https://www.ti.com/lit/ds/symlink/iso1410.pdf)
- [TI LMR36510](https://www.ti.com/lit/ds/symlink/lmr36510.pdf)
- [TI TLV767](https://www.ti.com/lit/ds/symlink/tlv767.pdf)
- [RECOM RxxC1TFxxS](https://recom-power.com/pdf/Econoline/RxxC1TFxxS.pdf)
- [Silicon Labs CP2102N](https://www.silabs.com/documents/public/data-sheets/cp2102n-datasheet.pdf)
