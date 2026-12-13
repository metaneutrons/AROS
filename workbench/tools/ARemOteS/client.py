# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Reference client for the ARemOteS byte stream."""
from __future__ import annotations

import os
import secrets
import struct
import time
import zlib
from pathlib import Path
from typing import Any

MAGIC = b"RDG1"
VERSION = 1
HEADER = struct.Struct("<4sHHIIIQI")
HEADER_SIZE = HEADER.size
REQUEST_MAX = 1024
DATA_MAX = 4096
SNAPSHOT_MAX = 4 * 1024 * 1024
PATH_MAX = 512
FILE_ENUM_MAX = 128
RD_HELLO = 1
RD_STATUS = 2
RD_CAPTURE = 3
RD_CHUNK = 4
RD_RELEASE = 5
RD_MOVE = 6
RD_CLICK = 7
RD_STAT = 8
RD_LIST = 9
RD_READ = 10

RD_OK = 0
RD_BAD_REQUEST = 1
RD_DENIED = 2
RD_UNAVAILABLE = 3
RD_IO = 4
RD_CHANGED = 5
RD_LIMIT = 6
RD_SESSION = 7
RD_BUSY = 8
RD_END = 9

CAP_SCREEN = 1
CAP_INPUT = 2
CAP_FILES = 4
CAP_MASK = CAP_SCREEN | CAP_INPUT | CAP_FILES
BUTTONS = {"left": 1, "right": 2, "middle": 3}
STATUS_NAMES = {
    RD_OK: "ok",
    RD_BAD_REQUEST: "bad request",
    RD_DENIED: "denied",
    RD_UNAVAILABLE: "unavailable",
    RD_IO: "I/O error",
    RD_CHANGED: "source changed",
    RD_LIMIT: "limit exceeded",
    RD_SESSION: "invalid session or sequence",
    RD_BUSY: "busy",
    RD_END: "end of listing",
}


class DiagError(RuntimeError):
    """A local, transport, or protocol failure safe to show without payload data."""


class ProtocolError(DiagError):
    pass


class ServerError(DiagError):
    def __init__(self, status: int):
        self.status = status
        super().__init__(f"server returned {STATUS_NAMES.get(status, f'status {status}')}")


def _u32(value: int, label: str) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or not 0 <= value <= 0xFFFFFFFF:
        raise DiagError(f"{label} must be an unsigned 32-bit integer")
    return value


def encode_frame(opcode: int, request_id: int, session: int, body: bytes = b"") -> bytes:
    if not 0 <= opcode <= 0x7FFF:
        raise ProtocolError("invalid request opcode")
    if not 0 <= request_id <= 0xFFFFFFFF or not 0 <= session <= 0xFFFFFFFFFFFFFFFF:
        raise ProtocolError("invalid request identity")
    body = bytes(body)
    if len(body) > REQUEST_MAX:
        raise ProtocolError("request body exceeds protocol limit")
    prefix = HEADER.pack(MAGIC, VERSION, opcode, 0, len(body), request_id, session, 0)
    checksum = zlib.crc32(prefix[:28] + body) & 0xFFFFFFFF
    return prefix[:28] + struct.pack("<I", checksum) + body


def encode_path(path: str) -> bytes:
    if not isinstance(path, str):
        raise DiagError("path must be text")
    try:
        raw = path.encode("latin-1", errors="strict")
    except UnicodeEncodeError as exc:
        raise DiagError("path contains a character outside native Latin-1") from exc
    if len(raw) >= PATH_MAX:
        raise DiagError("path exceeds the native path limit")
    if any(byte < 32 or byte == 127 or byte in (ord(":"), ord("\\")) for byte in raw):
        raise DiagError("path contains a forbidden native path character")
    if raw:
        components = raw.split(b"/")
        if any(component in (b"", b".", b"..") for component in components):
            raise DiagError("path must be relative and cannot contain empty, . or .. components")
    return raw + b"\0"


def decode_metadata(body: bytes) -> dict[str, Any]:
    if len(body) != 212:
        raise ProtocolError("metadata response has the wrong length")
    protection, size = struct.unpack_from("<II", body, 0)
    file_type, days, minutes, ticks = struct.unpack_from("<iiii", body, 8)
    name = body[24:132].split(b"\0", 1)[0].decode("latin-1", errors="strict")
    comment = body[132:212].split(b"\0", 1)[0].decode("latin-1", errors="strict")
    return {
        "protection": protection,
        "size": size,
        "type": file_type,
        "days": days,
        "minutes": minutes,
        "ticks": ticks,
        "name": name,
        "comment": comment,
    }


def write_exclusive(path: str | os.PathLike[str], data: bytes) -> None:
    """Create a new local output file without replacing an existing path."""
    created = False
    try:
        with open(path, "xb") as stream:
            created = True
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
    except Exception:
        if created:
            try:
                Path(path).unlink()
            except OSError:
                pass
        raise


class ProtocolClient:
    """One ordered session over a byte-streaming bulk transport.

    The transport methods are ``write(bytes, timeout_ms) -> count`` and
    ``read(maximum, timeout_ms) -> bytes``.  Any uncertain transfer poisons
    the session; no request is retried or resent.
    """

    def __init__(self, transport: Any, *, timeout: float = 15.0,
                 allow_input: bool = False, clock=time.monotonic,
                 random_cookie=secrets.randbits):
        if not 0 < timeout <= 60:
            raise DiagError("timeout must be between 0 and 60 seconds")
        self.transport = transport
        self.timeout = timeout
        self.allow_input = allow_input
        self.clock = clock
        self.random_cookie = random_cookie
        self.session = 0
        self.sequence = 0
        self.chunk_size = 0
        self.snapshot_max = 0
        self.generation = 0
        self.capabilities: int | None = None
        self.poisoned = False

    def _remaining_ms(self, deadline: float, last: list[float]) -> int:
        now = self.clock()
        if now < last[0] or now >= deadline:
            self.poisoned = True
            raise ProtocolError("transport operation timed out or clock regressed; transfer state is uncertain")
        last[0] = now
        return max(1, int((deadline - now) * 1000))

    def _write_all(self, data: bytes, deadline: float, last: list[float]) -> None:
        offset = 0
        while offset < len(data):
            remaining = self._remaining_ms(deadline, last)
            try:
                count = self.transport.write(data[offset:], remaining)
            except Exception as exc:
                self.poisoned = True
                raise ProtocolError("transport write failed; request will not be replayed") from exc
            if not isinstance(count, int) or count <= 0 or count > len(data) - offset:
                self.poisoned = True
                raise ProtocolError("invalid or zero partial transport write; request will not be replayed")
            offset += count

    def _read_exact(self, count: int, deadline: float, last: list[float]) -> bytes:
        result = bytearray()
        while len(result) < count:
            remaining = self._remaining_ms(deadline, last)
            try:
                part = self.transport.read(count - len(result), remaining)
            except Exception as exc:
                self.poisoned = True
                raise ProtocolError("transport read failed; response state is uncertain") from exc
            if not isinstance(part, (bytes, bytearray, memoryview)):
                self.poisoned = True
                raise ProtocolError("transport read returned a non-byte result")
            part = bytes(part)
            if not part or len(part) > count - len(result):
                self.poisoned = True
                raise ProtocolError("invalid or zero partial transport read")
            result.extend(part)
        return bytes(result)

    def _exchange(self, opcode: int, request_id: int, request_session: int,
                  expected_session: int, body: bytes = b"") -> tuple[int, bytes]:
        if self.poisoned:
            raise ProtocolError("session is closed after an uncertain transfer")
        frame = encode_frame(opcode, request_id, request_session, body)
        now = self.clock()
        deadline = now + self.timeout
        last = [now]
        try:
            self._write_all(frame, deadline, last)
            header = self._read_exact(HEADER_SIZE, deadline, last)
            magic, version, response_op, status, length, response_id, response_session, checksum = HEADER.unpack(header)
            if magic != MAGIC or version != VERSION:
                raise ProtocolError("invalid response magic or version")
            if response_op != (opcode | 0x8000):
                raise ProtocolError("response opcode does not match request")
            if response_id != request_id or response_session != expected_session:
                raise ProtocolError("response session or sequence does not match request")
            if length > DATA_MAX:
                raise ProtocolError("response body exceeds protocol limit")
            payload = self._read_exact(length, deadline, last) if length else b""
            if (zlib.crc32(header[:28] + payload) & 0xFFFFFFFF) != checksum:
                raise ProtocolError("response CRC mismatch")
            if status not in STATUS_NAMES:
                raise ProtocolError("response contains an unknown status")
            self._remaining_ms(deadline, last)
            return status, payload
        except Exception:
            self.poisoned = True
            raise

    def hello(self) -> dict[str, int]:
        if self.session or self.sequence:
            raise DiagError("HELLO has already been completed")
        cookie = self.random_cookie(64)
        if not isinstance(cookie, int) or not 0 < cookie <= 0xFFFFFFFFFFFFFFFF:
            raise DiagError("random session cookie source returned an invalid value")
        status, body = self._exchange(RD_HELLO, 1, 0, cookie, struct.pack("<Q", cookie))
        if status != RD_OK:
            self.poisoned = True
            raise ServerError(status)
        if len(body) != 16:
            self.poisoned = True
            raise ProtocolError("HELLO response has the wrong length")
        version, chunk_size, snapshot_max, generation = struct.unpack("<IIII", body)
        if (version != VERSION or not 0 < chunk_size <= DATA_MAX or
                not 0 < snapshot_max <= SNAPSHOT_MAX or generation == 0):
            self.poisoned = True
            raise ProtocolError("HELLO response advertises invalid limits")
        self.session = cookie
        self.sequence = 1
        self.chunk_size = chunk_size
        self.snapshot_max = snapshot_max
        self.generation = generation
        return {"version": version, "chunk_size": chunk_size,
                "snapshot_max": snapshot_max, "generation": generation}

    def _call(self, opcode: int, body: bytes = b"") -> tuple[int, bytes]:
        if not self.session or not self.sequence:
            raise DiagError("HELLO must complete before protocol operations")
        if self.sequence == 0xFFFFFFFF:
            raise DiagError("request sequence exhausted; start a new transport session")
        request_id = self.sequence + 1
        self.sequence = request_id
        status, payload = self._exchange(opcode, request_id, self.session, self.session, body)
        return status, payload

    def _expect(self, status: int, payload: bytes, expected_length: int | None = None) -> bytes:
        if status != RD_OK:
            if payload:
                self.poisoned = True
                raise ProtocolError("error response unexpectedly has a body")
            raise ServerError(status)
        if expected_length is not None and len(payload) != expected_length:
            self.poisoned = True
            raise ProtocolError("response body has the wrong length")
        return payload

    def status(self) -> dict[str, Any]:
        payload = self._expect(*self._call(RD_STATUS), expected_length=8)
        capabilities, snapshot_id = struct.unpack("<II", payload)
        if capabilities & ~CAP_MASK:
            self.poisoned = True
            raise ProtocolError("STATUS response contains unknown capability bits")
        self.capabilities = capabilities
        return {"capabilities": {
            "screen": bool(capabilities & CAP_SCREEN),
            "input": bool(capabilities & CAP_INPUT),
            "files": bool(capabilities & CAP_FILES),
        }, "snapshot_id": snapshot_id}

    def _require_input(self) -> None:
        if not self.allow_input:
            raise DiagError("move/click requires allow_input=True")
        if self.capabilities is None:
            self.status()
        if not self.capabilities & CAP_INPUT:
            raise DiagError("server has not enabled input capability")

    def move(self, x: int, y: int) -> None:
        self._require_input()
        payload = struct.pack("<II", _u32(x, "x"), _u32(y, "y"))
        self._expect(*self._call(RD_MOVE, payload), expected_length=0)

    def click(self, x: int, y: int, button: str | int) -> None:
        self._require_input()
        button_number = BUTTONS.get(button, button) if isinstance(button, str) else button
        if (isinstance(button_number, bool) or not isinstance(button_number, int) or
                button_number not in (1, 2, 3)):
            raise DiagError("button must be left, right, or middle")
        payload = struct.pack("<III", _u32(x, "x"), _u32(y, "y"), button_number)
        self._expect(*self._call(RD_CLICK, payload), expected_length=0)

    def _snapshot_metadata(self, opcode: int, request_body: bytes,
                           *, capture: bool, expected_length: int | None = None) -> tuple[int, int, int, int, int]:
        status, payload = self._call(opcode, request_body)
        self._expect(status, payload, 20)
        snapshot_id, size, width, height, checksum = struct.unpack("<IIIII", payload)
        if (snapshot_id == 0 or size > self.snapshot_max or
                (expected_length is not None and size != expected_length)):
            self.poisoned = True
            raise ProtocolError("snapshot metadata exceeds or contradicts requested bounds")
        if capture:
            if width == 0 or height == 0 or width * height * 3 != size:
                self.poisoned = True
                raise ProtocolError("capture metadata is not a complete RGB24 image")
        elif width or height:
            self.poisoned = True
            raise ProtocolError("file snapshot unexpectedly has image dimensions")
        return snapshot_id, size, width, height, checksum

    def _release(self, snapshot_id: int) -> None:
        self._expect(*self._call(RD_RELEASE, struct.pack("<I", snapshot_id)), expected_length=0)

    def _read_snapshot(self, metadata: tuple[int, int, int, int, int]) -> bytes:
        snapshot_id, size, _width, _height, expected_crc = metadata
        data = bytearray()
        try:
            while len(data) < size:
                count = min(self.chunk_size, size - len(data))
                body = struct.pack("<III", snapshot_id, len(data), count)
                chunk = self._expect(*self._call(RD_CHUNK, body))
                if len(chunk) != count:
                    self.poisoned = True
                    raise ProtocolError("snapshot chunk has the wrong length")
                data.extend(chunk)
            if (zlib.crc32(data) & 0xFFFFFFFF) != expected_crc:
                self.poisoned = True
                raise ProtocolError("complete snapshot CRC mismatch")
        except DiagError as transfer:
            if not self.poisoned:
                try:
                    self._release(snapshot_id)
                except DiagError as cleanup:
                    self.poisoned = True
                    raise transfer from cleanup
            raise
        self._release(snapshot_id)
        return bytes(data)

    def capture(self, x: int = 0, y: int = 0, width: int = 0,
                height: int = 0) -> tuple[int, int, bytes]:
        coords = tuple(_u32(value, label) for value, label in
                       ((x, "x"), (y, "y"), (width, "width"), (height, "height")))
        if (width == 0 or height == 0) and coords != (0, 0, 0, 0):
            raise DiagError("crop width and height must both be nonzero")
        metadata = self._snapshot_metadata(RD_CAPTURE, struct.pack("<IIII", *coords), capture=True)
        return metadata[2], metadata[3], self._read_snapshot(metadata)

    def stat(self, path: str) -> dict[str, Any]:
        payload = self._expect(*self._call(RD_STAT, encode_path(path)), expected_length=212)
        return decode_metadata(payload)

    def list_one(self, path: str, index: int) -> dict[str, Any] | None:
        index = _u32(index, "index")
        body = struct.pack("<I", index) + encode_path(path)
        status, payload = self._call(RD_LIST, body)
        if status == RD_END:
            if payload:
                self.poisoned = True
                raise ProtocolError("end-of-list response unexpectedly has a body")
            return None
        return decode_metadata(self._expect(status, payload, expected_length=212))

    def read_file(self, path: str, offset: int, length: int) -> bytes:
        offset = _u32(offset, "offset")
        length = _u32(length, "length")
        if length > self.snapshot_max or offset + length > 0x7FFFFFFF:
            raise DiagError("READ range exceeds the snapshot limit")
        request = struct.pack("<II", offset, length) + encode_path(path)
        metadata = self._snapshot_metadata(RD_READ, request, capture=False,
                                           expected_length=length)
        return self._read_snapshot(metadata)
