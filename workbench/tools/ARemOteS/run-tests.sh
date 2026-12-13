#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
# Portable and fake-native tests only. No target access.
set -eu
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cd "$src"
export PYTHONDONTWRITEBYTECODE=1 ASAN_OPTIONS=halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1
export PYTHONPATH="$src"
python3 tests/test_client.py
cc=${CC:-clang}
for level in 0 2; do
    flags="-std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -O$level -g"
    flags="$flags -fsanitize=address,undefined -fno-omit-frame-pointer -I. -Itests"
    "$cc" $flags protocol.c tests/test_protocol.c -o "$out/protocol"
    "$cc" $flags -DRD_SERVICE_TEST protocol.c service.c path.c tests/service_fake.c \
        tests/test_service.c -o "$out/service"
    "$cc" $flags -DRD_FILES_TEST path.c files_aros.c tests/test_files.c -o "$out/files"
    "$cc" $flags -DRD_SCREEN_HOST_TEST screen_aros.c tests/screen_test_fake.c \
        tests/screen_test.c -o "$out/screen"
    "$cc" $flags -DRD_SERVICE_TEST protocol.c service.c path.c stream.c \
        tests/service_fake.c tests/test_pipe_server.c -o "$out/pipe-server"
    "$out/protocol"
    "$out/service"
    "$out/files"
    "$out/screen"
    python3 tests/test_pipe_client.py "$out/pipe-server"
done
echo 'ARemOteS offline tests pass. Native devices are simulated.'
