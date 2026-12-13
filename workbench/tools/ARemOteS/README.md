# ARemOteS

ARemOteS is an experimental remote-control service for AROS. This directory
contains a service core, native backends and a reference client. It has no
installed command, startup entry, device driver or network listener.

## Using the core

A trusted adapter owns one bridge per ordered, reliable byte stream. Call
`rd_bridge_open` with a named public screen, an optional trusted local
directory and an explicit mouse policy. The bridge copies the configuration strings during
open. Serialize calls from one task.

1. Call `rd_bridge_poll` to collect worker completions.
2. Feed up to `rd_bridge_room` bytes. Advance by the count returned by
   `rd_bridge_feed`. Zero room means backpressure.
3. Use `rd_bridge_peek` and acknowledge only bytes actually sent with
   `rd_bridge_consume`. Do not retain the pointer across bridge calls.
4. Reset on disconnect and discard buffered transport data. Close from task
   context. A blocked DOS handler can delay shutdown indefinitely.

The experimental RDG1 framing in protocol.h uses little-endian fields, a
32-byte header and one outstanding request. Session identifiers, sequence
numbers and CRCs do not authenticate peers. Restrict access to a trusted
local user. Never expose the raw stream to an untrusted network. A datagram
adapter would have to provide ordering, loss handling and duplicate suppression.

## Operations and limits

- Capture a public screen or rectangle as RGB888. Screen locking prevents
  disposal but does not freeze drawing.
- Move the pointer or click with input explicitly enabled. A failed button
  release can leave input state uncertain. Never replay ambiguous requests.
- List, stat and read files relative to the configured directory. Use a
  stable tree owned by a trusted user. This is not a filesystem sandbox.
- No shell execution, writes, keyboard injection or persistent input holds.

The Python reference client accepts a transport with timed read and write
methods. Host integrations such as JSON-RPC or MCP can wrap that client
without changing the AROS worker.

## Offline tests

Run from this directory with Clang and Python 3.10 or later.

    sh run-tests.sh "$(mktemp -d)/results"

The suite uses ASan and UBSan at -O0 and -O2. The pipe test fragments
requests and replies between Python and the C dispatcher. Native services
are simulated. These tests do not exercise an AROS process or real devices.
