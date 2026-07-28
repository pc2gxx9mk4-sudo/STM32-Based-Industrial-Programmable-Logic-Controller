"""Optional python-can adapter loaded only for real transfers."""

from __future__ import annotations

from typing import Any

from .protocol import CanFrame, response_id, validate_node_id


class CanAdapterUnavailable(RuntimeError):
    """The optional real-CAN dependency or backend is unavailable."""


class PythonCanAdapter:
    """Thin compatibility adapter for python-can 4.x."""

    def __init__(
        self,
        *,
        interface: str,
        channel: str,
        bitrate: int,
        node_id: int,
    ) -> None:
        validate_node_id(node_id)
        if not interface:
            raise ValueError("CAN interface must not be empty")
        if not channel:
            raise ValueError("CAN channel must not be empty")
        if not 10_000 <= bitrate <= 1_000_000:
            raise ValueError("CAN bitrate must be in the range 10000..1000000")
        try:
            import can  # type: ignore[import-not-found]
        except ImportError as error:
            raise CanAdapterUnavailable(
                "real transfer requires python-can 4.x; install it with "
                "'python3 -m pip install python-can>=4,<5'"
            ) from error

        self._can: Any = can
        try:
            self._bus = can.Bus(
                interface=interface,
                channel=channel,
                bitrate=bitrate,
                can_filters=[
                    {
                        "can_id": response_id(node_id),
                        "can_mask": 0x7FF,
                        "extended": False,
                    }
                ],
            )
        except Exception as error:
            raise CanAdapterUnavailable(
                f"unable to open CAN interface {interface!r} channel {channel!r}: {error}"
            ) from error

    def send(self, frame: CanFrame) -> None:
        message = self._can.Message(
            arbitration_id=frame.arbitration_id,
            data=frame.data,
            is_extended_id=frame.is_extended_id,
            is_remote_frame=frame.is_remote_frame,
        )
        self._bus.send(message)

    def receive(self, timeout: float) -> CanFrame | None:
        message = self._bus.recv(timeout)
        if message is None:
            return None
        return CanFrame(
            arbitration_id=int(message.arbitration_id),
            data=bytes(message.data),
            is_extended_id=bool(message.is_extended_id),
            is_remote_frame=bool(message.is_remote_frame),
        )

    def shutdown(self) -> None:
        self._bus.shutdown()

