# Signed Image Verification — 2026-07-18

## Test Context

| Item | Value |
|---|---|
| Date/time | 2026-07-18 02:51:20 EDT |
| Branch | `feature/signed-image-verification` |
| Tested commit | `8a1e79c3911a07cf6bea0c370bde24db359a6b10` plus this result document |
| Parent integration | `integration/io-platform` at `bf93a2726d405921f03f9b2cb4ca52c3fb07fed6` |
| Host | macOS; Python 3.13.7; OpenSSL 3.6.2 |
| Target compiler | Arm GNU Toolchain 15.2.Rel1 |
| Build system | CMake 4.4.0; Ninja 1.13.2 |
| Board | NUCLEO-F446RE; ST-Link `0670FF575380535067143052` |
| MCU evidence | STM32F446 device ID `0x10006421`; 512 KiB Flash |
| External memories | Not fitted |
| Target trust store | Deliberately empty; fail-closed development default |

## Commands

Full warning-as-error host regression:

```bash
cmake --build firmware/Industrial_Controller/build-host --clean-first
ctest --test-dir firmware/Industrial_Controller/build-host --output-on-failure
```

Clean target build and artifact checks:

```bash
cd firmware/Industrial_Controller
cmake --build build --clean-first
arm-none-eabi-size build/Industrial_Controller.elf
shasum -a 256 build/Industrial_Controller.elf
git diff --check
```

Unique-target flash and verify:

```bash
openocd \
  -f interface/stlink.cfg \
  -c "adapter serial 0670FF575380535067143052" \
  -f target/stm32f4x.cfg \
  -c "init; mdw 0xE0042000 1; program build/Industrial_Controller.elf verify reset exit"
```

Read-only UART inspection:

```bash
picocom --baud 115200 /dev/cu.usbmodem1403
# sent separately: e, p, v, o
```

No RUN, fault-clear, PWM-set, storage-write, or update command was sent.

## Actual Output

Host regression:

```text
100% tests passed, 0 tests failed out of 29
Total Test time (real) = 5.27 sec

SHA-256 host tests: PASS assertions=1001018
Staged image storage host tests: PASS assertions=1940
Signed image verifier host tests: PASS assertions=2181
Python suite: Ran 30 tests; OK
```

The focused cases covered NIST SHA-256 vectors including one million `a`
bytes, RFC 8032 Ed25519 vectors, a separately generated OpenSSL-to-Monocypher
vector, trust-store validation, signature-before-media ordering, bounded
256-byte reads, a 520,192-byte maximum scan, digest/media/storage failures,
read-lease exclusion, cancellation, restart, counters, encrypted-key signing,
atomic output, and signer refusal paths. The ephemeral private keys used by
the CLI tests were removed by their temporary-directory harness; no private
key is committed.

Target build:

```text
Memory region         Used Size  Region Size  %age Used
             RAM:       11256 B       128 KB      8.59%
           FLASH:      168544 B       512 KB     32.15%

text=168432 data=100 bss=11152 dec=179684
ELF SHA-256:
5465fe91e7fbd7390c52726631c15250034e880f74f64949c9bc08cbf1236585
```

OpenOCD:

```text
Info : STLINK V2J47M34 (API v2) VID:PID 0483:374B
Info : Target voltage: 3.233355
Info : [stm32f4x.cpu] Cortex-M4 r0p1 processor detected
Info : device id = 0x10006421
Info : flash size = 512 KiB
** Programming Finished **
** Verify Started **
** Verified OK **
** Resetting Target **
```

Relevant UART fields:

```text
IMAGE_VERIFY: initialized=YES ready=NO state=IDLE result=NO_TRUSTED_KEY keys=0 slot=NONE generation=0 version=0 target=0x00000001 algorithm=0 key=0 signature=NO content=NO progress=0/0 reads=0/0 bytes=0 authentic=0 signature_fail=0 crc_fail=0 sha_fail=0 media_fail=0 storage_change=0 lease=NONE
STAGED_IMAGE: initialized=YES ready=NO conflict=0 phase=IDLE result=NOT_READY target=NONE newest=NONE generation=0/1 progress=0/0 erase=0x000000..0x000000 valid=0 empty=0 uncommitted=0 format=0 semantic=0 metadata_crc=0 media_fail=0
SPI_NOR: initialized=YES ready=NO id=00-00-00 status1=0x00 status2=0x00 operation=NONE phase=IDLE result=NONE address=0x000000 length=0 requests=0/0 commands=0/0/0 success=0/0 timeout=0 verify_fail=0 transport_fail=0
STATE: FAULT
PWM: ready=YES selected=0 channels=4 requested=[0,0,0,0]% applied=[0,0,0,0]%
TIM8: CNT=4012 ARR=4199 CCR=[0,0,0,0] CEN=1 CCE=[1,1,1,1] MOE=1
DIGITAL_OUTPUTS: ready=YES count=1 enabled=0 requested_mask=0x00 applied_mask=0x00
DIGITAL_OUTPUT_FAULT: supported=NO valid=0 active=0 safe_offs=2 reason=CRITICAL_FAULT
```

The target retained its real analog-measurement fault. The test did not clear
or bypass it. Requested/applied PWM, all timer compare registers, and the
digital-output applied mask remained zero.

## Result

| Area | Result |
|---|---|
| `git diff --check` | PASS |
| Vendored Monocypher 4.0.3 provenance and exact file hashes | PASS |
| SHA-256/Ed25519/canonical-message host tests | PASS |
| Host signer/bundle/client tests | PASS — 30 cases |
| Full host CTest regression | PASS — 29/29 executables |
| Clean ARM build | PASS — warning-free output observed |
| Unique board identification | PASS |
| Flash/verify/reset | PASS |
| UART fail-closed verifier inspection | PASS |
| Output safety during target inspection | PASS |
| Instrumented timing and stack high-water | HIL REQUIRED |
| Fitted-NOR signed/tampered/power-loss verification | HIL REQUIRED |

## Failure Analysis and Follow-up

The first OpenOCD attempt inside the restricted process environment returned
`open failed` before target access. A permitted read-only probe then uniquely
identified the known ST-Link and STM32F446, after which serial-filtered
program/verify/reset passed. This was a host USB-access issue, not a firmware
failure.

The current zero-key trust store is an intentional release gate, not a test
failure. Production public-key provisioning requires an approved release key
process. Boot eligibility is still false until anti-rollback, persistent boot
metadata, confirmation, rollback, and independent bootloader verification are
implemented. Physical NOR and instrumented crypto timing/stack tests remain
HIL REQUIRED.
