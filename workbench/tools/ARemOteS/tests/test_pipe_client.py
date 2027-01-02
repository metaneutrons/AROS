# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Offline Python client to real C parser/dispatch, through fragmented pipes."""

import os
import select
import struct
import subprocess
import sys

from client import RD_CAPTURE, RD_HELLO, RD_OK, DiagError, ProtocolClient, encode_frame


class Pipe:
    def __init__(self, process):
        self.process = process

    def write(self, data, timeout_ms):
        return os.write(self.process.stdin.fileno(), data[:7])

    def read(self, count, timeout_ms):
        if not select.select([self.process.stdout], [], [], timeout_ms / 1000)[0]:
            raise TimeoutError("offline pipe deadline")
        return os.read(self.process.stdout.fileno(), min(count, 13))


def main(server):
    process = subprocess.Popen([server], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        pipe = Pipe(process)
        client = ProtocolClient(pipe, allow_input=True)
        client.hello()
        assert client.status()["capabilities"] == {
            "screen": True,
            "input": True,
            "files": True,
        }
        width, height, data = client.capture()
        assert (width, height, data) == (2, 1, b"RGBRGB")
        client.move(0, 0)
        client.click(1, 0, "left")
        assert client.stat("file")["protection"] == 0xFACEBEEF
        assert client.read_file("file", 0, 6) == bytes(6)
        assert client.read_file("file", 0, 0) == b""
        assert client.list_one("", 1) is None
        # Leave an outstanding snapshot for the new session to invalidate.
        status, payload = client._call(RD_CAPTURE, struct.pack("<IIII", 0, 0, 0, 0))
        assert status == RD_OK and payload and client.status()["snapshot_id"]
        replacement = ProtocolClient(pipe)
        replacement.hello()
        assert replacement.status()["snapshot_id"] == 0
        try:
            replacement.move(0, 0)
        except DiagError as error:
            assert "input" in str(error).lower()
        else:
            raise AssertionError("missing host input gate")
    finally:
        process.stdin.close()
        process.stdout.close()
        assert process.wait(timeout=5) == 0
    print(
        "Python/C fragmented protocol+dispatch pipeline passes (fake native backends)"
    )

    # EOF between requests succeeds. A partial frame or corrupted CRC must fail
    # without writing a diagnostic or trying to resynchronize on the next header.
    hello = encode_frame(RD_HELLO, 1, 0, struct.pack("<Q", 123))
    for request, expected in (
        (b"", 0),
        (hello[:11], 3),
        (hello[:-1], 3),
        (hello[:-1] + b"!" + hello, 4),
    ):
        result = subprocess.run(
            [server], input=request, capture_output=True, timeout=5, check=False
        )
        assert result.returncode == expected and not result.stdout, result

    for mode, expected in (
        ("read-error", 1),
        ("read-overrun", 1),
        ("write-error", 2),
        ("write-stall", 2),
        ("write-overrun", 2),
    ):
        result = subprocess.run(
            [server, mode], input=hello, capture_output=True, timeout=5, check=False
        )
        prefix = b"RDG1\x01" if mode == "write-error" else b""
        assert result.returncode == expected and result.stdout == prefix, result
    print("Stream EOF, framing and transfer failure tests passed")


if __name__ == "__main__":
    main(sys.argv[1])
