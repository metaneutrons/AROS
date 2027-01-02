# ARemOteS 0.1

ARemOteS is an opt-in AROS command for inspecting a public screen, moving
the pointer and reading files through a pair of binary DOS streams. A local
operator chooses what to expose each time the command starts. Nothing runs
at boot. The command does not open a network port or select a device.

## Build and run

In a configured AROS build directory, run `make workbench-tools-aremotes`.
The normal Workbench tools build installs `SYS:Tools/ARemOteS`.

    SYS:Tools/ARemOteS <RAM:requests >RAM:replies SCREEN Workbench
    SYS:Tools/ARemOteS <RAM:requests >RAM:replies ROOT RAM:Shared
    SYS:Tools/ARemOteS <PIPE:in >PIPE:out SCREEN Workbench MOUSE ROOT RAM:Shared

The first two examples replay complete request frames from a file. For a live
session the peer first opens the request pipe for writing. Start ARemOteS,
then open the response pipe for reading as soon as its writer exists.
The AROS pipe handler creates a named pipe when the writer opens it.
Send one request and read the complete reply before sending another.
Use fresh output files and private stream endpoints. The attached console
is rejected even though PIPE: also reports itself as interactive.
Only the screen and directory
named on the command line can be requested. At least one of the following
options is required.

- `SCREEN/K` grants capture of a named public screen. There is no default.
- `ROOT/K` grants read access below a trusted directory. Use a stable directory
  you control. The handler must support DOS locks, parent and identity checks.
- `MOUSE/S` additionally permits moves and complete clicks. This requires
  `SCREEN`. It can operate real UI elements and affect the entire desktop.
  The Python client also requires `allow_input=True`.

Clean EOF between frames returns 0. Invalid options, framing errors, partial
EOF, interrupted reads and stream failures return 10. Unavailable configured
resources return 20. Operation errors are returned in the binary replies.
Ctrl-C is checked between reads. An unresponsive DOS handler can delay exit.

Only connect trusted peers. The protocol provides no authentication or
encryption. Session numbers and checksums neither establish identity nor
protect a public endpoint. A network adapter must provide access control,
authenticated encryption and reliable ordered delivery before invoking the
service. Names and snapshots can contain sensitive data.

## Example request file

From this source directory on the host, create a HELLO and STATUS request.

    python3 - <<'PY'
    import struct
    from client import RD_HELLO, RD_STATUS, encode_frame
    with open("requests", "xb") as out:
        out.write(encode_frame(RD_HELLO, 1, 0, struct.pack("<Q", 42)))
        out.write(encode_frame(RD_STATUS, 2, 42))
    PY

Transfer `requests` unchanged to `RAM:` on AROS and run the first example.
With Workbench available the two responses total 88 bytes. In a live client,
use a new random session cookie. See `client.ProtocolClient` and the
fragmented transport in `tests/test_pipe_client.py`.

## Architecture

- `main.c` selects resources, owns their lifetime and supplies DOS Read/Write.
- `stream.c` runs one synchronous exchange at a time in the caller's DOS
  process. It handles partial transfers, bounds reads to the current frame
  and drains the reply before performing another operation.
- `protocol.c` handles framing, CRC, session changes and sequence numbers.
  `service.c` dispatches operations and owns one snapshot per connection.
  `screen_aros.c` and `files_aros.c` own native resources.
- `client.py` is a host-side reference module. It requires a transport
  implementing timed byte reads and writes. No Python runtime is needed on AROS.

Native calls must run in task context. There are no concurrent workers.
The only transport assumptions are a reliable, ordered stream and one
client at a time. Never replay a request with an uncertain result.

## RDG1 wire format

All integer fields are little-endian. The 32-byte header is `<4sHHIIIQI`
in Python struct notation. Its fields are magic RDG1, version 1, operation,
status (zero in requests), body length, request ID, session and CRC32 over
the first 28 bytes followed by the body. Responses set bit 15 of the opcode.
Requests carry at most 1024 bytes and replies at most 4096. Invalid framing
terminates the stream. IDs strictly increase within a session.

The following fields use unsigned 32-bit integers unless specified.

| Op | Request | Successful response |
| --- | --- | --- |
| 1 HELLO | ID 1, session zero, new nonzero 64-bit cookie | Version, chunk limit, snapshot limit, generation. The cookie becomes the session. |
| 2 STATUS | Empty | Capabilities (screen 1, mouse 2, files 4), current snapshot ID or zero |
| 3 CAPTURE | x, y, width, height. All zero requests the full screen. | Snapshot descriptor |
| 4 CHUNK | Snapshot ID, byte offset, nonzero count | Exact bytes |
| 5 RELEASE | Snapshot ID | Empty |
| 6 MOVE | x, y | Empty |
| 7 CLICK | x, y, button (1 left, 2 right, 3 middle) | Empty |
| 8 STAT | Relative path | File metadata |
| 9 LIST | Zero-based index, relative directory path | File metadata or status 9 at end |
| 10 READ | Byte offset, length, relative file path | Snapshot descriptor |

Status codes are OK (0), bad request (1), denied (2), unavailable (3),
I/O error (4), changed (5), limit (6), session (7), busy (8) and end (9).
An error reply has an empty body.
A fresh HELLO on an idle stream invalidates the previous snapshot.

### Extending RDG1

Keep the version 1 HELLO and STATUS payloads at 16 and 8 bytes respectively.
Capability bits are independent. Ignore unknown bits without enabling any
operation. Existing opcodes and status values retain their meanings.

Introduce optional services through separate, explicitly requested discovery
with a versioned response. A legacy peer can reject an unknown operation
with BAD_REQUEST. Only that response to a well-formed discovery probe may
indicate legacy support. Keep the stream request-driven, with one outstanding
request. Future event consumers can poll for bounded batches. Do not send
unsolicited frames or change an existing response layout.

### Snapshots

The descriptor contains ID, byte length, width, height and whole-data CRC32.
Pixels are packed RGB888. File dimensions are zero. A snapshot holds at most
4 MiB. Replacement can temporarily require 8 MiB. Release snapshots promptly.
Screen locks prevent disposal but allow redraw. A failed input release can
leave button state uncertain. Keyboard, drag and persistent holds are absent.

Paths are NUL-terminated native bytes, at most 512 bytes including NUL.
The empty path selects the root. Parent traversal, volumes, links and writes
are excluded. Lookups require an unambiguous entry and observed EOF within
128 enumeration attempts per directory. The live parent chain is checked
up to depth 64. File sizes and ranges are limited to signed 32-bit offsets.
Revalidation detects observable changes, not all concurrent modifications.
The directory policy is not a filesystem sandbox.

Metadata contains the native protection mask and size, signed type and three
signed DateStamp fields (days, minutes, ticks), then fixed 108-byte name
and 80-byte comment fields with NUL termination. The client preserves byte
values using Latin-1. It does not convert dates or reinterpret protection bits.

## Offline tests

Run `sh run-tests.sh` here with Clang and Python 3.10 or later. The suite
uses ASan and UBSan at -O0 and -O2. It drives the production stream loop
through fragmented pipes and simulates DOS, graphics and input resources.
