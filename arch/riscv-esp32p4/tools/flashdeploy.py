#!/usr/bin/env python3
"""Deploy ESP32-P4 app images and ESP32-C6 radio firmware through SSH."""

import argparse
import hashlib
import re
import secrets
import struct
import subprocess
import tempfile
import time
import zlib
from pathlib import Path


APP_LIMIT = 0x500000
IMAGE_HEADER_BYTES = 24
SEGMENT_HEADER_BYTES = 8
MAX_SEGMENTS = 16
ESP32_P4_CHIP_ID = 18
C6_LIMIT = 0x180000
ESP32_C6_CHIP_ID = 13
APP_DESC_OFFSET = IMAGE_HEADER_BYTES + SEGMENT_HEADER_BYTES
APP_DESC_BYTES = 256
APP_DESC_MAGIC = 0xABCD5432
C6_ACCEPT = "ACCEPT-NO-RECOVERY"
# The board gives the update ten minutes, plus the lead-in and the restart.
C6_INSTALL_SECONDS = 720
SHA_BYTES = 32
PENDING = 1
VALID = 2
STATUS = re.compile(r"^FLASHDEPLOY STATUS ([01]) ([12]) ([0-9a-f]{64})$", re.MULTILINE)
C6_STATUS = re.compile(r"^FLASHDEPLOY C6 STATUS (\d+\.\d+\.\d+|unknown) (\d+) ([0-9a-f]{2})$", re.MULTILINE)


def image_bytes(path, limit):
    with path.open("rb") as source:
        data = source.read(limit + 1)
    if not data or len(data) > limit:
        raise ValueError(f"{path} is empty or exceeds {limit:,} bytes")
    return data


def validate_image(data, chip="ESP32-P4", chip_id=ESP32_P4_CHIP_ID, limit=APP_LIMIT):
    if (len(data) < IMAGE_HEADER_BYTES + SEGMENT_HEADER_BYTES + 1 + SHA_BYTES or
            len(data) > limit or data[0] != 0xE9 or not data[1] or
            data[1] > MAX_SEGMENTS or data[12:14] != struct.pack("<H", chip_id) or
            data[23] != 1):
        raise ValueError(f"Invalid {chip} image header, platform or appended SHA-256 flag")

    cursor = IMAGE_HEADER_BYTES
    checksum = 0xEF
    for _ in range(data[1]):
        if cursor + SEGMENT_HEADER_BYTES > len(data):
            raise ValueError(f"{chip} image has a truncated segment header")
        length = struct.unpack_from("<I", data, cursor + 4)[0]
        if not length or length > len(data) - cursor - SEGMENT_HEADER_BYTES:
            raise ValueError(f"{chip} image has an invalid segment length")
        cursor += SEGMENT_HEADER_BYTES
        for value in data[cursor:cursor + length]:
            checksum ^= value
        cursor += length

    image_end = (cursor + 1 + 15) & ~15
    if image_end > len(data) or not image_end or data[image_end - 1] != checksum:
        raise ValueError(f"{chip} image checksum does not match")
    if image_end + SHA_BYTES != len(data):
        raise ValueError(f"{chip} image length does not match its SHA-256 trailer")
    digest = data[image_end:]
    if hashlib.sha256(data[:image_end]).digest() != digest:
        raise ValueError(f"{chip} image SHA-256 digest does not match")
    return digest.hex()


def app_text(field):
    text = field.split(b"\0", 1)[0]
    if not text or len(text) == len(field) or any(not 0x21 <= value <= 0x7E for value in text):
        raise ValueError("ESP32-C6 image has no readable application description")
    return text.decode("ascii")


def validate_c6_image(data):
    """Return project and version of an ESP-Hosted coprocessor image."""
    validate_image(data, "ESP32-C6", ESP32_C6_CHIP_ID, C6_LIMIT)
    desc = data[APP_DESC_OFFSET:APP_DESC_OFFSET + APP_DESC_BYTES]
    if (struct.unpack_from("<I", data, IMAGE_HEADER_BYTES + 4)[0] < APP_DESC_BYTES or
            struct.unpack_from("<I", desc)[0] != APP_DESC_MAGIC):
        raise ValueError("ESP32-C6 image has no application description")
    version, project = app_text(desc[16:48]), app_text(desc[48:80])
    if not project.startswith("eh_cp_") and project != "network_adapter":
        raise ValueError(f"{project} is not an ESP-Hosted coprocessor image")
    return project, version


def atomic_write(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as output:
        temporary = Path(output.name)
    try:
        temporary.write_bytes(data)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def seed_otadata():
    """Initial A selection for a separately provisioned combined image."""
    record = bytearray(b"\xff" * 0x2000)
    struct.pack_into("<I", record, 0, 1)
    struct.pack_into("<II", record, 24, VALID, zlib.crc32(record[:4], 0xffffffff))
    return record


def parse_status(result):
    match = STATUS.search(result.stdout) if result.returncode == 0 else None
    if match is None:
        return None
    return int(match[1]), int(match[2]), match[3]


class Board:
    """Commands and uploads over SSH."""

    def __init__(self, args):
        self.host = args.host
        self.options = ["-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
                        "-o", "ControlPath=none", "-o", "ConnectTimeout=10",
                        "-o", "ServerAliveInterval=10", "-o", f"Port={args.port}"]
        if args.identity:
            self.options += ["-o", "IdentitiesOnly=yes", "-i", str(args.identity)]
        if args.known_hosts:
            self.options += ["-o", f"UserKnownHostsFile={args.known_hosts}"]

    def command(self, text, timeout=12):
        return subprocess.run(["ssh", "-T", *self.options, self.host, text],
                              stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=timeout)

    def upload(self, data, name):
        # Upload the exact bytes that passed validation, even if a concurrent
        # build replaces the original file during this deployment.
        with tempfile.TemporaryDirectory(prefix="aros-flashdeploy-") as directory:
            staged = Path(directory) / "app.bin"
            staged.write_bytes(data)
            upload_timeout = max(180, 60 + (len(data) + 1023) // 1024)
            upload = ["scp", "-s", *self.options, str(staged), f"{self.host}:{name}"]
            for attempt in range(4):
                try:
                    subprocess.run(upload, check=True, timeout=upload_timeout)
                    break
                except subprocess.CalledProcessError as error:
                    if error.returncode != 255 or attempt == 3:
                        raise
                    time.sleep(3)

    def delete(self, name):
        try:
            self.command(f"C:Delete {name} QUIET")
        except subprocess.TimeoutExpired:
            pass


def deploy(args, app):
    app_data = image_bytes(app, APP_LIMIT)
    ident = validate_image(app_data)
    board = Board(args)
    command = board.command

    current = parse_status(command("C:FlashDeploy STATUS"))
    if current is None or current[1] != VALID:
        raise RuntimeError("The board must have FlashDeploy and a confirmed A/B boot")
    active = current[0]
    if current[2] == ident:
        print(f"Image {ident} already confirmed in slot {'AB'[active]}.")
        return

    nonce = secrets.token_hex(8)
    app_name = f"RAM:FlashDeploy-{nonce}.app"
    print(f"Staging {ident} for slot {'AB'[1 - active]}.", flush=True)
    try:
        board.upload(app_data, app_name)
        installed = command(f"C:FlashDeploy INSTALL {app_name}", timeout=900)
        if installed.returncode or "FLASHDEPLOY INSTALLED" not in installed.stdout.splitlines():
            raise RuntimeError(installed.stderr.strip() or installed.stdout.strip() or "Install failed")

        print("Inactive app verified. Requesting the trial boot over SSH.", flush=True)
        try:
            reboot = command("C:Reboot COLD")
        except subprocess.TimeoutExpired:
            pass
        else:
            if reboot.returncode not in (0, 255):
                raise RuntimeError(reboot.stdout.strip() or "SSH reboot failed")

        deadline = time.monotonic() + 150
        while time.monotonic() < deadline:
            try:
                status = parse_status(command("C:FlashDeploy STATUS"))
                if status == (1 - active, PENDING, ident):
                    status = parse_status(command(f"C:FlashDeploy CONFIRM {ident}"))
                if status == (1 - active, VALID, ident):
                    print(f"Confirmed {ident} in slot {'AB'[1 - active]}.")
                    return
            except subprocess.TimeoutExpired:
                pass
            time.sleep(2)
        raise RuntimeError("Trial boot was not confirmed. Inspect the active slot before retrying.")
    finally:
        board.delete(app_name)


def release_number(version):
    """The number the C6 reports for an image, or None for a development build."""
    match = re.fullmatch(r"v?(\d+\.\d+\.\d+)", version)
    return match[1] if match else None


def parse_c6_status(result):
    match = C6_STATUS.search(result.stdout) if result.returncode == 0 else None
    return match[1] if match else None


def deploy_c6(args, image):
    data = image_bytes(image, C6_LIMIT)
    project, version = validate_c6_image(data)
    expected = release_number(version)
    board = Board(args)
    installed = parse_c6_status(board.command("C:FlashDeploy C6 STATUS", timeout=40))
    if installed is None:
        raise RuntimeError("The board cannot update its ESP32-C6, or the radio is not ready")
    print(f"ESP32-C6 firmware {installed}. Image {project} {version}, {len(data):,} bytes.", flush=True)
    if not args.accept_no_recovery:
        raise RuntimeError("Nothing sent. If the new firmware does not start, only a serial connection "
                           "to the ESP32-C6 can restore it, and that way is untested. "
                           "Add --accept-no-recovery to install the image.")

    name = f"RAM:FlashDeploy-{secrets.token_hex(8)}.c6"
    confirmed = False
    try:
        board.upload(data, name)
        print("Installing. Wi-Fi and Bluetooth of the board stay off until it restarts.", flush=True)
        try:
            result = board.command(f"C:FlashDeploy C6 INSTALL {name} {C6_ACCEPT} REBOOT",
                                   timeout=C6_INSTALL_SECONDS)
        except subprocess.TimeoutExpired:
            print("No answer from the board. Waiting for its restart.", flush=True)
        else:
            confirmed = f"FLASHDEPLOY C6 INSTALLED {version}" in result.stdout.splitlines()
            # 255 is the lost connection: expected on the restart, and earlier
            # when the board is reached over the Wi-Fi that the update stops.
            if not confirmed and (result.returncode != 255 or
                                  "Restarting the board." in result.stdout):
                raise RuntimeError(result.stderr.strip() or result.stdout.strip() or "Install failed")

        # Over Wi-Fi the connection breaks at the start of the transfer.
        deadline = time.monotonic() + (150 if confirmed else C6_INSTALL_SECONDS)
        while time.monotonic() < deadline:
            time.sleep(2)
            try:
                running = parse_c6_status(board.command("C:FlashDeploy C6 STATUS", timeout=40))
            except subprocess.TimeoutExpired:
                continue
            if running is None:
                continue
            if expected and running not in (expected, "unknown"):
                raise RuntimeError(f"The ESP32-C6 runs firmware {running}, not {expected}")
            if confirmed:
                print(f"Update installed. The ESP32-C6 reports firmware {running}.")
                return
            if running == expected != installed:
                print(f"The ESP32-C6 reports firmware {running}. The board's own report was lost.")
                return
            raise RuntimeError(f"The board's report was lost. The ESP32-C6 reports firmware {running}, "
                               f"before the update it was {installed}. Whether the new image runs is unknown.")
        raise RuntimeError("The ESP32-C6 did not report back after the update")
    finally:
        board.delete(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    seed = commands.add_parser("seed-otadata", help="make initial slot A metadata for USB provisioning")
    seed.add_argument("output", type=Path)
    flash = commands.add_parser("deploy", help="install and confirm the inactive app over SSH")
    radio = commands.add_parser("deploy-c6", help="update the ESP32-C6 radio firmware over SSH, preferably Ethernet")
    for command in (flash, radio):
        command.add_argument("host")
        command.add_argument("app", type=Path)
        command.add_argument("--identity", type=Path)
        command.add_argument("--known-hosts", type=Path)
        command.add_argument("--port", type=int, default=22)
    radio.add_argument("--accept-no-recovery", action="store_true",
                       help="install although no way to restore a broken ESP32-C6 has been tested")
    args = parser.parse_args()

    try:
        if args.command == "seed-otadata":
            atomic_write(args.output, seed_otadata())
        else:
            if not re.fullmatch(r"(?:[\w][\w.-]*@)?[A-Za-z0-9][A-Za-z0-9.-]*", args.host):
                parser.error("expected an SSH alias or user@hostname")
            if not 1 <= args.port <= 65535:
                parser.error("invalid SSH port")
            if args.command == "deploy":
                deploy(args, args.app)
            else:
                deploy_c6(args, args.app)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"FlashDeploy: {error}\n")


if __name__ == "__main__":
    main()
