#!/bin/bash
# Builds tests/test_btstack_le_disconnect.c with the real BTstack for the host, under ASan, and
# loses the link at each step of the HID service discovery (#1037). It needs the patched sources
# that build/build_btstack.sh leaves in build/tmp/btstack, so it runs after the Hub build in
# release.yml and not in the mock suite.
set -eu
REPO_ROOT=$(cd "$(dirname "$0")/.." && pwd)
BT="$REPO_ROOT/build/tmp/btstack"
[ -d "$BT/src" ] || { echo "FAIL: no BTstack in $BT, run build/compile_all.sh btstack first"; exit 1; }
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

SRCS=""
for f in ad_parser btstack_crypto btstack_hid_parser btstack_linked_list btstack_memory btstack_memory_pool \
         btstack_run_loop btstack_run_loop_base btstack_tlv btstack_util hci hci_cmd hci_dump hci_event \
         hci_event_builder l2cap l2cap_signaling ble/att_db ble/att_db_util ble/att_dispatch \
         ble/gatt_client ble/le_device_db_tlv btstack_tlv_none ble/sm ble/gatt-service/hids_host; do
    SRCS="$SRCS $BT/src/$f.c"
done
# shellcheck disable=SC2086
"${CC:-gcc}" -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$REPO_ROOT/payload/source/hub_btstack" -I"$BT/src" -I"$BT/3rd-party/micro-ecc" -I"$BT/3rd-party/rijndael" \
    -I"$BT/3rd-party/bluedroid/encoder/include" -I"$BT/3rd-party/bluedroid/decoder/include" -I"$BT/3rd-party/yxml" \
    -o "$WORK/t" "$REPO_ROOT/tests/test_btstack_le_disconnect.c" $SRCS \
    "$BT/3rd-party/micro-ecc/uECC.c" "$BT/3rd-party/rijndael/rijndael.c"

# The bug is an endless recursion: with an unlimited stack it would take all memory instead of failing
ulimit -s 8192
for mtu in 23 247; do
    for answers in -1 0 1 2 3 4 5 6 7 8 9 10 11; do
        ASAN_OPTIONS=detect_leaks=0 timeout -k 1 20 "$WORK/t" "$answers" "$mtu"
    done
done
echo "PASS: BLE links that end leave BTstack's GATT clients clean"
