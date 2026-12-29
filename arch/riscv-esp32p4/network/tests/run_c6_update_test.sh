#!/bin/sh
# Optional argument: a real C6 application image to transfer in the model.
set -eu

network_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test_dir="$network_dir/tests"
tmpdir=$(mktemp -d "${TMPDIR:-/tmp}/c6-update.XXXXXX")
trap 'command rm -rf "$tmpdir"' EXIT HUP INT TERM

cc -std=c99 -Wall -Wextra -Werror -pedantic \
    -I "$network_dir" \
    "$test_dir/c6_update_test.c" \
    "$network_dir/../boardtool/update.c" \
    "$network_dir/hosted_ota.c" \
    "$network_dir/hosted_rpc.c" \
    "$network_dir/hosted_init.c" \
    "$network_dir/hosted_config.c" \
    "$network_dir/hosted_wire.c" \
    -o "$tmpdir/c6_update_test"

"$tmpdir/c6_update_test" "$@"
