"""Stop-and-wait client state-machine tests."""

from __future__ import annotations

import unittest

from industrial_can_update.client import (
    ClientConfiguration,
    ResponseError,
    ResponseTimeout,
    TargetRejected,
    UpdateClient,
    UpdateError,
)
from industrial_can_update.protocol import (
    CONTROL_REQUEST_BASE_ID,
    DATA_REQUEST_BASE_ID,
    DESCRIPTOR_LENGTH,
    CanFrame,
    Opcode,
    Result,
    State,
    build_data_request,
    decode_u24,
)

from .helpers import FakeClock, FakeTargetAdapter, make_bundle


def configuration(**overrides: object) -> ClientConfiguration:
    values: dict[str, object] = {
        "node_id": 1,
        "client_id": 9,
        "response_timeout": 0.05,
        "max_retries": 2,
        "poll_interval": 0.05,
        "overall_deadline": 10.0,
        "keepalive_interval": 0.10,
    }
    values.update(overrides)
    return ClientConfiguration(**values)  # type: ignore[arg-type]


class ClientTests(unittest.TestCase):
    def make_client(
        self,
        adapter: FakeTargetAdapter,
        clock: FakeClock,
        **overrides: object,
    ) -> UpdateClient:
        return UpdateClient(
            adapter,
            configuration(**overrides),
            monotonic=clock.monotonic,
            sleep=clock.sleep,
        )

    def test_complete_transfer_has_exact_order_and_safe_opcodes(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        bundle = make_bundle(300)
        report = self.make_client(adapter, clock).transfer(bundle, 1)

        self.assertEqual(report.accepted_bytes, 300)
        self.assertEqual(report.image_blocks, 75)
        self.assertEqual(report.final_state, State.COMPLETE)
        self.assertTrue(report.structurally_committed)
        self.assertFalse(report.signature_verified)
        self.assertEqual(adapter.image, bundle.image)
        self.assertEqual(adapter.descriptor, bundle.descriptor.raw)

        control_opcodes = [
            frame.data[2]
            for frame in adapter.sent
            if frame.arbitration_id == CONTROL_REQUEST_BASE_ID + 1
        ]
        self.assertEqual(control_opcodes[0], Opcode.BEGIN_DESCRIPTOR)
        self.assertIn(Opcode.OPEN, control_opcodes)
        self.assertIn(Opcode.FINALIZE, control_opcodes)
        self.assertEqual(control_opcodes[-1], Opcode.GET_STATUS)
        allowed = {
            Opcode.BEGIN_DESCRIPTOR,
            Opcode.OPEN,
            Opcode.KEEPALIVE,
            Opcode.FINALIZE,
            Opcode.ABORT,
            Opcode.GET_STATUS,
        }
        self.assertTrue(set(control_opcodes).issubset(allowed))

    def test_final_partial_blocks_are_zero_padded(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        bundle = make_bundle(259)
        self.make_client(adapter, clock).transfer(bundle, 0)

        descriptor_frames = [
            frame
            for frame in adapter.sent
            if frame.arbitration_id == DATA_REQUEST_BASE_ID + 1 and frame.data[0] == 0
        ]
        image_frames = [
            frame
            for frame in adapter.sent
            if frame.arbitration_id == DATA_REQUEST_BASE_ID + 1 and frame.data[0] != 0
        ]
        self.assertEqual(len(descriptor_frames), 29)
        self.assertEqual(descriptor_frames[-1].data[4:6], bundle.descriptor.raw[-2:])
        self.assertEqual(descriptor_frames[-1].data[6:8], b"\x00\x00")
        self.assertEqual(image_frames[-1].data[4:7], bundle.image[-3:])
        self.assertEqual(image_frames[-1].data[7], 0)
        self.assertEqual(decode_u24(image_frames[-1].data[1:4]), 64)

    def test_timeout_retransmits_identical_frame_without_duplicate_execution(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.drop_response_count = 1
        report = self.make_client(adapter, clock).transfer(make_bundle(4), 0)
        self.assertEqual(adapter.sent[0], adapter.sent[1])
        self.assertEqual(report.retries, 1)
        self.assertEqual(adapter.next_descriptor_block, 29)

    def test_retry_exhaustion_is_bounded(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.drop_response_count = 100
        with self.assertRaises(ResponseTimeout):
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)
        self.assertEqual(len(adapter.sent), 3)
        self.assertAlmostEqual(clock.value, 0.15)

    def test_unrelated_and_stale_responses_are_ignored(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.responses.extend(
            [
                CanFrame(0x123, bytes(8)),
                CanFrame(
                    adapter.response_id,
                    bytes((0x10, 99, Opcode.GET_STATUS, 0, 0, State.IDLE, 0, 0)),
                ),
            ]
        )
        report = self.make_client(adapter, clock).transfer(make_bundle(4), 0)
        self.assertEqual(report.final_state, State.COMPLETE)

    def test_malformed_expected_response_fails_closed(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.malformed_next_response = True
        with self.assertRaises(ResponseError):
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)

    def test_unknown_result_and_non_data_response_fail_closed(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.unknown_result_next_response = True
        with self.assertRaises(ResponseError):
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)

        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.responses.append(
            CanFrame(
                adapter.response_id,
                bytes((0x10, 0, Opcode.BEGIN_DESCRIPTOR, 0, 0, State.IDLE, 0, 0)),
                is_extended_id=True,
            )
        )
        with self.assertRaises(ResponseError):
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)

    def test_wrong_next_ack_fails_closed(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.wrong_next_ack = True
        with self.assertRaises(ResponseError):
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)

    def test_busy_polling_sends_keepalive_and_resumes(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.busy_polls = 5
        report = self.make_client(adapter, clock).transfer(make_bundle(260), 0)
        self.assertEqual(report.final_state, State.COMPLETE)
        self.assertGreater(adapter.keepalive_count, 0)

    def test_data_busy_flow_control_polls_and_retries_same_block(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.busy_image_block_once = 0
        report = self.make_client(adapter, clock).transfer(make_bundle(4), 0)
        image_frames = [
            frame
            for frame in adapter.sent
            if frame.arbitration_id == DATA_REQUEST_BASE_ID + 1 and frame.data[0] != 0
        ]
        self.assertEqual(len(image_frames), 2)
        self.assertEqual(image_frames[0], image_frames[1])
        self.assertEqual(report.accepted_bytes, 4)

    def test_never_ready_hits_deadline_and_attempts_abort(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.never_ready = True
        with self.assertRaisesRegex(UpdateError, "deadline"):
            self.make_client(
                adapter,
                clock,
                overall_deadline=1.0,
                poll_interval=0.20,
                keepalive_interval=0.20,
            ).transfer(make_bundle(4), 0)
        self.assertEqual(adapter.abort_count, 1)
        self.assertLessEqual(clock.value, 1.1)

    def test_target_storage_failure_is_not_bypassed_and_aborts(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.reject_image_block = 0
        with self.assertRaises(TargetRejected) as context:
            self.make_client(adapter, clock).transfer(make_bundle(4), 0)
        self.assertEqual(context.exception.result, Result.STORAGE_FAILURE)
        self.assertEqual(adapter.abort_count, 1)

    def test_terminal_control_results_are_not_bypassed(self) -> None:
        for result in (
            Result.UNAUTHORIZED,
            Result.NOT_READY,
            Result.INVALID_SESSION,
            Result.STORAGE_FAILURE,
            Result.INTERNAL_ERROR,
        ):
            with self.subTest(result=result):
                clock = FakeClock()
                adapter = FakeTargetAdapter(clock)
                adapter.forced_control_results[int(Opcode.BEGIN_DESCRIPTOR)] = result
                with self.assertRaises(TargetRejected) as context:
                    self.make_client(adapter, clock).transfer(make_bundle(4), 0)
                self.assertEqual(context.exception.result, result)
                self.assertEqual(adapter.abort_count, 0)

    def test_keyboard_interrupt_after_open_attempts_one_abort(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)

        def interrupt_on_image(event: object) -> None:
            if getattr(event, "phase") == "image":
                raise KeyboardInterrupt

        client = UpdateClient(
            adapter,
            configuration(),
            interrupt_on_image,
            monotonic=clock.monotonic,
            sleep=clock.sleep,
        )
        with self.assertRaises(KeyboardInterrupt):
            client.transfer(make_bundle(4), 0)
        self.assertEqual(adapter.abort_count, 1)

    def test_sequence_wraps_without_changing_data_index(self) -> None:
        clock = FakeClock()
        adapter = FakeTargetAdapter(clock)
        adapter.busy_polls = 300
        report = self.make_client(
            adapter,
            clock,
            poll_interval=0.001,
            keepalive_interval=0.10,
        ).transfer(make_bundle(4), 0)
        sequences = [
            frame.data[1]
            for frame in adapter.sent
            if frame.arbitration_id == CONTROL_REQUEST_BASE_ID + 1
        ]
        self.assertGreater(len(sequences), 256)
        self.assertIn(0, sequences[256:])
        self.assertEqual(report.image_blocks, 1)

    def test_u24_maximum_and_configuration_boundaries(self) -> None:
        frame = build_data_request(1, 1, 0xFF_FFFF, b"x")
        self.assertEqual(frame.data[1:4], b"\xFF\xFF\xFF")
        with self.assertRaises(ValueError):
            build_data_request(1, 1, 0x100_0000, b"x")
        for values in (
            {"node_id": 0},
            {"client_id": 0},
            {"response_timeout": 0.0},
            {"max_retries": 21},
            {"response_timeout": 1.0, "max_retries": 4},
            {"poll_interval": 0.0},
            {"overall_deadline": 0.5},
            {"keepalive_interval": 5.0},
        ):
            with self.subTest(values=values):
                with self.assertRaises(ValueError):
                    configuration(**values)


if __name__ == "__main__":
    unittest.main()
