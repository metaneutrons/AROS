#ifndef P4_HOSTED_OTA_H
#define P4_HOSTED_OTA_H

/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include "hosted_rpc.h"

/* Image bytes per OTAWrite. The peer rejects a first write that does not hold
 * the whole image header, segment header and application description (288
 * bytes). 1400 bytes keep the request inside one 1536-byte transport frame. */
#define P4_HOSTED_OTA_MAX_WRITE_SIZE 1400u

/* Complete Rpc envelope of the largest OTAWrite with request UID UINT32_MAX:
 * type 2, id 3, uid 6, payload key 2, payload length 2, then field 1 with
 * its key and length (3) and the data. */
#define P4_HOSTED_OTA_MAX_REQUEST_SIZE (18u + P4_HOSTED_OTA_MAX_WRITE_SIZE)
#define P4_HOSTED_OTA_MAX_RESPONSE_BODY_SIZE 256u

/* Read-only admission predicate for the private transport. Accept only byte-
 * exact canonical BEGIN/END/ACTIVATE empty bodies or WRITE field 1 containing
 * 1..1400 bytes, in a bounded request envelope with nonzero UID. Unknown
 * fields, duplicate fields and noncanonical encodings are refused. This is
 * neither maintenance authorization nor peer/layout or operation-order proof. */
int p4_hosted_ota_request_is_canonical(const uint8_t *bytes, size_t size);

/* Encode schema-defined empty Rpc_Req_OTABegin (ID 272). */
int p4_hosted_ota_begin_request(uint32_t uid, uint8_t *bytes,
                                size_t capacity, size_t *written);

/* Encode Rpc_Req_OTAWrite (ID 273), with 1..1400 input bytes in field 1.
 * The complete Rpc envelope never exceeds P4_HOSTED_OTA_MAX_REQUEST_SIZE.
 * Refusal leaves bytes and *written unchanged and never modifies data. */
int p4_hosted_ota_write_request(uint32_t uid, const uint8_t *data,
                                size_t data_size, uint8_t *bytes,
                                size_t capacity, size_t *written);

/* Encode schema-defined empty Rpc_Req_OTAEnd (ID 274). */
int p4_hosted_ota_end_request(uint32_t uid, uint8_t *bytes,
                              size_t capacity, size_t *written);

/* Encode schema-defined empty Rpc_Req_OTAActivate (ID 266). The peer selects
 * the written slot and restarts shortly after its reply. Firmware before 2.6
 * does not know this request and activates on OTAEnd. */
int p4_hosted_ota_activate_request(uint32_t uid, uint8_t *bytes,
                                   size_t capacity, size_t *written);

/* Decode Rpc_Resp_OTABegin / OTAWrite / OTAEnd / OTAActivate status. The
 * expected request ID must be 272, 273, 274 or 266; response type, ID, and nonzero UID must match.
 * Proto3's omitted int32 resp field defaults to zero. Duplicate or malformed
 * status fields and oversized bodies are rejected. Refusal leaves *status
 * unchanged; status must not overlap rpc or its nested response bytes. */
int p4_hosted_ota_status_response(const struct p4_hosted_rpc *rpc,
                                  uint32_t expected_request_id,
                                  uint32_t expected_uid, int32_t *status);

#endif
