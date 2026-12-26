#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
#
# Host tests of the parts of touchscreen.hidd that do not need AROS.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
run()
{
    name=$1
    shift
    ${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
        "$@" "tests/$name.c" -o "$out/$name"
    "$out/$name"
}
run policy_test touch_policy.c
run prefs_test touch_policy.c touch_prefs.c
run calib_test touch_calib.c touch_map.c
run input_test touch_input.c touch_track.c touch_map.c touch_policy.c
