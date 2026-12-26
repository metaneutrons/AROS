"""Host-side coverage for FlashDeploy images, trial confirmation and C6 updates."""

import hashlib
import importlib.util
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch


SPEC = importlib.util.spec_from_file_location(
    "flashdeploy", Path(__file__).resolve().parents[1] / "flashdeploy.py")
FLASH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FLASH)


def app_image(chip_id=FLASH.ESP32_P4_CHIP_ID, payload=b"combined app"):
    header = bytearray(FLASH.IMAGE_HEADER_BYTES)
    header[0] = 0xE9
    header[1] = 1
    header[12:14] = struct.pack("<H", chip_id)
    header[23] = 1
    segment = struct.pack("<II", 0x40000000, len(payload)) + payload
    body = bytes(header) + segment
    checksum = 0xEF
    for value in payload:
        checksum ^= value
    image_end = (len(body) + 1 + 15) & ~15
    image = body + bytes(image_end - len(body) - 1) + bytes([checksum])
    return image + hashlib.sha256(image).digest()


def c6_image(version=b"v3.1.0", project=b"eh_cp_wifi_sta", magic=FLASH.APP_DESC_MAGIC):
    desc = struct.pack("<I12x32s32s", magic, version, project)
    return app_image(FLASH.ESP32_C6_CHIP_ID, desc.ljust(FLASH.APP_DESC_BYTES, b"\0") + b"code" * 9)


# Runs the checks of the AROS program and leaves the digest to the caller.
C_CHECK = r"""
#include <stdio.h>
#include <stdlib.h>
#include "flashdeploy_image.h"

static size_t hashed;

static int note_hash(const uint8_t *bytes, size_t size, const uint8_t *expected)
{
    (void)bytes;
    (void)expected;
    hashed = size;
    return 1;
}

int main(int argc, char **argv)
{
    char project[P4FD_APP_DESC_TEXT_BYTES] = "", version[P4FD_APP_DESC_TEXT_BYTES] = "";
    FILE *file = fopen(argv[1], "rb");
    size_t limit = strtoul(argv[3], NULL, 0), size;
    /* Exact allocation, so that the sanitizer sees every overread. */
    uint8_t *data, *image;
    int valid, hosted = 0;

    (void)argc;
    data = malloc(limit + 1u);
    size = fread(data, 1u, limit + 1u, file);
    fclose(file);
    image = malloc(size ? size : 1u);
    memcpy(image, data, size);
    valid = p4fd_valid_image(image, size, limit, (uint16_t)atoi(argv[2]), note_hash);
    if (valid)
        hosted = p4fd_hosted_firmware(image, size, project, version);
    printf("%d %lu %d %s %s\n", valid, (unsigned long)hashed, hosted,
           hosted ? project : "-", hosted ? version : "-");
    free(image);
    free(data);
    return 0;
}
"""


class FlashDeployTests(unittest.TestCase):
    def test_seed_matches_esp_idf_record(self):
        record = FLASH.seed_otadata()
        self.assertEqual(len(record), 8192)
        self.assertEqual(record[:4], b"\x01\0\0\0")
        self.assertEqual(record[24:32], b"\x02\0\0\0\x9a\x98\x43\x47")
        self.assertTrue(all(byte == 0xff for byte in record[32:]))

    def test_tampered_image_rejected_before_ssh(self):
        image = app_image()
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / "app.bin"
            app.write_bytes(image[:-1] + bytes([image[-1] ^ 1]))
            with patch.object(FLASH.subprocess, "run") as run:
                with self.assertRaisesRegex(ValueError, "SHA-256"):
                    FLASH.deploy(None, app)
                run.assert_not_called()

    def test_only_the_expected_pending_slot_is_confirmed(self):
        image = app_image()
        ident = FLASH.validate_image(image)
        other = "1" * 64
        statuses = iter(((0, 2, other), (1, 1, other), (0, 2, other), (1, 1, ident)))
        commands = []
        uploads = []

        def ssh(argv, **kwargs):
            if argv[0] == "scp":
                uploads.append(argv[-1])
                if len(uploads) == 1:
                    raise subprocess.CalledProcessError(255, argv)
                return subprocess.CompletedProcess(argv, 0)
            command = argv[-1]
            commands.append(command)
            if command == "C:FlashDeploy STATUS":
                output = "FLASHDEPLOY STATUS {} {} {}\n".format(*next(statuses))
            elif command.startswith("C:FlashDeploy INSTALL "):
                output = "FLASHDEPLOY INSTALLED\n"
            elif command == "C:Reboot COLD":
                return subprocess.CompletedProcess(argv, 255, "", "")
            elif command == f"C:FlashDeploy CONFIRM {ident}":
                output = f"FLASHDEPLOY STATUS 1 2 {ident}\n"
            else:
                output = ""
            return subprocess.CompletedProcess(argv, 0, output, "")

        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / "app.bin"
            app.write_bytes(image)
            args = SimpleNamespace(host="p4", port=22, identity=None, known_hosts=None)
            with patch.object(FLASH.subprocess, "run", side_effect=ssh), patch.object(FLASH.time, "sleep"):
                FLASH.deploy(args, app)
        self.assertEqual(len(uploads), 2)
        self.assertEqual(uploads[0], uploads[1])
        self.assertTrue(uploads[0].endswith(".app"))
        install = next(command for command in commands if command.startswith("C:FlashDeploy INSTALL "))
        self.assertEqual(len(install.split()), 3)
        self.assertEqual(commands[-2], f"C:FlashDeploy CONFIRM {ident}")
        self.assertEqual(commands.count(f"C:FlashDeploy CONFIRM {ident}"), 1)
        self.assertFalse(any(command == f"C:FlashDeploy CONFIRM {other}" for command in commands))

    def test_rejects_non_p4_app_image(self):
        image = bytearray(app_image())
        image[12] = 0
        with self.assertRaisesRegex(ValueError, "platform"):
            FLASH.validate_image(image)

    def test_c6_image_checks(self):
        self.assertEqual(FLASH.validate_c6_image(c6_image()), ("eh_cp_wifi_sta", "v3.1.0"))
        for image, message in ((app_image(), "platform"),
                               (c6_image(project=b"hello_world"), "not an ESP-Hosted"),
                               (c6_image(magic=0), "no application description"),
                               (c6_image(version=b""), "readable"),
                               (c6_image(version=b"v" * 32), "readable")):
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                FLASH.validate_c6_image(image)
        with self.assertRaisesRegex(ValueError, "platform"):
            FLASH.validate_image(c6_image())

    @unittest.skipUnless(shutil.which("cc"), "needs a C compiler")
    def test_board_program_agrees_with_the_helper(self):
        good = c6_image()
        cases = [good, app_image(), c6_image(project=b"hello_world"), c6_image(project=b"network_adapter"),
                 c6_image(magic=0), c6_image(version=b""), c6_image(version=b"v" * 32), b"", good[:20], good[:-1], good + b"\0"]
        for offset in (0, 1, 12, 13, 23, 28, 29, 30, 31, len(good) - 33):
            for value in (0, 1, 17, 0xFF):
                changed = bytearray(good)
                changed[offset] = value
                changed[-32:] = hashlib.sha256(changed[:-32]).digest()
                cases.append(bytes(changed))
        real = os.environ.get("P4_C6_TEST_IMAGE")
        if real:
            cases.append(Path(real).read_bytes())
        with tempfile.TemporaryDirectory() as directory:
            source, program, image = (Path(directory) / name for name in ("check.c", "check", "image"))
            source.write_text(C_CHECK)
            # The protocol header needs this AROS header for the board commands only.
            (Path(directory) / "resources").mkdir()
            (Path(directory) / "resources/flash.h").touch()
            subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined",
                            "-I", directory, "-I", str(Path(FLASH.__file__).parent), str(source), "-o", str(program)], check=True)
            for number, data in enumerate(cases):
                image.write_bytes(data)
                output = subprocess.run([program, image, str(FLASH.ESP32_C6_CHIP_ID), str(FLASH.C6_LIMIT)],
                                        check=True, capture_output=True, text=True).stdout.split()
                try:
                    expected = FLASH.validate_c6_image(data)
                except ValueError:
                    expected = None
                with self.subTest(case=number, output=output):
                    if expected:
                        self.assertEqual(output, ["1", str(len(data) - 32), "1", *expected])
                    else:
                        self.assertNotEqual(output[2], "1")

    def run_c6(self, statuses, install, accept=True, version=b"v3.1.0"):
        """Deploy version. statuses: answers to C6 STATUS, install: the result of INSTALL."""
        answers, commands, uploads = iter(statuses), [], []

        def ssh(argv, **kwargs):
            if argv[0] == "scp":
                uploads.append(argv[-1])
                return subprocess.CompletedProcess(argv, 0)
            commands.append(argv[-1])
            if argv[-1] == "C:FlashDeploy C6 STATUS":
                running = next(answers)
                if running is None:
                    return subprocess.CompletedProcess(argv, 255, "", "")
                return subprocess.CompletedProcess(argv, 0, f"FLASHDEPLOY C6 STATUS {running} 13 0d\n", "")
            if " INSTALL " in argv[-1]:
                if install is None:
                    raise subprocess.TimeoutExpired(argv, 1)
                return subprocess.CompletedProcess(argv, *install)
            return subprocess.CompletedProcess(argv, 0, "", "")

        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory) / "c6.bin"
            app.write_bytes(c6_image(version=version))
            args = SimpleNamespace(host="p4", port=22, identity=None, known_hosts=None, accept_no_recovery=accept)
            error = None
            with patch.object(FLASH.subprocess, "run", side_effect=ssh), patch.object(FLASH.time, "sleep"), \
                    patch("builtins.print"):
                try:
                    FLASH.deploy_c6(args, app)
                except RuntimeError as caught:
                    error = str(caught)
        return error, commands, uploads

    def test_c6_needs_the_explicit_confirmation(self):
        error, commands, uploads = self.run_c6(["3.0.0"], None, accept=False)
        self.assertIn("--accept-no-recovery", error)
        self.assertEqual((commands, uploads), (["C:FlashDeploy C6 STATUS"], []))

    def test_c6_update(self):
        done = (255, "FLASHDEPLOY C6 INSTALLED v3.1.0\nRestarting the board.\n", "")
        error, commands, uploads = self.run_c6(["3.0.0", None, "3.1.0"], done)
        self.assertIsNone(error)
        self.assertEqual(len(uploads), 1)
        installs = [command for command in commands if " INSTALL " in command]
        self.assertEqual(len(installs), 1)
        self.assertTrue(installs[0].endswith(" ACCEPT-NO-RECOVERY REBOOT"))

    def test_c6_outcomes_are_not_overstated(self):
        failed = (255, "Restarting the board.\n", "The C6 rejected a part of the image\n")
        lost = (255, "Writing.\n", "")
        done = (255, "FLASHDEPLOY C6 INSTALLED v3.1.0\nRestarting the board.\n", "")
        for statuses, install, message in (
                (["3.0.0"], failed, "rejected a part"),
                (["3.0.0"], (20, "", "Nothing written"), "Nothing written"),
                (["3.0.0", None, "3.1.0"], lost, None),
                (["3.0.0", None, "3.1.0"], None, None),
                (["3.0.0", None, "3.0.0"], lost, "runs firmware 3.0.0"),
                (["3.0.0", None, "3.0.0"], done, "runs firmware 3.0.0"),
                (["3.1.0", None, "3.1.0"], lost, "unknown"),
                (["3.1.0", None, "3.1.0"], done, None)):
            with self.subTest(statuses=statuses, install=install):
                error, commands, _ = self.run_c6(statuses, install)
                if message is None:
                    self.assertIsNone(error)
                else:
                    self.assertIn(message, error)
                self.assertEqual(sum(" INSTALL " in command for command in commands), 1)

    def test_c6_development_build(self):
        """The image version is free text. Only a release number can be compared."""
        done = (255, "FLASHDEPLOY C6 INSTALLED 54aafd0-dirty\nRestarting the board.\n", "")
        for install, message in ((done, None), ((255, "", ""), "unknown")):
            error, _, _ = self.run_c6(["3.0.0", "3.1.0"], install, version=b"54aafd0-dirty")
            self.assertEqual(error is None, message is None)
            self.assertIn(message or "", error or "")


if __name__ == "__main__":
    unittest.main()
