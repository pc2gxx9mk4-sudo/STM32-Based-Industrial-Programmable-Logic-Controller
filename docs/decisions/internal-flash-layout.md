# Decision: STM32F446RE Boot and Application Layout

## Decision

Production images use the physical sector boundary after sector 3:

| Image | Address | Sectors | Capacity |
|---|---:|---|---:|
| Immutable bootloader | `0x08000000–0x0800FFFF` | 0–3 | 64 KiB |
| Relocated application | `0x08010000–0x0807FFFF` | 4–7 | 448 KiB |

The existing NUCLEO development artifact remains a separate direct profile at
`0x08000000–0x0807FFFF`. It is never packaged together with the production
bootloader and exists so the single board without external memories remains
directly flashable and diagnosable.

## Basis

RM0390 defines sectors 0–3 as 16 KiB, sector 4 as 64 KiB, and sectors 5–7 as
128 KiB. Starting the application at `0x08010000` aligns both bootloader and
application ownership to erase boundaries. Application VTOR alignment is also
valid for Cortex-M4.

## Rejected Alternatives

- Internal A/B was rejected because the remaining sector geometry produces
  small/asymmetric application slots and conflicts with the present 173 KiB+
  application growth path.
- A bootloader ending inside sector 4 was rejected because application update
  erasure could destroy boot code.
- Updating the application in place without a verified external recovery copy
  was rejected because power loss could leave no executable image.
- Automatically flashing the production bootloader onto the current board was
  rejected because its required F-RAM, NOR, and public key are absent.

## Approval Gates

- bootloader links below 64 KiB;
- application links below 448 KiB and vector table begins at `0x08010000`;
- target map/objdump checks are automated;
- sectors 0–3 are never present in erase/program APIs;
- option-byte write protection is reviewed only on production hardware.
