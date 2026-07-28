"""Deterministic stop-and-wait client for CAN application staging."""

from __future__ import annotations

from dataclasses import dataclass
import time
from typing import Callable, Protocol

from .bundle import UpdateBundle
from .protocol import (
    DATA_BYTES_PER_BLOCK,
    DESCRIPTOR_FORMAT,
    FRAME_LENGTH,
    PROTOCOL_VERSION,
    CanFrame,
    Opcode,
    Result,
    State,
    build_control_request,
    build_data_request,
    decode_u24,
    response_id,
    validate_node_id,
)


class CanAdapter(Protocol):
    """Minimal adapter required by the protocol engine."""

    def send(self, frame: CanFrame) -> None:
        """Transmit one classic CAN frame or raise an adapter exception."""

    def receive(self, timeout: float) -> CanFrame | None:
        """Receive one frame within timeout seconds, or return None."""

    def shutdown(self) -> None:
        """Release adapter resources."""


class UpdateError(RuntimeError):
    """Base class for bounded update-client failures."""


class ResponseTimeout(UpdateError):
    """No matching response arrived within the retry policy."""


class ResponseError(UpdateError):
    """A target response on the expected ID was structurally invalid."""


class TargetRejected(UpdateError):
    """The target returned a stable non-OK result."""

    def __init__(self, result: Result, operation: str) -> None:
        self.result = result
        self.operation = operation
        super().__init__(f"target rejected {operation}: {result.name}")


@dataclass(frozen=True, slots=True)
class ClientConfiguration:
    """Finite retry and timing policy for one transfer."""

    node_id: int
    client_id: int
    response_timeout: float = 0.250
    max_retries: int = 3
    poll_interval: float = 0.050
    overall_deadline: float = 1800.0
    keepalive_interval: float = 2.0

    def __post_init__(self) -> None:
        validate_node_id(self.node_id)
        if not 1 <= self.client_id <= 0xFF:
            raise ValueError("client ID must be in the range 1..255")
        if not 0.010 <= self.response_timeout <= 10.0:
            raise ValueError("response timeout must be in the range 0.010..10 s")
        if not 0 <= self.max_retries <= 20:
            raise ValueError("max retries must be in the range 0..20")
        if self.response_timeout * (self.max_retries + 1) > 4.0:
            raise ValueError(
                "response timeout and retries exceed the four-second request window"
            )
        if not 0.001 <= self.poll_interval <= 10.0:
            raise ValueError("poll interval must be in the range 0.001..10 s")
        if not 1.0 <= self.overall_deadline <= 86_400.0:
            raise ValueError("overall deadline must be in the range 1..86400 s")
        if not 0.100 <= self.keepalive_interval < 5.0:
            raise ValueError("keepalive interval must be in the range 0.100..<5 s")


@dataclass(frozen=True, slots=True)
class ProgressEvent:
    """Rate-controlled caller-visible transfer progress."""

    phase: str
    accepted_bytes: int
    total_bytes: int
    target_state: State | None
    retries: int


@dataclass(frozen=True, slots=True)
class TransferReport:
    """Successful structural staging result."""

    accepted_bytes: int
    image_blocks: int
    retries: int
    elapsed_seconds: float
    final_state: State
    structurally_committed: bool
    signature_verified: bool = False


@dataclass(frozen=True, slots=True)
class _ControlResponse:
    result: Result
    token: int
    state: State
    detail: int


@dataclass(frozen=True, slots=True)
class _DataResponse:
    result: Result
    token: int
    next_block: int


ProgressFunction = Callable[[ProgressEvent], None]


class UpdateClient:
    """One-session CAN staging client with exact retransmission semantics."""

    def __init__(
        self,
        adapter: CanAdapter,
        configuration: ClientConfiguration,
        progress: ProgressFunction | None = None,
        *,
        monotonic: Callable[[], float] = time.monotonic,
        sleep: Callable[[float], None] = time.sleep,
    ) -> None:
        self._adapter = adapter
        self._configuration = configuration
        self._progress = progress
        self._monotonic = monotonic
        self._sleep = sleep
        self._sequence = 0
        self._token = 0
        self._retry_count = 0
        self._started_at = 0.0
        self._deadline_at = 0.0
        self._last_keepalive_at = 0.0

    def transfer(self, bundle: UpdateBundle, slot: int) -> TransferReport:
        """Transfer one already validated bundle into an explicit target slot."""

        if slot not in (0, 1):
            raise ValueError("slot must be 0 or 1")
        bundle.descriptor.validate_image(bundle.image)

        self._sequence = 0
        self._token = 0
        self._retry_count = 0
        self._started_at = self._monotonic()
        self._deadline_at = self._started_at + self._configuration.overall_deadline
        self._last_keepalive_at = self._started_at

        try:
            self._begin_descriptor(slot)
            self._send_stream(bundle.descriptor.raw, 0, "descriptor")
            open_response = self._control(Opcode.OPEN, 0)
            if open_response.token == 0:
                raise ResponseError("OPEN returned a zero session token")
            self._token = open_response.token
            self._last_keepalive_at = self._monotonic()
            self._wait_for_state(
                {State.READY_FOR_IMAGE},
                "media preparation",
                keepalive=True,
            )

            image_blocks = self._send_image(bundle.image)
            self._wait_for_state(
                {State.READY_TO_FINALIZE},
                "final image write",
                keepalive=True,
            )
            finalize = self._control(Opcode.FINALIZE, self._token)
            if finalize.state not in (State.FINALIZING, State.COMPLETE):
                raise ResponseError(
                    f"FINALIZE returned unexpected state {finalize.state.name}"
                )
            complete = self._wait_for_state(
                {State.COMPLETE},
                "manifest finalization",
                keepalive=False,
            )
            self._token = 0
            elapsed = self._monotonic() - self._started_at
            self._emit("complete", len(bundle.image), len(bundle.image), complete.state)
            return TransferReport(
                accepted_bytes=len(bundle.image),
                image_blocks=image_blocks,
                retries=self._retry_count,
                elapsed_seconds=elapsed,
                final_state=complete.state,
                structurally_committed=True,
            )
        except BaseException:
            if self._token != 0:
                self._best_effort_abort()
            raise

    def _next_sequence(self) -> int:
        sequence = self._sequence
        self._sequence = (self._sequence + 1) & 0xFF
        return sequence

    def _begin_descriptor(self, slot: int) -> None:
        response = self._control(
            Opcode.BEGIN_DESCRIPTOR,
            0,
            bytes((slot, DESCRIPTOR_FORMAT, 0)),
        )
        if response.token != 0 or response.state != State.RECEIVING_DESCRIPTOR:
            raise ResponseError("BEGIN_DESCRIPTOR returned inconsistent state/token")
        self._emit("descriptor", 0, 114, response.state)

    def _send_stream(self, payload: bytes, token: int, phase: str) -> int:
        block_count = (len(payload) + DATA_BYTES_PER_BLOCK - 1) // DATA_BYTES_PER_BLOCK
        for block_index in range(block_count):
            self._check_deadline(phase)
            offset = block_index * DATA_BYTES_PER_BLOCK
            chunk = payload[offset : offset + DATA_BYTES_PER_BLOCK]
            response = self._data(token, block_index, chunk)
            if response.result != Result.OK:
                raise TargetRejected(response.result, f"{phase} block {block_index}")
            if response.token != token:
                raise ResponseError(f"{phase} ACK token does not match")
            if response.next_block != block_index + 1:
                raise ResponseError(
                    f"{phase} ACK next block {response.next_block} is invalid"
                )
            self._emit(phase, min(offset + len(chunk), len(payload)), len(payload), None)
        return block_count

    def _send_image(self, image: bytes) -> int:
        block_count = (len(image) + DATA_BYTES_PER_BLOCK - 1) // DATA_BYTES_PER_BLOCK
        for block_index in range(block_count):
            self._check_deadline("image transfer")
            offset = block_index * DATA_BYTES_PER_BLOCK
            chunk = image[offset : offset + DATA_BYTES_PER_BLOCK]
            while True:
                response = self._data(self._token, block_index, chunk)
                if response.result != Result.BUSY:
                    break
                self._wait_for_state(
                    {State.READY_FOR_IMAGE, State.RECEIVING_IMAGE},
                    "target data flow control",
                    keepalive=True,
                )
            if response.result != Result.OK:
                raise TargetRejected(response.result, f"image block {block_index}")
            if response.token != self._token:
                raise ResponseError("image ACK token does not match")
            if response.next_block != block_index + 1:
                raise ResponseError(
                    f"image ACK next block {response.next_block} is invalid"
                )

            accepted = min(offset + len(chunk), len(image))
            self._emit("image", accepted, len(image), None)
            page_flushed = ((block_index + 1) % 64 == 0) or (accepted == len(image))
            if page_flushed and accepted < len(image):
                self._wait_for_state(
                    {State.RECEIVING_IMAGE},
                    "page write",
                    keepalive=True,
                )
        return block_count

    def _control(
        self,
        opcode: Opcode,
        token: int,
        parameters: bytes = b"\x00\x00\x00",
        *,
        max_retries: int | None = None,
    ) -> _ControlResponse:
        sequence = self._next_sequence()
        frame = build_control_request(
            self._configuration.node_id,
            sequence,
            opcode,
            self._configuration.client_id,
            token,
            parameters,
        )
        raw = self._exchange(
            frame,
            lambda candidate: self._match_control(candidate, sequence, opcode),
            opcode.name,
            max_retries=max_retries,
        )
        response = self._parse_control(raw)
        if response.result != Result.OK:
            raise TargetRejected(response.result, opcode.name)
        if token != 0 and response.state not in (State.COMPLETE, State.IDLE):
            if response.token != token:
                raise ResponseError(f"{opcode.name} response token does not match")
        return response

    def _data(self, token: int, block_index: int, payload: bytes) -> _DataResponse:
        frame = build_data_request(
            self._configuration.node_id,
            token,
            block_index,
            payload,
        )
        raw = self._exchange(
            frame,
            lambda candidate: self._match_data(candidate, block_index),
            f"data block {block_index}",
        )
        return self._parse_data(raw)

    def _exchange(
        self,
        frame: CanFrame,
        matcher: Callable[[CanFrame], bool],
        operation: str,
        *,
        max_retries: int | None = None,
    ) -> CanFrame:
        retry_limit = (
            self._configuration.max_retries if max_retries is None else max_retries
        )
        for attempt in range(retry_limit + 1):
            self._check_deadline(operation)
            self._adapter.send(frame)
            timeout_at = min(
                self._monotonic() + self._configuration.response_timeout,
                self._deadline_at,
            )
            while True:
                remaining = timeout_at - self._monotonic()
                if remaining <= 0:
                    break
                candidate = self._adapter.receive(remaining)
                if candidate is None:
                    break
                if matcher(candidate):
                    return candidate
            if attempt < retry_limit:
                self._retry_count += 1
                self._emit("retry", 0, 0, None)
        raise ResponseTimeout(
            f"no matching response for {operation} after {retry_limit + 1} attempts"
        )

    def _match_control(
        self, frame: CanFrame, sequence: int, opcode: Opcode
    ) -> bool:
        if not self._is_candidate_response(frame):
            return False
        if len(frame.data) != FRAME_LENGTH:
            raise ResponseError("response DLC is not eight")
        if frame.data[0] != PROTOCOL_VERSION:
            raise ResponseError("response protocol version is invalid")
        return frame.data[1] == sequence and frame.data[2] == int(opcode)

    def _match_data(self, frame: CanFrame, block_index: int) -> bool:
        if not self._is_candidate_response(frame):
            return False
        if len(frame.data) != FRAME_LENGTH:
            raise ResponseError("response DLC is not eight")
        if frame.data[0] != PROTOCOL_VERSION:
            raise ResponseError("response protocol version is invalid")
        if frame.data[2] != int(Opcode.DATA_ACK):
            return False
        return frame.data[1] == (block_index & 0xFF)

    def _is_candidate_response(self, frame: CanFrame) -> bool:
        if frame.arbitration_id != response_id(self._configuration.node_id):
            return False
        if frame.is_extended_id or frame.is_remote_frame:
            raise ResponseError("response must be a standard CAN data frame")
        return True

    @staticmethod
    def _parse_control(frame: CanFrame) -> _ControlResponse:
        try:
            result = Result(frame.data[3])
        except ValueError as error:
            raise ResponseError("control response result is unknown") from error
        try:
            state = State(frame.data[5])
        except ValueError as error:
            raise ResponseError("control response state is unknown") from error
        return _ControlResponse(
            result=result,
            token=frame.data[4],
            state=state,
            detail=int.from_bytes(frame.data[6:8], "little"),
        )

    @staticmethod
    def _parse_data(frame: CanFrame) -> _DataResponse:
        try:
            result = Result(frame.data[3])
        except ValueError as error:
            raise ResponseError("data response result is unknown") from error
        return _DataResponse(
            result=result,
            token=frame.data[4],
            next_block=decode_u24(frame.data[5:8]),
        )

    def _get_status(self) -> _ControlResponse:
        response = self._control(Opcode.GET_STATUS, self._token)
        if response.state == State.FAILED:
            raise UpdateError("target update transport entered FAILED")
        return response

    def _wait_for_state(
        self,
        desired: set[State],
        operation: str,
        *,
        keepalive: bool,
    ) -> _ControlResponse:
        while True:
            self._check_deadline(operation)
            response = self._get_status()
            self._emit(operation, 0, 0, response.state)
            if response.state in desired:
                return response
            if response.state in (State.DISABLED, State.IDLE, State.FAILED):
                raise UpdateError(
                    f"target entered terminal state {response.state.name} during {operation}"
                )
            now = self._monotonic()
            if keepalive and (now - self._last_keepalive_at) >= (
                self._configuration.keepalive_interval
            ):
                self._control(Opcode.KEEPALIVE, self._token)
                self._last_keepalive_at = self._monotonic()
            self._sleep(self._configuration.poll_interval)

    def _check_deadline(self, operation: str) -> None:
        if self._deadline_at > 0.0 and self._monotonic() >= self._deadline_at:
            raise UpdateError(f"overall deadline expired during {operation}")

    def _best_effort_abort(self) -> None:
        token = self._token
        self._token = 0
        original_deadline = self._deadline_at
        self._deadline_at = self._monotonic() + self._configuration.response_timeout
        try:
            self._control(Opcode.ABORT, token, max_retries=0)
        except BaseException:
            pass
        finally:
            self._deadline_at = original_deadline

    def _emit(
        self,
        phase: str,
        accepted_bytes: int,
        total_bytes: int,
        state: State | None,
    ) -> None:
        if self._progress is not None:
            self._progress(
                ProgressEvent(
                    phase=phase,
                    accepted_bytes=accepted_bytes,
                    total_bytes=total_bytes,
                    target_state=state,
                    retries=self._retry_count,
                )
            )
