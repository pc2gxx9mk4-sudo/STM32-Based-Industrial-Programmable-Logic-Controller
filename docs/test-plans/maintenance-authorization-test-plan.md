# Physical Maintenance Authorization Test Plan

## Test Matrix

| Test ID | Requirement | Precondition | Stimulus | Expected Result | Execution Type | Safety Notes |
|---|---|---|---|---|---|---|
| MAU-T001 | 001–002 | Input unavailable | Initialize/process arbitrary samples | DISABLED; auth/inhibit false; zero safe-stop | Host unit | Current profile |
| MAU-T002 | 003–005 | Available, locked, healthy STANDBY | Assert for 49/50 ms | Inhibit immediate; debounce only at 50 ms | Host unit | Callback mocked |
| MAU-T003 | 004,016 | RUNNING with nonzero fake outputs | Assert one raw sample | Safe callback same call; no authorization | Host unit | No real output |
| MAU-T004 | 004,020 | RUNNING, safe callback fails | Assert | WAIT_RELEASE; inhibit true; auth false | Host unit | Fail closed |
| MAU-T005 | 006–007 | Debounced request | Qualify 1,999/2,000 ms | Authorization only at exact boundary | Host unit | Pure observations |
| MAU-T006 | 006–007 | Qualification active | Fail each of seven health inputs | Timer resets; no early authorization | Host unit | Table-driven |
| MAU-T007 | 008 | Authorized, no session | Release input | Auth/inhibit stay latched until timeout/session | Host unit | No write performed |
| MAU-T008 | 008–011 | Authorized | 299,999/300,000 ms | Timeout at boundary; WAIT_RELEASE | Host unit | Tick mocked |
| MAU-T009 | 009 | Authorized | Inject each unsafe observation | Immediate revoke; inhibit stays true | Host unit | Table-driven |
| MAU-T010 | 010–011 | Authorized | Observe session inactive/active/inactive | Only post-active inactive revokes | Host unit | Coordinator mocked |
| MAU-T011 | 011 | Revoked with held input | Continue healthy past all intervals | No re-arm until release then new full cycle | Host unit | No output |
| MAU-T012 | 009 | Authorized | Explicit revoke | False authorization; WAIT_RELEASE | Host unit | Public API |
| MAU-T013 | 018 | Timers start near `UINT32_MAX` | Cross wrap at every boundary | Exact wrap-safe behavior | Host unit | No real time wait |
| MAU-T014 | 015,019 | Low counter maximum | Repeat every request/path | Counters saturate | Host unit | Separate target |
| MAU-T015 | 012 | Coordinator fake | Query target policy before/after authorization | Exact manager boolean used | Host integration | No storage |
| MAU-T016 | 013 | CAN RUN owner valid | Inhibit false/true | Existing result / INVALID_STATE; no transition while inhibited | Host integration | Mock state/PWM |
| MAU-T017 | 013 | UART diagnostic RUN | Inhibit false/true | Existing transition / explicit rejection | Host integration/review | No target RUN |
| MAU-T018 | 014,017 | Full source | Search/call-order review | No fault clear, lease mutation, storage write, output-on, blocking/ISR logic | Review | Safety gate |
| MAU-T019 | all software | Feature complete | `git diff --check`, clean builds, full CTest | PASS | Build/host | No target command |
| MAU-T020 | 002,015 | Unique NUCLEO direct profile | Flash/reset, UART `e,p,v,o` | unavailable; auth/inhibit false; outputs zero | Target/manual | Read-only commands |
| MAU-T021 | 021 | Custom CubeMX profile and reviewed button | Press/release/bounce/time | Exact physical timing and safe stop | HIL REQUIRED | Outputs disconnected |
| MAU-T022 | 008–010 | External CAN + fitted memories | Authorize and transfer max bundle | Completes or expires safely; session-end revoke | HIL REQUIRED | Maintenance fixture |

## Execution Rules

- Host tests may emulate RUNNING and nonzero outputs only through callbacks.
- Target testing on the current NUCLEO shall not remap PC13, enter RUNNING,
  clear faults, authorize updates, or set nonzero outputs.
- No GPIO/CubeMX file is modified in this feature.
- MAU-T021–T022 remain HIL REQUIRED until the custom profile and hardware exist.

## Execution Status — 2026-07-18

Evidence: `docs/test-results/maintenance-authorization-2026-07-18.md`.

| Test IDs | Status | Evidence |
|---|---|---|
| MAU-T001–T014 | PASS | `maintenance_authorization_host_test`; exact boundaries, seven health gates, safe-stop failure, session lifecycle, wraparound, and saturated counters. |
| MAU-T015 | PASS | Manager unit coverage plus coordinator authorization-callback regression and source integration review. |
| MAU-T016 | PASS | `can_protocol_host_test` rejects protected RUN with `INVALID_STATE` while inhibited and accepts after inhibition clears. |
| MAU-T017 | PASS (review) | UART RUN handler checks the same manager query before submitting the state event. No target RUN was requested. |
| MAU-T018 | PASS (review) | Main-loop call order and repository search confirm pre-command processing, no GPIO access, and no forbidden action in the module. `CanDispatcher` remains the only application receive owner. |
| MAU-T019 | PASS | `git diff --check`; clean 39/39 CTest; direct, relocated, and bootloader clean builds; three ELF layout gates. |
| MAU-T020 | PASS | Unique NUCLEO-F446RE flashed with direct image; read-only UART `e`, `p`, `v`, and `o` evidence captured. |
| MAU-T021 | HIL REQUIRED | Custom-PCB CubeMX PC13 input and reviewed button circuit do not exist. |
| MAU-T022 | HIL REQUIRED | External CAN transceiver, FRAM, NOR, trusted key, and maintenance fixture are not fitted. |
