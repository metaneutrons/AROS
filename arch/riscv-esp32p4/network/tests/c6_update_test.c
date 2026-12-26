/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
/* Update engine and OTA codec against a model of the C6 firmware. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../boardtool/update.h"
#include "hosted_config.h"
#include "hosted_init.h"
#include "hosted_ota.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: check failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

#define FIRST_WRITE_MIN 288u
#define TEST_IMAGE_SIZE (3u * P4_BOARD_UPDATE_CHUNK_SIZE + 17u)

enum fault {
    FAULT_NONE = 0,
    FAULT_REJECT,
    FAULT_SILENT
};

/* The C6 side follows ESP-Hosted 3.1.0: the first write must hold the image
 * description, END verifies, ACTIVATE selects the slot. */
struct model {
    const uint8_t *image;
    uint32_t image_size;
    uint8_t flash[P4_BOARD_UPDATE_MAX_IMAGE_SIZE];
    uint32_t flash_size;
    uint32_t uid, clock, call_us;
    unsigned begun, ended, active;
    unsigned requests[4];
    uint32_t fault_request;
    unsigned fault_after;
    enum fault fault;
    unsigned cancel_after_writes;
    enum p4_board_update_finish_mode finish_mode;
    unsigned finished;
};

static struct model model;
static uint8_t scratch[P4_BOARD_UPDATE_CHUNK_SIZE];

static int32_t firmware(struct model *m, const struct p4_hosted_rpc *rpc)
{
    switch (rpc->msg_id) {
    case 272u:
        m->begun = 1u;
        m->flash_size = 0u;
        return 0;
    case 273u: {
        size_t data = rpc->payload_size < 131u ? 2u : 3u;
        size_t size = rpc->payload_size - data;

        if (!m->begun || (m->flash_size == 0u && size < FIRST_WRITE_MIN))
            return 0x104;
        CHECK(m->flash_size + size <= sizeof(m->flash));
        memcpy(m->flash + m->flash_size, rpc->payload + data, size);
        m->flash_size += (uint32_t)size;
        return 0;
    }
    case 274u:
        if (m->flash_size != m->image_size ||
            memcmp(m->flash, m->image, m->image_size) != 0)
            return 0x1503;
        m->ended = 1u;
        return 0;
    case 266u:
        if (!m->ended)
            return -1;
        m->active = 1u;
        return 0;
    default:
        return -1;
    }
}

static enum p4_board_update_call_result call(struct model *m, uint32_t id,
    const uint8_t *data, size_t size, int32_t *status, uint32_t timeout)
{
    uint8_t request[P4_HOSTED_OTA_MAX_REQUEST_SIZE];
    uint8_t body[11] = { 8u };
    struct p4_hosted_rpc rpc;
    size_t written = 0u, length = 1u;
    unsigned kind = id == 266u ? 3u : id - 272u;
    uint64_t value;
    int32_t remote;

    CHECK(timeout > 0u);
    m->clock += m->call_us;
    ++m->uid;
    CHECK(id == 272u ? p4_hosted_ota_begin_request(m->uid, request,
                           sizeof(request), &written)
        : id == 273u ? p4_hosted_ota_write_request(m->uid, data, size,
                           request, sizeof(request), &written)
        : id == 274u ? p4_hosted_ota_end_request(m->uid, request,
                           sizeof(request), &written)
                     : p4_hosted_ota_activate_request(m->uid, request,
                           sizeof(request), &written));
    CHECK(p4_hosted_ota_request_is_canonical(request, written));
    CHECK(p4_hosted_rpc_decode(request, written, &rpc));
    ++m->requests[kind];
    if (m->fault != FAULT_NONE && m->fault_request == id &&
        m->requests[kind] > m->fault_after) {
        if (m->fault == FAULT_SILENT)
            return P4_BOARD_UPDATE_CALL_AMBIGUOUS;
        remote = -1;
    } else
        remote = firmware(m, &rpc);

    value = (uint64_t)(int64_t)remote;
    while (value >= 128u) {
        body[length++] = (uint8_t)(value | 128u);
        value >>= 7;
    }
    body[length++] = (uint8_t)value;
    rpc.msg_type = P4_HOSTED_RPC_TYPE_RESPONSE;
    rpc.msg_id = id + 256u;
    rpc.uid = m->uid;
    rpc.payload = body;
    rpc.payload_size = length;
    CHECK(p4_hosted_ota_status_response(&rpc, id, m->uid, status));
    CHECK(*status == remote);
    return *status ? P4_BOARD_UPDATE_CALL_REJECTED
                   : P4_BOARD_UPDATE_CALL_ACKNOWLEDGED;
}

static int clock_us(void *context, uint32_t *now)
{
    *now = ((struct model *)context)->clock;
    return 1;
}

static int acquire(void *context, uint32_t timeout)
{
    (void)context;
    return timeout ? 0 : -1;
}

static int finish(void *context, enum p4_board_update_finish_mode mode,
                  uint32_t timeout)
{
    struct model *m = context;
    CHECK(timeout > 0u);
    m->finish_mode = mode;
    ++m->finished;
    return 0;
}

static int source(void *context, uint32_t size, uint32_t timeout)
{
    return timeout && size == ((struct model *)context)->image_size ? 0 : -1;
}

static int cancelled(void *context)
{
    const struct model *m = context;
    return m->cancel_after_writes != 0u &&
           m->requests[1] >= m->cancel_after_writes;
}

static int read_image(void *context, uint32_t offset, uint8_t *destination,
                      size_t capacity, size_t *actual, uint32_t timeout)
{
    const struct model *m = context;
    size_t left = m->image_size - offset;

    CHECK(timeout > 0u && offset <= m->image_size);
    *actual = left < capacity ? left : capacity;
    memcpy(destination, m->image + offset, *actual);
    return 0;
}

static enum p4_board_update_call_result begin(void *context, uint32_t size,
    int32_t *status, uint32_t timeout)
{
    CHECK(size == ((struct model *)context)->image_size);
    return call(context, 272u, NULL, 0u, status, timeout);
}

static enum p4_board_update_call_result write_chunk(void *context,
    const uint8_t *data, size_t size, int32_t *status, uint32_t timeout)
{
    return call(context, 273u, data, size, status, timeout);
}

static enum p4_board_update_call_result end(void *context, int32_t *status,
                                            uint32_t timeout)
{
    return call(context, 274u, NULL, 0u, status, timeout);
}

static enum p4_board_update_call_result activate(void *context,
    int32_t *status, uint32_t timeout)
{
    return call(context, 266u, NULL, 0u, status, timeout);
}

static struct p4_board_update_plan make_plan(const uint8_t *image,
                                             uint32_t size)
{
    struct p4_board_update_plan plan;

    memset(&model, 0, sizeof(model));
    model.image = image;
    model.image_size = size;
    model.call_us = 60000u;
    memset(&plan, 0, sizeof(plan));
    plan.image_size = size;
    plan.total_budget_us = 600000000u;
    plan.finish_reserve_us = 1000000u;
    plan.max_call_us = P4_BOARD_UPDATE_MAX_CALL_US;
    plan.gates.image_checked = 1u;
    plan.gates.target_compatible = 1u;
    plan.gates.risk_accepted = 1u;
    plan.reader.context = &model;
    plan.reader.context_size = sizeof(model);
    plan.reader.read = read_image;
    plan.ops.context = &model;
    plan.ops.context_size = sizeof(model);
    plan.ops.clock_us = clock_us;
    plan.ops.acquire_maintenance = acquire;
    plan.ops.finish_maintenance = finish;
    plan.ops.revalidate_source = source;
    plan.ops.is_cancelled = cancelled;
    plan.ops.begin = begin;
    plan.ops.write = write_chunk;
    plan.ops.end = end;
    plan.ops.activate = activate;
    plan.scratch = scratch;
    plan.scratch_size = sizeof(scratch);
    return plan;
}

static void test_complete_update(const uint8_t *image, uint32_t size)
{
    struct p4_board_update_plan plan = make_plan(image, size);
    struct p4_board_update_result result;

    CHECK(p4_board_update_run(&plan, &result) == P4_BOARD_UPDATE_WAIT_REBOOT);
    CHECK(model.active == 1u && result.acknowledged_bytes == size);
    CHECK(model.requests[0] == 1u && model.requests[2] == 1u &&
          model.requests[3] == 1u);
    CHECK(model.requests[1] == result.total_chunks);
    CHECK(model.finished == 1u &&
          model.finish_mode == P4_BOARD_UPDATE_FINISH_WAIT_REBOOT);
    CHECK(p4_board_update_confirm_postboot(&result, 1, 1) == 1);
}

static void test_faults(const uint8_t *image, uint32_t size)
{
    static const struct {
        uint32_t request;
        unsigned after;
        enum fault fault;
        enum p4_board_update_status status;
        enum p4_board_update_finish_mode mode;
    } cases[] = {
        { 272u, 0u, FAULT_REJECT, P4_BOARD_UPDATE_BEGIN_FAILED,
          P4_BOARD_UPDATE_FINISH_INCOMPLETE },
        { 273u, 1u, FAULT_REJECT, P4_BOARD_UPDATE_WRITE_REJECTED,
          P4_BOARD_UPDATE_FINISH_INCOMPLETE },
        { 273u, 1u, FAULT_SILENT, P4_BOARD_UPDATE_WRITE_UNKNOWN,
          P4_BOARD_UPDATE_FINISH_INCOMPLETE },
        { 274u, 0u, FAULT_REJECT, P4_BOARD_UPDATE_END_COMMIT_UNKNOWN,
          P4_BOARD_UPDATE_FINISH_COMMIT_UNKNOWN },
        { 266u, 0u, FAULT_REJECT, P4_BOARD_UPDATE_ACTIVATE_REJECTED,
          P4_BOARD_UPDATE_FINISH_WAIT_REBOOT },
        { 266u, 0u, FAULT_SILENT, P4_BOARD_UPDATE_ACTIVATE_UNKNOWN,
          P4_BOARD_UPDATE_FINISH_WAIT_REBOOT }
    };
    struct p4_board_update_result result;
    size_t i;

    for (i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        struct p4_board_update_plan plan = make_plan(image, size);

        model.fault_request = cases[i].request;
        model.fault_after = cases[i].after;
        model.fault = cases[i].fault;
        CHECK(p4_board_update_run(&plan, &result) == cases[i].status);
        CHECK(model.active == 0u && model.finished == 1u);
        CHECK(model.finish_mode == cases[i].mode);
        /* A failed request is never repeated and nothing follows it. */
        CHECK(model.requests[cases[i].request == 266u ? 3u
                             : cases[i].request - 272u] == cases[i].after + 1u);
        CHECK(cases[i].request == 266u || model.requests[3] == 0u);
        CHECK(cases[i].request >= 274u || cases[i].request == 266u ||
              model.requests[2] == 0u);
        CHECK(!p4_board_update_confirm_postboot(&result, 1, 1));
    }
}

static void test_refusals(const uint8_t *image, uint32_t size)
{
    struct p4_board_update_result result;
    struct p4_board_update_plan plan;
    unsigned gate;

    for (gate = 0u; gate < 3u; ++gate) {
        plan = make_plan(image, size);
        if (gate == 0u)
            plan.gates.image_checked = 0u;
        else if (gate == 1u)
            plan.gates.target_compatible = 0u;
        else
            plan.gates.risk_accepted = 0u;
        CHECK(p4_board_update_run(&plan, &result) ==
              P4_BOARD_UPDATE_PREFLIGHT_REFUSED);
        CHECK(model.requests[0] == 0u);
    }

    plan = make_plan(image, size);
    plan.ops.activate = NULL;
    CHECK(p4_board_update_run(&plan, &result) == P4_BOARD_UPDATE_INVALID_INPUT);

    plan = make_plan(image, size);
    model.cancel_after_writes = 2u;
    CHECK(p4_board_update_run(&plan, &result) ==
          P4_BOARD_UPDATE_CANCELLED_INCOMPLETE);
    CHECK(model.requests[1] == 2u && model.requests[2] == 0u &&
          model.requests[3] == 0u);

    /* The deadline ends the transfer. END and ACTIVATE are not sent. */
    plan = make_plan(image, size);
    plan.total_budget_us = 3000000u;
    model.call_us = 900000u;
    CHECK(p4_board_update_run(&plan, &result) ==
          P4_BOARD_UPDATE_BUDGET_EXPIRED);
    CHECK(model.requests[2] == 0u && model.requests[3] == 0u);
}

static void test_codec(void)
{
    static const uint32_t uids[] = { 1u, 127u, 128u, 70000u, UINT32_MAX };
    static const size_t sizes[] = { 1u, 127u, 128u, 288u,
                                    P4_HOSTED_OTA_MAX_WRITE_SIZE };
    static uint8_t data[P4_HOSTED_OTA_MAX_WRITE_SIZE + 1u];
    static uint8_t body[P4_HOSTED_OTA_MAX_WRITE_SIZE + 3u];
    static uint8_t bytes[P4_HOSTED_OTA_MAX_REQUEST_SIZE + 1u];
    static uint8_t reference[P4_HOSTED_OTA_MAX_REQUEST_SIZE];
    struct p4_hosted_rpc rpc;
    size_t u, s, i, written = 0u, expected;

    for (i = 0u; i < sizeof(data); ++i)
        data[i] = (uint8_t)(i ^ (i >> 8));
    for (u = 0u; u < sizeof(uids) / sizeof(uids[0]); ++u)
        for (s = 0u; s < sizeof(sizes) / sizeof(sizes[0]); ++s) {
            size_t head = 0u;

            /* The general encoder must produce the same bytes. */
            body[head++] = 10u;
            if (sizes[s] >= 128u)
                body[head++] = (uint8_t)(sizes[s] | 128u);
            body[head++] = (uint8_t)(sizes[s] >= 128u ? sizes[s] >> 7
                                                      : sizes[s]);
            memcpy(body + head, data, sizes[s]);
            rpc.msg_type = P4_HOSTED_RPC_TYPE_REQUEST;
            rpc.msg_id = 273u;
            rpc.uid = uids[u];
            rpc.payload = body;
            rpc.payload_size = head + sizes[s];
            CHECK(p4_hosted_rpc_encode(reference, sizeof(reference), &rpc,
                                       &expected));
            CHECK(p4_hosted_ota_write_request(uids[u], data, sizes[s], bytes,
                                              sizeof(reference), &written));
            CHECK(written == expected &&
                  memcmp(bytes, reference, written) == 0);
            CHECK(p4_hosted_ota_request_is_canonical(bytes, written));
            CHECK(!p4_hosted_ota_request_is_canonical(bytes, written - 1u));
            CHECK(!p4_hosted_ota_request_is_canonical(bytes, written + 1u));
            CHECK(!p4_hosted_ota_write_request(uids[u], data, sizes[s], bytes,
                                               written - 1u, &expected));
        }
    CHECK(written == P4_HOSTED_OTA_MAX_REQUEST_SIZE);
    CHECK(!p4_hosted_ota_write_request(1u, data, sizeof(data), bytes,
                                       sizeof(bytes), &written));
    CHECK(!p4_hosted_ota_write_request(1u, data, 0u, bytes, sizeof(bytes),
                                       &written));
    CHECK(!p4_hosted_ota_activate_request(0u, bytes, sizeof(bytes), &written));

    /* An overlong length encoding decodes but is not canonical. */
    CHECK(p4_hosted_ota_activate_request(1u, bytes, sizeof(bytes), &written));
    CHECK(bytes[written - 1u] == 0u);
    bytes[written - 1u] = 0x80u;
    bytes[written] = 0u;
    CHECK(p4_hosted_rpc_decode(bytes, written + 1u, &rpc));
    CHECK(!p4_hosted_ota_request_is_canonical(bytes, written + 1u));
}

static void test_firmware_version(void)
{
    const uint8_t current[] = { 0x22u, 12u, 0x11u, 1u, 0x05u, 0x12u, 1u, 0x0du,
                                0x17u, 4u, 0u, 1u, 3u, 0u };
    uint8_t legacy[2u + 6u + 17u] = { 0x22u, 23u, 0x11u, 1u, 0x05u,
                                      0x12u, 1u, 0x0du, 0x17u, 15u };
    uint8_t reply[P4_HOSTED_CONFIG_FRAME_SIZE];
    size_t reply_size = 0u;
    struct p4_hosted_init init;

    CHECK(p4_hosted_init_parse(current, sizeof(current), &init));
    CHECK((init.present & P4_HOSTED_INIT_HAS_FIRMWARE_VERSION) != 0u);
    CHECK(init.firmware_version == UINT32_C(0x030100));
    /* The radio starts only when the reply accepts the reported version. */
    CHECK(p4_hosted_config_encode(&init, reply, sizeof(reply), &reply_size));
    CHECK(reply_size == P4_HOSTED_CONFIG_FRAME_SIZE);
    CHECK(p4_hosted_init_parse(legacy, sizeof(legacy), &init));
    CHECK((init.present & P4_HOSTED_INIT_HAS_FIRMWARE_VERSION) == 0u);
    CHECK(init.firmware_version == 0u);
}

/* Optional argument: a real C6 application image. */
int main(int argc, char **argv)
{
    static uint8_t image[P4_BOARD_UPDATE_MAX_IMAGE_SIZE];
    uint32_t i;

    for (i = 0u; i < TEST_IMAGE_SIZE; ++i)
        image[i] = (uint8_t)(i * 13u + (i >> 7));
    CHECK(P4_BOARD_UPDATE_CHUNK_SIZE >= FIRST_WRITE_MIN);
    CHECK(P4_BOARD_UPDATE_CHUNK_SIZE <= P4_HOSTED_OTA_MAX_WRITE_SIZE);
    test_codec();
    test_firmware_version();
    test_complete_update(image, TEST_IMAGE_SIZE);
    test_complete_update(image, P4_BOARD_UPDATE_CHUNK_SIZE);
    test_faults(image, TEST_IMAGE_SIZE);
    test_refusals(image, TEST_IMAGE_SIZE);
    if (argc == 2) {
        FILE *file = fopen(argv[1], "rb");
        size_t size;

        CHECK(file != NULL);
        size = fread(image, 1u, sizeof(image), file);
        CHECK(size != 0u && fgetc(file) == EOF);
        (void)fclose(file);
        test_complete_update(image, (uint32_t)size);
        printf("%lu bytes in %u writes\n", (unsigned long)size,
               model.requests[1]);
    }
    puts("C6 update engine and OTA codec: ok");
    return 0;
}
