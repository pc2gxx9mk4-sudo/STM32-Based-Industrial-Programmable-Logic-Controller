"""Deterministic fixtures for CAN update host tests."""

from __future__ import annotations

import hashlib
import zlib

from industrial_can_update.bundle import UpdateBundle
from industrial_can_update.protocol import (
    DATA_REQUEST_BASE_ID,
    DESCRIPTOR_LENGTH,
    FRAME_LENGTH,
    PROTOCOL_VERSION,
    RESPONSE_BASE_ID,
    CanFrame,
    Opcode,
    Result,
    State,
    decode_u24,
)


def make_descriptor(image: bytes) -> bytes:
    descriptor = bytearray(DESCRIPTOR_LENGTH)
    descriptor[0] = 1
    descriptor[1] = 7
    descriptor[2:6] = (0x0001_0002).to_bytes(4, "little")
    descriptor[6:10] = (0x0000_0001).to_bytes(4, "little")
    descriptor[10:14] = len(image).to_bytes(4, "little")
    descriptor[14:18] = (zlib.crc32(image) & 0xFFFF_FFFF).to_bytes(4, "little")
    descriptor[18:50] = hashlib.sha256(image).digest()
    descriptor[50:114] = bytes(range(1, 65))
    return bytes(descriptor)


def make_bundle(length: int = 300) -> UpdateBundle:
    image = bytes((index * 29 + 7) & 0xFF for index in range(length))
    return UpdateBundle.create(make_descriptor(image), image)


class FakeClock:
    def __init__(self) -> None:
        self.value = 0.0

    def monotonic(self) -> float:
        return self.value

    def sleep(self, duration: float) -> None:
        self.value += duration


class FakeTargetAdapter:
    """Small protocol peer that models target stop-and-wait behavior."""

    def __init__(self, clock: FakeClock, node_id: int = 1) -> None:
        self.clock = clock
        self.node_id = node_id
        self.response_id = RESPONSE_BASE_ID + node_id
        self.data_request_id = DATA_REQUEST_BASE_ID + node_id
        self.sent: list[CanFrame] = []
        self.responses: list[CanFrame] = []
        self.state = State.IDLE
        self.token = 0
        self.descriptor = bytearray()
        self.image = bytearray()
        self.expected_image_length = 0
        self.next_descriptor_block = 0
        self.next_image_block = 0
        self.busy_polls = 1
        self.remaining_busy_polls = 0
        self.drop_response_count = 0
        self.keepalive_count = 0
        self.abort_count = 0
        self.shutdown_count = 0
        self.reject_image_block: int | None = None
        self.busy_image_block_once: int | None = None
        self.forced_control_results: dict[int, Result] = {}
        self.malformed_next_response = False
        self.unknown_result_next_response = False
        self.wrong_next_ack = False
        self.never_ready = False
        self._cached_request: CanFrame | None = None
        self._cached_response: CanFrame | None = None

    def send(self, frame: CanFrame) -> None:
        self.sent.append(frame)
        if self._cached_request == frame and self._cached_response is not None:
            response = self._cached_response
        else:
            response = self._handle(frame)
            self._cached_request = frame
            self._cached_response = response
        if self.malformed_next_response:
            self.malformed_next_response = False
            response = CanFrame(self.response_id, response.data[:7])
        if self.unknown_result_next_response:
            self.unknown_result_next_response = False
            data = bytearray(response.data)
            data[3] = 0xFE
            response = CanFrame(self.response_id, bytes(data))
        if self.drop_response_count > 0:
            self.drop_response_count -= 1
        else:
            self.responses.append(response)

    def receive(self, timeout: float) -> CanFrame | None:
        if self.responses:
            return self.responses.pop(0)
        self.clock.sleep(timeout)
        return None

    def shutdown(self) -> None:
        self.shutdown_count += 1

    def _handle(self, frame: CanFrame) -> CanFrame:
        if frame.arbitration_id == self.data_request_id:
            return self._handle_data(frame)
        return self._handle_control(frame)

    def _control_response(
        self,
        sequence: int,
        opcode: int,
        result: Result = Result.OK,
    ) -> CanFrame:
        token = self.token if self.state not in (State.IDLE, State.COMPLETE) else 0
        detail = self.next_descriptor_block if self.token == 0 else len(self.image) // 256
        return CanFrame(
            self.response_id,
            bytes(
                (
                    PROTOCOL_VERSION,
                    sequence,
                    opcode,
                    int(result),
                    token,
                    int(self.state),
                    detail & 0xFF,
                    (detail >> 8) & 0xFF,
                )
            ),
        )

    def _handle_control(self, frame: CanFrame) -> CanFrame:
        if len(frame.data) != FRAME_LENGTH:
            raise AssertionError("client emitted invalid control DLC")
        sequence = frame.data[1]
        opcode = frame.data[2]
        if opcode in self.forced_control_results:
            return self._control_response(
                sequence,
                opcode,
                self.forced_control_results[opcode],
            )
        if opcode == Opcode.BEGIN_DESCRIPTOR:
            self.state = State.RECEIVING_DESCRIPTOR
            self.token = 0
            self.descriptor.clear()
            self.image.clear()
            self.next_descriptor_block = 0
            self.next_image_block = 0
        elif opcode == Opcode.OPEN:
            if len(self.descriptor) != DESCRIPTOR_LENGTH:
                return self._control_response(sequence, opcode, Result.NOT_READY)
            self.expected_image_length = int.from_bytes(self.descriptor[10:14], "little")
            self.token = 0x5A
            self.state = State.PREPARING
            self.remaining_busy_polls = self.busy_polls
        elif opcode == Opcode.KEEPALIVE:
            self.keepalive_count += 1
        elif opcode == Opcode.GET_STATUS:
            self._advance_media()
        elif opcode == Opcode.FINALIZE:
            if self.state != State.READY_TO_FINALIZE:
                return self._control_response(sequence, opcode, Result.BUSY)
            self.state = State.FINALIZING
            self.remaining_busy_polls = self.busy_polls
        elif opcode == Opcode.ABORT:
            self.abort_count += 1
            self.state = State.ABORTING
        else:
            return self._control_response(sequence, opcode, Result.UNSUPPORTED_OPCODE)
        return self._control_response(sequence, opcode)

    def _advance_media(self) -> None:
        if self.never_ready and self.state in (
            State.PREPARING,
            State.WRITING,
            State.FINALIZING,
        ):
            return
        if self.remaining_busy_polls > 0:
            self.remaining_busy_polls -= 1
            return
        if self.state == State.PREPARING:
            self.state = State.READY_FOR_IMAGE
        elif self.state == State.WRITING:
            if len(self.image) == self.expected_image_length:
                self.state = State.READY_TO_FINALIZE
            else:
                self.state = State.RECEIVING_IMAGE
        elif self.state == State.FINALIZING:
            self.state = State.COMPLETE
            self.token = 0
        elif self.state == State.ABORTING:
            self.state = State.IDLE
            self.token = 0

    def _handle_data(self, frame: CanFrame) -> CanFrame:
        if len(frame.data) != FRAME_LENGTH:
            raise AssertionError("client emitted invalid data DLC")
        token = frame.data[0]
        block_index = decode_u24(frame.data[1:4])
        result = Result.OK
        if token == 0:
            if block_index != self.next_descriptor_block:
                result = Result.OUT_OF_ORDER
            else:
                valid = min(4, DESCRIPTOR_LENGTH - len(self.descriptor))
                self.descriptor.extend(frame.data[4 : 4 + valid])
                self.next_descriptor_block += 1
                if len(self.descriptor) == DESCRIPTOR_LENGTH:
                    self.state = State.DESCRIPTOR_READY
            next_block = self.next_descriptor_block
        else:
            if self.busy_image_block_once == block_index:
                self.busy_image_block_once = None
                result = Result.BUSY
            elif self.reject_image_block == block_index:
                result = Result.STORAGE_FAILURE
            elif token != self.token:
                result = Result.INVALID_SESSION
            elif block_index != self.next_image_block:
                result = Result.OUT_OF_ORDER
            else:
                valid = min(4, self.expected_image_length - len(self.image))
                self.image.extend(frame.data[4 : 4 + valid])
                self.next_image_block += 1
                if len(self.image) % 256 == 0 or len(self.image) == self.expected_image_length:
                    self.state = State.WRITING
                    self.remaining_busy_polls = self.busy_polls
                else:
                    self.state = State.RECEIVING_IMAGE
            next_block = self.next_image_block

        if self.wrong_next_ack:
            self.wrong_next_ack = False
            next_block += 1
        return CanFrame(
            self.response_id,
            bytes(
                (
                    PROTOCOL_VERSION,
                    block_index & 0xFF,
                    int(Opcode.DATA_ACK),
                    int(result),
                    token,
                    next_block & 0xFF,
                    (next_block >> 8) & 0xFF,
                    (next_block >> 16) & 0xFF,
                )
            ),
        )
