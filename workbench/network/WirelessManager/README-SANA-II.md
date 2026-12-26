# SANA-II wireless extensions

WirelessManager and wireless network devices on AROS use the conventions
in `<devices/sana2wireless.h>` alongside `<devices/sana2.h>`. This note
describes the station interface used by [driver_sana2.c](src/drivers/driver_sana2.c).
The wireless commands are extensions to SANA-II. A device can implement
scanning and association without providing handshake offload.

## Find out who runs the handshake

Issue `S2_GETWIRELESSCAPS` (0xc019) on the open unit before choosing a
key management method. Pass a pointer to a writable `ULONG` in
`ios2_StatData`. The device writes the complete flag word. Only use
the result on success. For example, given an idle, open request `req`,

```c
ULONG caps = 0;

req->ios2_Req.io_Command = S2_GETWIRELESSCAPS;
req->ios2_StatData = &caps;
if (DoIO((struct IORequest *)req) != 0)
    caps = 0;
req->ios2_StatData = NULL;
```

Test the flags independently and ignore unknown bits. A failed query,
including an unsupported command, leaves the existing host handshake
path available. Neither the device name nor support for a cipher implies
that the device can perform authentication.

| Selected method | Required device flag | Input to S2_SETOPTIONS |
| --- | --- | --- |
| Host handles PSK | None | Neither offload tag |
| Device handles PSK | `S2WCAPF_4WAY_HANDSHAKE_STA_PSK` (bit 0) | `S2INFO_PMK` points to 32 binary bytes |
| Device handles SAE | `S2WCAPF_SAE_OFFLOAD_STA` (bit 1) | `S2INFO_Passphrase` points to the NUL-terminated SAE password |

For PSK offload the host supplies the pairwise master key (PMK), whether
derived from a passphrase or decoded from 64 hexadecimal digits. For SAE
the device authenticates the station, completes the four-way handshake
and enforces management frame protection. A raw PSK cannot supply an SAE
password. If an access point advertises both methods, use the method
selected in the RSN information element to choose one input. Without SAE
support, do not claim that a PSK handshake can join an SAE-only network.

## Scan and associate

1. For `S2_GETNETWORKS`, supply a pool in `ios2_Data` and a filter tag
   list in `ios2_StatData`. WirelessManager uses `S2INFO_SSID` with a
   null pointer for an unrestricted scan. Keep the pool and request
   alive until the asynchronous request returns. On success
   `ios2_DataLength` counts networks and `ios2_StatData` points to an
   array of pointers to tag lists. Copy any results needed after
   deleting the pool. On error discard the results.
2. Use `S2INFO_BSSID` for the six-byte address and `S2INFO_Channel` for
   the channel number, in both scan results and association hints.
   Channel 36 means 5180 MHz. A channel number alone cannot identify
   every band. Do not infer 6 GHz support from this interface.
3. For `S2_SETOPTIONS`, pass a tag list terminated by `TAG_END` in
   `ios2_Data`. WirelessManager supplies the SSID, port type,
   authentication options and `S2INFO_WPAInfo` (WPA or RSN information
   element, or NULL for an open network). Add the selected offload
   input only when needed. A device can refuse missing key material.
   The caller owns the list and the referenced buffers through request
   completion. Copy any data needed later, keep secrets out of logs
   and clear private key copies when finished.
4. When the host runs the handshake it installs keys with `S2_SETKEY`.
   `ios2_WireError` carries the key index, `ios2_PacketType` the
   `S2ENC_*` cipher, `ios2_Data` and `ios2_DataLength` the key and its
   size, and `ios2_StatData` the receive sequence counter. A unicast
   `ios2_DstAddr` identifies the peer. An all-zero or multicast
   address selects a group key.

## Observe connection state

Completion of `S2_SETOPTIONS` only tells the caller whether the device
accepted the request. Subscribe with `S2_ONEVENT` and inspect the returned
`ios2_WireError` event mask on successful completion. Rearm the request
to receive subsequent events.

For an offloaded handshake, report `S2EVENT_CONNECT` only once the port
is authorized for data. With a host handshake the association event
allows the host to start exchanging handshake frames. WirelessManager
uses `S2_GETNETWORKINFO` with a caller-provided pool to read the current
association tags from `ios2_StatData`.

A device supporting explicit disassociation accepts a separate
`S2_SETOPTIONS` list containing `S2INFO_Disassociate` set to TRUE.
`S2EVENT_DISCONNECT` reports loss of the association. The event bit
alone conveys no reason code. Unit online/offline state and DHCP lease
state are separate from association.

A device advertising `S2WCAPF_DISCONNECT_REASON` (bit 2) also returns
a reason in `ios2_PacketType` on successful completion of `S2_ONEVENT`
with `S2EVENT_DISCONNECT`. Save it before reusing the request, even if
the mask also includes a connect event. Values 1 through 65535 are in
host byte order and may be device-specific. Zero means unknown. Ignore
the field on errors, without the capability or outside that range.
