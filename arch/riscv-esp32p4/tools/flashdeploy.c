/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Validate and submit combined ESP32-P4 app updates and firmware
          updates of the ESP32-C6 radio coprocessor.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos/dos.h>
#include <exec/io.h>
#include <exec/resident.h>
#include <defines/flash.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <mbedtls/sha256.h>

#include "flashdeploy_image.h"
#include "flashdeploy_protocol.h"
#include "../network/runtime_probe.h"

static UBYTE *read_image(const char *path, ULONG limit, ULONG *size)
{
    FILE *file;
    long length;
    UBYTE *bytes = NULL;

    if (strncmp(path, "RAM:", 4) != 0 || !(file = fopen(path, "rb")))
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) > 0 &&
        (ULONG)length <= limit && !fseek(file, 0, SEEK_SET))
    {
        bytes = malloc(length);
        if (bytes && (fread(bytes, 1, length, file) != (size_t)length ||
                      fgetc(file) != EOF || ferror(file)))
        {
            free(bytes);
            bytes = NULL;
        }
        if (bytes)
            *size = length;
    }
    fclose(file);
    return bytes;
}

static int hash_matches(const uint8_t *bytes, size_t size, const uint8_t *expected)
{
    UBYTE actual[P4FD_ID_BYTES];

    return mbedtls_sha256(bytes, size, actual, 0) == 0 &&
           memcmp(actual, expected, sizeof(actual)) == 0;
}

static int decode_id(const char *text, UBYTE *id)
{
    static const char digits[] = "0123456789abcdef";
    unsigned i;

    if (strlen(text) != 2 * P4FD_ID_BYTES)
        return 0;
    for (i = 0; i < P4FD_ID_BYTES; ++i)
    {
        const char *hi = strchr(digits, text[2 * i]);
        const char *lo = strchr(digits, text[2 * i + 1]);
        if (!hi || !lo)
            return 0;
        id[i] = (hi - digits) * 16 + (lo - digits);
    }
    return 1;
}

static int request(APTR FlashBase, struct IOStdReq *io, UWORD command, void *data, ULONG bytes)
{
    if (FlashBase)
    {
        switch (command)
        {
        case P4FD_STATUS:  return FlashGetBootStatus(data, bytes);
        case P4FD_INSTALL: return FlashInstallPair(data, bytes);
        case P4FD_CONFIRM: return FlashConfirmBoot(data, bytes);
        default:           return FALSE;
        }
    }
    io->io_Command = command;
    io->io_Data = data;
    io->io_Length = bytes;
    return DoIO((struct IORequest *)io) == 0 && io->io_Actual == bytes;
}

/* ESP32-C6. The radio resource owns the only connection to the chip and does
 * the transfer. This side checks the image, asks and reports. */
#define C6_ACCEPT "ACCEPT-NO-RECOVERY"
#define C6_TOTAL_US 600000000UL
#define C6_FINISH_US 5000000UL
#define C6_CALL_US 10000000UL
/* The C6 restarts half a second after the activation and then boots. A reset
 * of the board during that time would hit its first start. */
#define C6_BOOT_TICKS (5 * TICKS_PER_SECOND)

struct c6_state
{
    ULONG version;
    UBYTE chip, capabilities;
};

static struct P4WifiBase *c6_open(struct c6_state *state)
{
    struct P4WifiBase *radio = OpenResource(P4_WIFI_DEVICE_BRIDGE_NAME);
    unsigned tick;

    if (!radio || radio->bridge_abi != P4_WIFI_DEVICE_BRIDGE_ABI ||
        radio->bridge_size < P4_WIFI_UPDATE_BRIDGE_SIZE ||
        radio->update_abi != P4_WIFI_UPDATE_ABI || !radio->ota_submit ||
        !radio->ota_poll || !radio->ota_discard)
    {
        fputs("This kernel cannot update the ESP32-C6\n", stderr);
        return NULL;
    }
    /* The owner holds the lock during a connection attempt. */
    for (tick = 0; tick < 100; ++tick)
    {
        if (AttemptSemaphore(&radio->client_lock))
        {
            /* Not during or after another update: the radio is fenced then. */
            BOOL ready = radio->ready && !radio->maintenance_fence_mode &&
                    (radio->maintenance_state == P4_WIFI_MAINT_IDLE ||
                     radio->maintenance_state == P4_WIFI_MAINT_RELEASED);
            state->version = radio->c6_firmware_version;
            state->chip = radio->c6_chip_id;
            state->capabilities = radio->c6_capabilities;
            ReleaseSemaphore(&radio->client_lock);
            if (ready)
                return radio;
        }
        Delay(10);
    }
    fputs("The ESP32-C6 is not ready\n", stderr);
    return NULL;
}

static void c6_print_version(ULONG version)
{
    if (version)
        printf("%lu.%lu.%lu", (unsigned long)(version >> 16),
               (unsigned long)(version >> 8 & 0xff), (unsigned long)(version & 0xff));
    else
        fputs("unknown", stdout);
}

static const char *c6_failure(const struct p4_board_update_result *result)
{
    switch (result->status)
    {
    case P4_BOARD_UPDATE_BEGIN_FAILED:
        return "The C6 refused to start the update";
    case P4_BOARD_UPDATE_WRITE_REJECTED:
        return "The C6 rejected a part of the image";
    case P4_BOARD_UPDATE_BEGIN_UNKNOWN:
    case P4_BOARD_UPDATE_WRITE_UNKNOWN:
        return "The C6 stopped answering during the transfer";
    case P4_BOARD_UPDATE_BUDGET_EXPIRED:
        return "The update took too long";
    case P4_BOARD_UPDATE_END_COMMIT_UNKNOWN:
        return "The C6 did not confirm the complete image";
    case P4_BOARD_UPDATE_ACTIVATE_REJECTED:
    case P4_BOARD_UPDATE_ACTIVATE_UNKNOWN:
        return "The image is written, but the C6 did not confirm the switch to it";
    default:
        return result->begin_attempted ? "The update stopped before its end"
                                       : "The update did not start";
    }
}

/* Returns the finished job in seen, or 0 when nothing is known about it. The
 * resource owns a copy of the image and enforces its own time limit. */
static int c6_wait(struct P4WifiBase *radio, ULONG token, ULONG size,
                   struct p4_wifi_ota_observation *seen)
{
    const ULONG limit = (C6_TOTAL_US / 1000000UL + 60) * TICKS_PER_SECOND / 10;
    ULONG shown = 0, tick;

    for (tick = 0; tick < limit; ++tick)
    {
        enum p4_wifi_ota_job_state job = radio->ota_poll(radio, token, seen);

        if (job == P4_WIFI_OTA_JOB_DONE)
            return 1;
        if (job == P4_WIFI_OTA_JOB_INVALID)
            return 0;
        if (job != P4_WIFI_OTA_JOB_BUSY && seen->acknowledged_bytes / (size / 10 + 1) > shown)
        {
            shown = seen->acknowledged_bytes / (size / 10 + 1);
            printf("%lu%%\n", (unsigned long)shown * 10);
            fflush(stdout);
        }
        Delay(10);
    }
    return 0;
}

static int c6_write(struct P4WifiBase *radio, const UBYTE *image, ULONG size,
                    const char *version, int reboot)
{
    static struct p4_wifi_ota_observation seen;
    struct p4_wifi_ota_request job;
    ULONG token = 0;
    unsigned tick;
    int result = RETURN_FAIL;

    memset(&job, 0, sizeof(job));
    job.image = image;
    job.image_size = size;
    job.total_budget_us = C6_TOTAL_US;
    job.finish_reserve_us = C6_FINISH_US;
    job.max_call_us = C6_CALL_US;
    job.gates.image_checked = 1;
    job.gates.target_compatible = 1;
    job.gates.risk_accepted = 1;
    for (tick = 0; tick < 100 && !token; ++tick)
    {
        token = radio->ota_submit(radio, &job);
        if (!token)
            Delay(10);
    }
    if (!token)
    {
        fputs("The radio did not accept the update. Nothing written.\n", stderr);
        return RETURN_FAIL;
    }

    fputs("Writing. Wi-Fi and Bluetooth stay off until the board restarts.\n", stdout);
    fflush(stdout);
    if (!c6_wait(radio, token, size, &seen))
    {
        fputs("The result of the update is unknown\n", stderr);
        return RETURN_FAIL;
    }
    if (seen.result.status == P4_BOARD_UPDATE_WAIT_REBOOT)
    {
        printf("FLASHDEPLOY C6 INSTALLED %s\n", version);
        result = RETURN_OK;
    }
    else
        fprintf(stderr, "%s (status %d, C6 code %ld, %lu of %lu bytes)\n",
                c6_failure(&seen.result), (int)seen.result.status,
                (long)seen.result.callback_status,
                (unsigned long)seen.result.acknowledged_bytes, (unsigned long)size);
    radio->ota_discard(radio, token);
    if (!seen.result.begin_attempted)
        return result;
    if (!reboot)
    {
        fputs("Wait five seconds, then restart the board with C:Reboot COLD.\n", stdout);
        return result;
    }
    fputs("Restarting the board.\n", stdout);
    fflush(stdout);
    Delay(C6_BOOT_TICKS);
    SystemTagList("C:Reboot COLD", NULL);
    fputs("The restart failed\n", stderr);
    return RETURN_FAIL;
}

static int c6_install_image(const UBYTE *image, ULONG size, int accepted, int reboot)
{
    char project[P4FD_APP_DESC_TEXT_BYTES], version[P4FD_APP_DESC_TEXT_BYTES];
    struct P4WifiBase *radio;
    struct c6_state state;

    if (!p4fd_valid_image(image, size, P4FD_C6_LIMIT, P4FD_C6_CHIP_ID, hash_matches))
    {
        fputs("Invalid ESP32-C6 app image, checksum or SHA-256 digest\n", stderr);
        return RETURN_FAIL;
    }
    if (!p4fd_hosted_firmware(image, size, project, version))
    {
        fputs("Not an ESP-Hosted coprocessor image\n", stderr);
        return RETURN_FAIL;
    }
    radio = c6_open(&state);
    if (!radio)
        return RETURN_FAIL;
    if (state.chip != P4FD_C6_CHIP_ID)
    {
        fputs("The radio coprocessor is not an ESP32-C6\n", stderr);
        return RETURN_FAIL;
    }
    fputs("Installed: ", stdout);
    c6_print_version(state.version);
    printf("\nImage:     %s %s, %lu bytes\n", project, version, (unsigned long)size);
    if (!accepted)
    {
        fputs("Nothing written. If the new firmware does not start, only a serial\n"
              "connection to the ESP32-C6 can restore it, and that way is untested.\n"
              "Add " C6_ACCEPT " to install the image.\n", stdout);
        return RETURN_WARN;
    }
    return c6_write(radio, image, size, version, reboot);
}

static int c6_install(const char *path, int accepted, int reboot)
{
    ULONG size = 0;
    UBYTE *image = read_image(path, P4FD_C6_LIMIT, &size);
    int result = c6_install_image(image, size, accepted, reboot);

    free(image);
    return result;
}

static int c6_main(int argc, char **argv)
{
    struct c6_state state;

    if (argc == 3 && !strcmp(argv[2], "STATUS"))
    {
        if (!c6_open(&state))
            return RETURN_FAIL;
        fputs("FLASHDEPLOY C6 STATUS ", stdout);
        c6_print_version(state.version);
        printf(" %u %02x\n", (unsigned)state.chip, (unsigned)state.capabilities);
        return RETURN_OK;
    }
    if (argc >= 4 && argc <= 6 && !strcmp(argv[2], "INSTALL"))
    {
        int accepted = 0, reboot = 0, i;

        for (i = 4; i < argc; ++i)
        {
            if (!accepted && !strcmp(argv[i], C6_ACCEPT))
                accepted = 1;
            else if (accepted && !reboot && !strcmp(argv[i], "REBOOT"))
                reboot = 1;
            else
                break;
        }
        if (i == argc)
            return c6_install(argv[3], accepted, reboot);
    }
    fputs("Usage: FlashDeploy C6 STATUS | C6 INSTALL RAM:image [" C6_ACCEPT " [REBOOT]]\n", stderr);
    return RETURN_FAIL;
}

int main(int argc, char **argv)
{
    struct MsgPort *port = NULL;
    struct IOStdReq *io = NULL;
    const struct Resident *resident;
    APTR flash = NULL;
    int opened = 0;
    struct P4FlashDeployStatus status;
    UBYTE id[P4FD_ID_BYTES];
    int result = RETURN_FAIL;
    int install = argc == 3 && !strcmp(argv[1], "INSTALL");
    int inspect = argc == 2 && !strcmp(argv[1], "STATUS");
    int confirm = argc == 3 && !strcmp(argv[1], "CONFIRM") && decode_id(argv[2], id);

    if (argc >= 2 && !strcmp(argv[1], "C6"))
        return c6_main(argc, argv);
    if (!install && !inspect && !confirm)
    {
        fputs("Usage: FlashDeploy STATUS | INSTALL RAM:app | CONFIRM id |\n"
              "       C6 STATUS | C6 INSTALL RAM:image [" C6_ACCEPT " [REBOOT]]\n", stderr);
        return result;
    }
    resident = FindResident("flash.resource");
    if (resident && resident->rt_Type == NT_RESOURCE && resident->rt_Version >= FLASH_BOOT_API_VERSION)
        flash = OpenResource("flash.resource");
    else
    {
        /* Earlier cores exposed these commands through a device. */
        port = CreateMsgPort();
        io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(*io)) : NULL;
        opened = io && (!OpenDevice("p4bootctrl.device", 0, (struct IORequest *)io, 0) ||
                        !OpenDevice("flashdisk.device", 0, (struct IORequest *)io, 0));
    }
    if (flash || opened)
    {
        if (!request(flash, io, P4FD_STATUS, &status, sizeof(status)))
            fprintf(stderr, "Paired A/B flashing is unavailable on this system\n");
        else if (install)
        {
            struct P4FlashDeployImage image = {0};

            image.core = read_image(argv[2], P4FD_APP_LIMIT, &image.core_bytes);
            image.bsp = NULL;
            image.bsp_bytes = 0;
            if (!image.core || !p4fd_valid_image(image.core, image.core_bytes,
                                    P4FD_APP_LIMIT, P4FD_ESP_CHIP_ID, hash_matches))
                fprintf(stderr, "Invalid ESP32-P4 app image, checksum or SHA-256 digest\n");
            else if (!request(flash, io, P4FD_INSTALL, &image, sizeof(image)))
                fprintf(stderr, "Inactive slot write or verification failed\n");
            else
            {
                puts("FLASHDEPLOY INSTALLED");
                result = RETURN_OK;
            }
            free((void *)image.core);
        }
        else if (confirm && !request(flash, io, P4FD_CONFIRM, id, sizeof(id)))
            fprintf(stderr, "Booted image ID or trial state does not match\n");
        else if (request(flash, io, P4FD_STATUS, &status, sizeof(status)))
        {
            printf("FLASHDEPLOY STATUS %lu %lu ", (unsigned long)status.slot, (unsigned long)status.state);
            for (unsigned i = 0; i < sizeof(status.id); ++i)
                printf("%02x", (unsigned)status.id[i]);
            putchar('\n');
            result = RETURN_OK;
        }
        if (opened)
            CloseDevice((struct IORequest *)io);
    }
    else
        fprintf(stderr, "A/B boot control is unavailable\n");
    if (io)
        DeleteIORequest(io);
    if (port)
        DeleteMsgPort(port);
    return result;
}
