# The Hub's own programs instead of host builds: sourced by tests/run_mock_suite.sh when
# SUITE_MIPS=1, before the test groups. build/compile_all.sh hub must have built payload/bin.
#
# The programs run under user-mode QEMU (qemu-user-static) with the C library of the Hub's root
# file system (build/build_rootfs6.sh takes the same files): big-endian, 32 bit, uClibc-ng, 64-bit
# time. Only the tests of MIPS_TESTS run, as their line in tests/suite.d says: a Python test on
# payload/bin (HARMONY_TEST_BIN_DIR, tests/hub_harness.py), a C test built with the Hub's compiler
# and the optimisation of the Hub's programs. Another list:
# SUITE_MIPS_TESTS="test_icon_pack test_config_unreadable.py".
#
# What cannot run here:
# - a test that needs a build of its own (-D options, HARMONY_TEST_* settings, /api/test routes):
#   these are the programs of a release;
# - a C test with --wrap on open, stat, statvfs or fopen: uClibc-ng has them as open64, stat64...;
# - socket timeouts: QEMU 8.2 refuses SO_RCVTIMEO and SO_SNDTIMEO with 64-bit time;
# - the amount of memory (sysinfo): QEMU gives a wrong number;
# - speed and the real hardware: QEMU says nothing about them.
#
# Each test is here for something a build for the CI machine cannot show:
MIPS_LIST=(
    # hub_daemon: threads, sockets, files and signals of uClibc-ng
    test_hub_clean_stop.py      # start, stop on SIGTERM, start again with what was saved
    test_config_unreadable.py   # reads the configuration, keeps a damaged file aside
    test_ir_table_daemon.py     # the infrared table file is mapped: a code of a protocol only it knows
    test_config_safe_writes.py  # writes it, also when the flash is full (EFBIG from the C library)
    test_backup_bundle_all.py   # backup and restore of every section, the largest JSON it handles
    # hub_util and hub_fetch
    test_release_signature.py   # a published release against the release key: Ed25519, SHA-256
    test_tls_fetch.py           # HTTPS with the BearSSL library of the Hub, cut to the functions used
                                # (not its Tunnel tests: they need builds of their own)
    # C tests: byte order, 32-bit sizes, alignment
    test_ota_verify             # Ed25519 (64-bit sums on 32 bit), SHA-256, damaged signatures
    test_flash_image            # the kernel image's header and checksums, before a flash write
    test_icon_pack              # little-endian file fields read on a big-endian CPU
    test_ir_encoder             # infrared bit streams
    test_rf_frame_fields        # the fields of the RF frames
    test_rf_frame_fuzz          # broken RF frames: reads past the end, wrong alignment
    test_mdns_packet            # mDNS packets, network byte order
    test_timezone_db            # the time zone rules uClibc-ng takes
    hub_cover_test              # JPEG decode, palette PNG encoder, and SHA-256 on 32-bit big-endian MIPS
)
MIPS_TESTS="${SUITE_MIPS_TESTS:-${MIPS_LIST[*]}}"
MIPS_TC="$REPO_ROOT/build/toolchains/mips32--uclibc--stable-2026.08-1"
MIPS_CC="$MIPS_TC/bin/mips-buildroot-linux-uclibc-gcc"
MIPS_LIB="$MIPS_TC/mips-buildroot-linux-uclibc/sysroot/lib"
MIPS_DIR="$REPO_ROOT/build/tmp/test_mips"
MIPS_ROOT="$MIPS_DIR/root"
MIPS_RAN=" "
MIPS_QEMU=$(command -v qemu-mips-static) || { echo "[-] qemu-mips-static not found (apt-get install qemu-user-static)"; exit 1; }
[ -x "$MIPS_CC" ] || { echo "[-] $MIPS_CC not found (docs/FIRST_INSTALL_HUB.md)"; exit 1; }
# these are no test builds: as root, what they do to a Hub could change this computer
[ "$(id -u)" != 0 ] || { echo "[-] SUITE_MIPS=1 does not run as root: these are the Hub's real programs"; exit 1; }

# mips_program <program> <file>: <file> runs <program> under QEMU, so a test starts it like any other
mips_program() {
    printf '#!/bin/sh\nexec "%s" -L "%s" "%s" "$@"\n' "$MIPS_QEMU" "$MIPS_ROOT" "$1" > "$2"
    chmod +x "$2"
}

rm -rf "$MIPS_DIR"
mkdir -p "$MIPS_DIR/bin" "$MIPS_ROOT/lib" "$MIPS_ROOT$BUILD_DIR"
cp -a "$MIPS_LIB"/ld-uClibc* "$MIPS_LIB"/libuClibc-*.so "$MIPS_LIB"/libc.so.[01] "$MIPS_LIB/libgcc_s.so.1" "$MIPS_ROOT/lib/"
cp "$REPO_ROOT/payload/lib/libbearssl.so.0" "$MIPS_ROOT/lib/" # hub_fetch's; on a Hub in /data/harmony/lib
# At the same path in the root of the MIPS programs as the host's own: one LD_PRELOAD serves both a
# program and the shell commands it runs
"$MIPS_CC" -Wall -Wno-nonnull-compare -O2 -fPIC -shared "$SCRIPT_DIR/mock_hardware/mock_hardware.c" \
    -o "$MIPS_ROOT$BUILD_DIR/libmock_hardware.so"
for mips_name in hub_daemon hub_fetch hub_rf hub_util; do
    [ -x "$REPO_ROOT/payload/bin/$mips_name" ] || { echo "[-] payload/bin/$mips_name not found (build/compile_all.sh hub)"; exit 1; }
    mips_program "$REPO_ROOT/payload/bin/$mips_name" "$MIPS_DIR/bin/$mips_name"
done
export HARMONY_TEST_BIN_DIR="$MIPS_DIR/bin"

# mips_listed <test>: in the list, and noted as run
mips_listed() {
    case " $MIPS_TESTS " in *" $1 "*) MIPS_RAN="$MIPS_RAN$1 " ;; *) return 1 ;; esac
}

python3() {
    local name
    name=$(basename "${1:-}")
    # a helper, or a test file that prepares files for a C test: as it is
    case "$name ${2:-}" in *" --fixture") command python3 "$@"; return ;; test_*.py" "*) ;; *) command python3 "$@"; return ;; esac
    mips_listed "$name" || return 0
    echo "[-] MIPS: $name"
    timeout 120 python3 "$@" || { echo "[-] FAILED on the Hub's MIPS programs (payload/bin): $name, exit status $?"; return 1; }
}
node() { :; }
sh() { case "${1:-}" in */test_*|*/build_bearssl_host.sh) ;; *) command sh "$@" ;; esac; }

# The program a C test builds is a script: the MIPS build under QEMU, or nothing for a test not listed
build_test() {
    local arg out="" want="" lto=-flto args=()
    for arg in "$@"; do
        if [ "$want" = -o ]; then out=$arg; want=""; continue; fi
        case "$arg" in
            -o) want=-o ;;
            -fsanitize*|-fno-sanitize*|-static-libasan) ;; # not in this toolchain
            -Wl,--wrap=*) lto=""; args+=("$arg") ;; # with -flto a call inside the program is not wrapped
            *) args+=("$arg") ;;
        esac
    done
    if ! mips_listed "$(basename "$out")"; then
        printf '#!/bin/sh\n' > "$out"
        chmod +x "$out"
        return 0
    fi
    echo "[-] MIPS: $(basename "$out")"
    # as build/compile_all.sh; after the test's own -O2, so these win. _GNU_SOURCE: a test's -include
    # comes before the one in the sources, and glibc declares more without it
    "$MIPS_CC" -D_GNU_SOURCE= -Werror=implicit-function-declaration "${args[@]}" -Os $lto -ffunction-sections -fdata-sections \
        -Wl,--gc-sections -no-pie -Wl,-z,max-page-size=4096 -o "$out.mips" ||
        { echo "[-] $(basename "$out") did not compile for the Hub (gcc error above)"; exit 1; }
    mips_program "$out.mips" "$out"
    sed -i 's/^exec //' "$out"
    printf 'rc=$?\n[ $rc = 0 ] || echo "[-] FAILED as a MIPS program: %s, exit status $rc"\nexit $rc\n' "$(basename "$out")" >> "$out"
}

# At the end: a listed test that no file of tests/suite.d runs any more must not pass unseen
mips_check_all_ran() {
    local name
    for name in $MIPS_TESTS; do
        case "$MIPS_RAN" in *" $name "*) ;; *) echo "[-] tests/mips.sh lists $name, but no test group runs it"; exit 1 ;; esac
    done
}
