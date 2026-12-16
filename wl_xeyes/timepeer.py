"""A stand-in for the rig: answers the tracker's time messages, by `docs/contracts/time-messages.md`.

    python -m wl_xeyes.timepeer --listen 0.0.0.0:9200

wl-xcon is to answer them itself (`docs/asks/wl-xcon.md`), from the clock it passes to its tracker's `poll(at)`. Until then
this lets a tracker be tried against another PC, and the tests put any clock they like behind it."""

from __future__ import annotations

import argparse
import contextlib
import socket
import struct
import threading
import time
from collections.abc import Callable

#: Magic, sequence, sent (the tracker's clock), received and answered (the rig's).
MESSAGE = struct.Struct("<4sIqqq")
MAGIC = b"XETM"


def answer(data: bytes, received_ns: int, clock: Callable[[], int]) -> bytes | None:
    """The answer to one question that came at `received_ns`, as it leaves now; None for what is no question."""
    if len(data) != MESSAGE.size:
        return None
    magic, sequence, sent, received, answered = MESSAGE.unpack(data)
    if magic != MAGIC or received or answered:  # an answer is never answered, or two peers would not stop
        return None
    return MESSAGE.pack(MAGIC, sequence, sent, received_ns, clock())


class TimePeer:
    """Answers at `listen` from a thread of its own until closed. `clock` may be changed, or `None` for silence."""

    def __init__(self, listen: tuple[str, int] = ("127.0.0.1", 0), clock: Callable[[], int] | None = time.monotonic_ns) -> None:
        self.clock = clock
        self._end = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._end.bind(listen)
        self.listen: tuple[str, int] = self._end.getsockname()
        self._closed = False
        self._thread = threading.Thread(target=self._serve, daemon=True)
        self._thread.start()

    def _serve(self) -> None:
        while not self._closed:
            data, sender = self._end.recvfrom(64)
            clock = self.clock
            if clock is None:
                continue
            said = answer(data, clock(), clock)
            if said is not None:
                with contextlib.suppress(OSError):  # whoever asked has gone
                    self._end.sendto(said, sender)

    def close(self) -> None:
        self._closed = True
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as end:  # so that it looks up
            end.sendto(b"", ("127.0.0.1", self.listen[1]))
        self._thread.join()
        self._end.close()


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description="Answer the eye tracker's time messages from this PC's monotonic clock.")
    parser.add_argument("--listen", default="0.0.0.0:9200", help="HOST:PORT (default: %(default)s)")
    host, _, port = parser.parse_args(argv).listen.rpartition(":")
    peer = TimePeer((host, int(port)))
    print("answering at {}:{}".format(*peer.listen), flush=True)
    with contextlib.suppress(KeyboardInterrupt):
        threading.Event().wait()
    peer.close()


if __name__ == "__main__":
    main()
