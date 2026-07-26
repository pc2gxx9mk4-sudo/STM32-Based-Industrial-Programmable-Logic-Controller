# F-RAM Procurement Compatibility Verification — 2026-07-18

## Environment

| Item | Value |
|---|---|
| Date/time | 2026-07-18 06:08 EDT |
| Branch | `feature/factory-provisioning` |
| Base commit | `39bbb4c` plus the documented working-tree implementation |
| Board | NUCLEO-F446RE, STM32F446RET6, ST-Link serial `0670FF575380535067143052` |
| UART | `/dev/cu.usbmodem1403`, 115200 8N1 |
| F-RAM on board | Not fitted |
| Toolchain | Arm GNU Toolchain 15.2.Rel1, CMake 4.4.0, Ninja 1.13.2 |

The branch also contains the completed factory-provisioning implementation.
`AGENTS.md` is an untracked user-supplied instruction file and was neither
modified nor included in the implementation scope.

## Commands

```text
cmake --build firmware/Industrial_Controller/build-host --clean-first
ctest --test-dir firmware/Industrial_Controller/build-host --output-on-failure

cmake --build firmware/Industrial_Controller/build-factory-default-direct --clean-first
cmake --build firmware/Industrial_Controller/build-factory-default-relocated --clean-first
cmake --build firmware/Industrial_Controller/build-factory-default-boot --clean-first
cmake --build firmware/Industrial_Controller/build-factory-provisioned-relocated --clean-first
cmake --build firmware/Industrial_Controller/build-factory-provisioned-boot --clean-first

python3 tools/firmware/check_elf_layout.py <elf> \
  --flash-origin <origin> --flash-length <length> \
  --vector-origin <origin>

openocd -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "program build-factory-default-direct/Industrial_Controller.elf verify reset exit"

picocom --baud 115200 /dev/cu.usbmodem1403
e
v
o
k
g
```

## Host Results

The complete host regression passed 42/42 tests. The focused driver executable
reported:

```text
PASS fram_device_host_test assertions=1257
```

Coverage accepted both complete approved RDIDs, identified the correct model,
rejected every single-byte mutation of both identities before RDSR or any
write-capable opcode, checked all model strings, exercised read/write on the
new procurement model, and retained existing status, cleanup, bounds, and
counter-saturation cases.

## ARM Build and Layout Results

| Profile | Flash span | RAM | Layout result |
|---|---:|---:|---|
| Default direct Debug | 189,336 B | 14,040 B | PASS, `0x08000000–0x0807FFFF` |
| Default relocated Release | 97,624 B | 14,040 B | PASS, `0x08010000–0x0807FFFF` |
| Default bootloader Release | 34,820 B | 8,824 B | PASS, `0x08000000–0x0800FFFF` |
| Provisioned relocated Release | 97,664 B | 14,040 B | PASS, `0x08010000–0x0807FFFF` |
| Provisioned bootloader Release | 34,852 B | 8,824 B | PASS, `0x08000000–0x0800FFFF` |

All five builds were clean rebuilds and warning-free. Every exact ELF partition
gate passed. `git diff --check` also passed. Production source search confirmed
that `CanDispatcher` remains the only `CanService_TryReceive()` caller.

## Target Result

OpenOCD identified device ID `0x10006421`, 512 KiB Flash, programmed the direct
image, verified it, and reset the target successfully. The read-only storage
diagnostic reported:

```text
STORAGE_SPI: ready=YES active=NONE transaction=IDLE begin=2 complete=2 transfers=4 bytes=14 invalid=0 nested=0 hal_fail=0 aborted=0
FRAM: initialized=YES ready=NO model=UNKNOWN id=00-00-00-00-00-00-00-00-00 status=0x00 reads=0 writes=0 identity_fail=1 status_fail=0 bounds_fail=0 transport_fail=0 write_enable_fail=0
PERSISTENT_CONFIG: ready=NO slot_a=INVALID slot_b=INVALID active=NONE generation=0 schema=0 length=0 loads=0/1 stores=0/0 recovery=0 format_fail=0 crc_fail=0 io_fail=0 verify_fail=0
```

This is the expected absent-device result. The snapshot reported the model as
`UNKNOWN`, recorded one identity failure, issued no F-RAM write, and left all
persistence consumers unavailable.

The output checks remained safe:

```text
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CCR=[0,0,0,0]
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
OUTPUT_ENABLE: odr=0 software=0
```

Raw CAN internal loopback passed in 2 ms. The full CAN protocol diagnostic
reported `PRECONDITION FAILED` because the unpowered PA0 analog input caused a
real active fault; the diagnostic did not clear it or enter RUNNING.

## Verdict and Remaining Work

Software result: **PASS**.

The stocked `FM25V02A-G` is now an exact supported model while the earlier
`CY15B256Q-SXE` remains supported. All unknown identities still fail closed.

Physical RDID, scratch read/write, supply-ramp, retention, interrupted-write,
temperature, and routed-board signal-integrity tests remain **HIL REQUIRED**.
No physical compatibility claim is made from the fake bus or absent-device
target result.
