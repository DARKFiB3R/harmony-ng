#!/bin/bash
# Build the root file system of the Linux 6.18 Hub system: an XZ squashfs for the root partition
# (mtd "root": 3.625 MB on the U-Boot-NG layout, 4 MB on the stock one; it must fit both). Run in
# WSL/Linux after build_kernel6.sh and the dynamic builds:
#
#   sh build/compile_all.sh util                      hub_util (system tool: usbhid, mfg skin)
#   bash build/build_busybox.sh mips
#   bash build/build_minimal_dropbear.sh
#   bash build/build_wpa_supplicant.sh
#   bash build/build_bluez_tools.sh
#   bash build/build_e2fsprogs.sh
#
# The kernel's init (build/kernel6/init.c) mounts it as the lower layer under the data partition
# (overlayfs), so the stock layout (/data/harmony, /etc, /home/root) comes from the data partition
# as on the stock kernel, and Harmony-NG installs and updates there as before. This image holds the
# system: shared uClibc-ng, BusyBox, dropbear, wpa_supplicant, the BlueZ tools, the kernel modules
# and the boot scripts. Not in it: the CSR8811 PSKEY files (stock firmware; /lib/firmware points
# to /kernel6/firmware in the data partition, put there by tools/install_kernel6.py), and the
# drivers of build/kernel6/packages.list, which the Hub downloads on demand (kernel module
# packages, docs/KERNEL_PACKAGES.md): USB storage (with mke2fs) and USB Wi-Fi (with firmware).
#
# Output: $OUT/harmony-hub-rootfs.sqfs (fails over 0x3a0000 bytes). Installed by tools/install_kernel6.py
# --rootfs (the fallback boot writes it: build/kernel6/rc.sh).
#         $OUT/harmony-hub-pro-rootfs.sqfs, the same for a Hub Pro 2400: with NBD, without the drivers
#         for USB adapters. update.sh and the install tools take it by the factory skin (115).
#         $OUT/kpkg/<name>.tar.gz, the kernel module packages of this kernel build (published with
#         the images: scripts/publish_ota.py kernel6/pkg/<name>.tar.gz).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
SRC="$REPO_ROOT/build/kernel6"
OUT="${OUT:-$REPO_ROOT/build/output/kernel6}"
DYN="$REPO_ROOT/build/output/kernel6/bin"   # system tools (busybox, dropbear, wpa_supplicant, BlueZ)
HNG="$REPO_ROOT/payload/bin"                # Harmony-NG binaries (hub_util)
TC_ROOT=""
for t in "$REPO_ROOT/build/toolchains"/mips32--uclibc--stable-2026.08-1; do
    [ -d "$t/bin" ] && { TC_ROOT="$t"; break; }
done
SYSROOT="${TC_ROOT}/mips-buildroot-linux-uclibc/sysroot"
CROSS="${TC_ROOT}/bin/mips-buildroot-linux-uclibc-"
BB_BUILD="$REPO_ROOT/build/tmp/busybox-1.36.1-mips"
# the U-Boot-NG layout's root partition (0x3a0000), smaller than the stock 0x400000: one image
# for both layouts (payload/source/ubootng.h UBOOTNG_ROOT_SIZE; init refuses a root that is larger)
ROOT_SIZE=$((0x3a0000))
STAGE="${STAGE:-$HOME/kbuild6/rootfs}"

# Reproducible images: every time stamp in them is SOURCE_DATE_EPOCH (the caller may set it),
# else the time of the last commit that changed the Hub system's sources. Two builds of the same
# sources in the same build folder (WORK, STAGE) are then the same bytes, and install_kernel6.py /
# deploy_hub.py (which compare the Hub's partitions with these images) write nothing when only the
# build time would differ. Not reached: the same bytes from another folder or compiler (the vDSO's
# debug information and the modules hold the folder; the kernel banner the compiler version). The
# root image also holds hub_util, whose build day comes from the same commits (build/compile_all.sh
# UTIL_DATE).
if [ -z "${SOURCE_DATE_EPOCH:-}" ]; then
    SOURCE_DATE_EPOCH="$(git -C "$REPO_ROOT" log -1 --format=%ct -- build/kernel6 build/build_kernel6.sh \
        build/build_rootfs6.sh payload/scripts/update.sh 2>/dev/null || true)"
    if [ -z "$SOURCE_DATE_EPOCH" ]; then
        SOURCE_DATE_EPOCH="$(date +%s)"
        echo "[!] git gave no commit time: the image time stamps are the build time" >&2
    fi
    [ "$(git -C "$REPO_ROOT" rev-parse --is-shallow-repository 2>/dev/null)" != true ] ||
        echo "[!] Shallow clone: the image time stamps are HEAD's, not the sources' last change" >&2
fi
export SOURCE_DATE_EPOCH
# mksquashfs (squashfs-tools 4.4 and later) takes the file and image times from it
# the modes of the files made here do not depend on the builder's umask
umask 022

if [ -n "${HOST_TOOLS:-}" ]; then
    export PATH="$HOST_TOOLS/usr/bin:$PATH"
fi
command -v mksquashfs >/dev/null || { echo "Error: mksquashfs not found (squashfs-tools)" >&2; exit 1; }
for f in "$DYN/busybox" "$DYN/dropbearmulti" "$DYN/wpa_supplicant" "$DYN/wpa_cli" "$DYN/bluez" \
        "$DYN/mke2fs" "$DYN/e2fsck" "$HNG/hub_util"; do
    [ -f "$f" ] || { echo "Error: $f not built (see the header)" >&2; exit 1; }
done
for f in kernel6-modules.tgz kbuild-id kpkg/index; do
    [ -f "$OUT/$f" ] || { echo "Error: $OUT/$f missing (build_kernel6.sh)" >&2; exit 1; }
done
KBUILD=$(cat "$OUT/kbuild-id")
case "$KBUILD" in *[!0-9a-f]*|"") echo "Error: $OUT/kbuild-id is not a build id" >&2; exit 1 ;; esac
[ ${#KBUILD} = 16 ] || { echo "Error: $OUT/kbuild-id is not a build id" >&2; exit 1; }
[ -f "$BB_BUILD/.config" ] || { echo "Error: $BB_BUILD missing (build_busybox.sh mips)" >&2; exit 1; }

echo "=== Staging in $STAGE ==="
rm -rf "$STAGE"
mkdir -p "$STAGE"
cd "$STAGE"
mkdir -p bin sbin lib usr/bin usr/sbin usr/lib/kernel6/bin usr/share/udhcpc etc/init.d \
    proc sys dev tmp cache rom overlay mnt usb flash data home/root root var/volatile lib/modules
chmod 1777 tmp
chmod 700 home/root root
for d in run log lock tmp; do ln -s volatile/$d var/$d; done

# C library: the loader under the stock name (the plugins and hub_fetch ask for ld-uClibc.so.0).
# The toolchain's copies carry their symbol tables: stripped (the dynamic symbols stay), the
# files themselves, not the links to them.
cp -a "$SYSROOT"/lib/ld-uClibc* "$SYSROOT"/lib/libuClibc-*.so "$SYSROOT"/lib/libc.so.0 \
    "$SYSROOT"/lib/libc.so.1 lib/
"${CROSS}strip" lib/libuClibc-*.so lib/ld-uClibc-*.so
cp "$SYSROOT/lib/libgcc_s.so.1" lib/ && "${CROSS}strip" lib/libgcc_s.so.1

# BusyBox and its applets (paths from its build)
cp "$DYN/busybox" bin/busybox
(cd "$BB_BUILD" && make -s busybox.links > /dev/null 2>&1 || true)
while read -r a; do
    [ -n "$a" ] && [ "$a" != /bin/busybox ] || continue
    rel=$(echo "${a#/}" | sed 's|[^/]*/|../|g; s|[^/]*$||')
    ln -sf "${rel}bin/busybox" "${a#/}"
done < "$BB_BUILD/busybox.links"
[ -e bin/sh ] || ln -s busybox bin/sh

# dropbear: hub_sshd (Harmony-NG) finds it as /usr/sbin/dropbearmulti
cp "$DYN/dropbearmulti" usr/sbin/
# the stock root's names: older Harmony-NG rcS.local files expect /usr/sbin/dropbear (rc.sh starts it)
for a in dropbear dropbearkey scp; do ln -s dropbearmulti usr/sbin/$a; done
# tools of the system, under the stock names where the stock scripts call them. An applet link
# of the same name goes first: writing through it would overwrite bin/busybox.
rm -f usr/sbin/wpa_supplicant usr/sbin/wpa_cli sbin/wlanconfig sbin/modprobe
# where a file of a package goes: into the package when build/kernel6/packages.list makes one of
# that name, else into the image
KPKG="$STAGE.kpkg"
rm -rf "$KPKG"
pkgdir() {  # $1 package, $2 the folder in it, $3 the folder in the image: prints the one to use
    if grep -q "^$1 " "$OUT/kpkg/index"; then echo "$KPKG/$1/$2"; else echo "$3"; fi
}
for t in wpa_supplicant wpa_cli bluez; do cp "$DYN/$t" usr/lib/kernel6/bin/; done
# bccmd, hciattach and hciconfig are one multi-call binary (build/build_bluez_tools.sh): links
# under the tool names, which rc.sh links from /usr/sbin (pidof and killall see the link's name)
for t in bccmd hciattach hciconfig; do ln -s bluez usr/lib/kernel6/bin/$t; done
# mke2fs (only setting up a USB stick or a network disk formats one): in both packages
for p in usb-storage nbd; do
    d=$(pkgdir $p bin usr/lib/kernel6/bin)
    mkdir -p "$d" && cp "$DYN/mke2fs" "$d/mke2fs"
done
# the client of a network disk and the check of its file system, in the nbd package
"${CROSS}gcc" -Os -Wall -Wextra -ffunction-sections -Wl,--gc-sections -s -o "$(pkgdir nbd bin usr/lib/kernel6/bin)/nbd_client" \
    "$SRC/nbd_client.c"
cp "$DYN/e2fsck" "$(pkgdir nbd bin usr/lib/kernel6/bin)/"
[ -f usr/lib/kernel6/bin/mke2fs ] && ln -s ../lib/kernel6/bin/mke2fs usr/sbin/mkfs.ext4   # ext4 with a journal (BusyBox: ext2)
cp "$HNG/hub_util" usr/lib/kernel6/bin/
printf '#!/bin/sh\nexec /usr/lib/kernel6/bin/wpa_supplicant -D nl80211 "$@"\n' > usr/sbin/wpa_supplicant
printf '#!/bin/sh\nexit 0\n' > sbin/wlanconfig
ln -s ../lib/kernel6/bin/wpa_cli usr/sbin/wpa_cli
chmod 755 usr/sbin/wpa_supplicant sbin/wlanconfig
# WPA3: Harmony-NG writes key_mgmt=SAE only with this mark (wifi_config.h WIFI_SAE_MARK_PATH): a
# wpa_supplicant without SAE refuses the whole file. The string comes from SAE's own code (sae.c).
if grep -qa 'SAE: Derive PT' usr/lib/kernel6/bin/wpa_supplicant; then
    touch usr/lib/kernel6/wpa_supplicant.sae
else
    echo "Warning: wpa_supplicant has no SAE (build/build_wpa_supplicant.sh): no WPA3" >&2
fi

# boot and helper scripts
for f in rc.sh modprobe.sh udhcpc.sh usb_gadget.sh usb_storage.sh usb_boot.sh; do
    tr -d '\r' < "$SRC/$f" > "usr/lib/kernel6/$f"
    chmod 755 "usr/lib/kernel6/$f"
done
# update.sh for the rescue boot (rc.sh: fetches a missing usb-storage package): the one on flash is
# from the day the data moved to the stick
tr -d '\r' < "$REPO_ROOT/payload/scripts/update.sh" > usr/lib/kernel6/update.sh
chmod 755 usr/lib/kernel6/update.sh
ln -s ../../usr/lib/kernel6/rc.sh etc/init.d/rcS
cp usr/lib/kernel6/modprobe.sh sbin/modprobe
ln -sf ../../lib/kernel6/udhcpc.sh usr/share/udhcpc/default.script

# kernel modules; PSKEY files from the data partition
tar -xzf "$OUT/kernel6-modules.tgz" -C lib/modules
ln -s /kernel6/firmware lib/firmware
# the kernel build the packages must come from, and which package holds which module (modprobe.sh,
# rc.sh, usb_storage.sh, update.sh kpkg-install, hub_daemon /api/kernel-packages)
echo "$KBUILD" > usr/lib/kernel6/kpkg.build
cp "$OUT/kpkg/index" usr/lib/kernel6/kpkg.index

# the wireless regulatory database (cfg80211; rc.sh adds this directory to the firmware path).
# Without it cfg80211 stays on the restrictive world domain ("failed to load regulatory.db").
REGDB=wireless-regdb-2026.09.03
REGDB_SHA256=b22e0901227b820cd1c280abe681a15b773a5103a5e10dc442e94ebb34cbf58d
REGDB_TAR="$HOME/kbuild6/$REGDB.tar.xz"
# two hosts: one kernel.org mirror can lack a file that the others have (mirrors.edge, 2026-12-15)
for host in cdn.kernel.org www.kernel.org; do
    [ -f "$REGDB_TAR" ] || curl -fsSL --retry 3 -o "$REGDB_TAR" \
        "https://$host/pub/software/network/wireless-regdb/$REGDB.tar.xz" || rm -f "$REGDB_TAR"
done
[ -f "$REGDB_TAR" ] || { echo "Error: could not download $REGDB.tar.xz" >&2; exit 1; }
echo "$REGDB_SHA256  $REGDB_TAR" | sha256sum -c --quiet - || { echo "Error: $REGDB_TAR is not the expected file" >&2; exit 1; }
mkdir -p usr/lib/kernel6/firmware
tar -xJf "$REGDB_TAR" -O "$REGDB/regulatory.db" > usr/lib/kernel6/firmware/regulatory.db
tar -xJf "$REGDB_TAR" -O "$REGDB/regulatory.db.p7s" > usr/lib/kernel6/firmware/regulatory.db.p7s

# USB Wi-Fi adapters' firmware (rc.sh), at the names the drivers ask for. usb-wifi (Wi-Fi 5):
# MT7610U (mt76x0u) mediatek/mt7610u.bin, MT7612U (mt76x2u) mt7662.bin and mt7662_rom_patch.bin,
# the Realtek ones (rtw88) rtw88/rtw8821c_fw.bin, rtw8821a_fw.bin, rtw8812a_fw.bin,
# rtw8822b_fw.bin, rtw8822c_fw.bin. usb-wifi6 (Wi-Fi 6 and 7): MT7921AU (mt7921u), MT7925
# (mt7925u), RTL8851BU and RTL8852BU (rtw89). usb-bluetooth: btrtl and btmtk; the config files of
# RTL8851BU and RTL8852BU are links to the RTL8761BU one. From a linux-firmware release tag, each file
# checked. In its package (firmware/; rc.sh links them into the firmware path), else in the image.
LINUX_FW_TAG=20250311
FW_DIR="$HOME/kbuild6/linux-firmware-$LINUX_FW_TAG"
mkdir -p "$FW_DIR"
while read -r pkg sum src dst; do
    f="$FW_DIR/$(basename "$src")"
    # two hosts (git.kernel.org refused a request with 403 on CI, #1207), each with retries; to a
    # temporary name, so that a cut download does not stay as a bad file
    for url in "https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain/$src?h=$LINUX_FW_TAG" \
               "https://gitlab.com/kernel-firmware/linux-firmware/-/raw/$LINUX_FW_TAG/$src"; do
        [ -f "$f" ] && break
        curl -fsSL --retry 3 --retry-all-errors -o "$f.part" "$url" && mv "$f.part" "$f" || rm -f "$f.part"
    done
    [ -f "$f" ] || { echo "Error: could not download $src" >&2; exit 1; }
    echo "$sum  $f" | sha256sum -c --quiet - || { echo "Error: $f is not the expected file" >&2; exit 1; }
    d="$(pkgdir "$pkg" firmware usr/lib/kernel6/firmware)/$dst"
    mkdir -p "$(dirname "$d")"
    cp "$f" "$d"
done <<'EOF'
usb-wifi 5a4268e9021bb587426ba624b425f1e660bfc82cd63b36ad3ce6fb9ce6751760 mediatek/mt7610u.bin mediatek/mt7610u.bin
usb-wifi f7e52492f58088cae50e51a54cca68e4abc5b74f7d0b6b731dbb4c04465a94b6 mediatek/mt7662.bin mt7662.bin
usb-wifi 6f0e871268f6e4d99196d90d89bcc09fe493d010366260a2cfcaa5dd66095f8c mediatek/mt7662_rom_patch.bin mt7662_rom_patch.bin
usb-wifi 2ef409bc418549fcf294061dd0cae1fc22fd9da79b60524950b25de18732f3f0 rtw88/rtw8821c_fw.bin rtw88/rtw8821c_fw.bin
usb-wifi 4693ece655044d96f81bd3f3e8db14dc352b493219c4fd0a75788a6fbd9eac3c rtw88/rtw8821a_fw.bin rtw88/rtw8821a_fw.bin
usb-wifi abdcca4e8bf76ebfba23d433de310ffefebd0ff9d01990639d4cd9602b32b71a rtw88/rtw8812a_fw.bin rtw88/rtw8812a_fw.bin
usb-wifi 378ff7b43ae7da18a0311175abc351a1758d25ce553b44f3c5694758efbea84c rtw88/rtw8822b_fw.bin rtw88/rtw8822b_fw.bin
usb-wifi 3deecb31210986d98cdbfb000391e08d602a6eee4ffc883969faa2b907ab03ba rtw88/rtw8822c_fw.bin rtw88/rtw8822c_fw.bin
usb-wifi6 78707a2ad29587cded8696b108b9abfb88e0ea6b60b08cfa22b3b42e67def00a mediatek/WIFI_RAM_CODE_MT7961_1.bin mediatek/WIFI_RAM_CODE_MT7961_1.bin
usb-wifi6 65bb2b993ed98876d6c115c295c2c773f74431761177139bea23409145402aec mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin
usb-wifi6 df9b9e5d16ee5ddd8eae28f3773be35732cdf0f42103f6a0b162ea35f20fa567 mediatek/mt7925/WIFI_RAM_CODE_MT7925_1_1.bin mediatek/mt7925/WIFI_RAM_CODE_MT7925_1_1.bin
usb-wifi6 fbe27d2fe3081f003c5ae14dfe7ea491fab0348d31770478a326c73f5c96a66b mediatek/mt7925/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin mediatek/mt7925/WIFI_MT7925_PATCH_MCU_1_1_hdr.bin
usb-wifi6 f0980b436211f08682666777161db844f020c7c01f4d5864792f9ad8ee2ffd0a rtw89/rtw8851b_fw.bin rtw89/rtw8851b_fw.bin
usb-wifi6 81c146406dce47cfdf719f88d0fdb13b75cfb651226650722280ab81f7e331f2 rtw89/rtw8852b_fw-1.bin rtw89/rtw8852b_fw-1.bin
usb-bluetooth 1d7a9597349ad89344fa16c1913d3e39e9a12e966e417ca16871bc79bbe59edb rtl_bt/rtl8761bu_fw.bin rtl_bt/rtl8761bu_fw.bin
usb-bluetooth 6c28a3f07c6a30ed208c4b64862a23f02b7d93543ea980edd24df16bab45095f rtl_bt/rtl8761bu_config.bin rtl_bt/rtl8761bu_config.bin
usb-bluetooth dfe7ef772d078ec09490c02190a32fcd40b3eaf3b040049d8930eb80e6d5743c rtl_bt/rtl8821c_fw.bin rtl_bt/rtl8821c_fw.bin
usb-bluetooth 292717b0610ce920f66b734c299d349ea59a4c4400044078d8fc65625f17e382 rtl_bt/rtl8821c_config.bin rtl_bt/rtl8821c_config.bin
usb-bluetooth 7fcf88c00b2548a5ff157102a35722db5e4be655dab1ce8d9bddb6df85f88f24 rtl_bt/rtl8851bu_fw.bin rtl_bt/rtl8851bu_fw.bin
usb-bluetooth 6c28a3f07c6a30ed208c4b64862a23f02b7d93543ea980edd24df16bab45095f rtl_bt/rtl8761bu_config.bin rtl_bt/rtl8851bu_config.bin
usb-bluetooth 3534fad64835731379bed045698f810eef648d59a0d60294de23cdc0cc6a82dd rtl_bt/rtl8852bu_fw.bin rtl_bt/rtl8852bu_fw.bin
usb-bluetooth 6c28a3f07c6a30ed208c4b64862a23f02b7d93543ea980edd24df16bab45095f rtl_bt/rtl8761bu_config.bin rtl_bt/rtl8852bu_config.bin
usb-bluetooth 47d0deb3f5fc8d5cebb29872bc9f150dccb97e8e56b44952416343080758f6e5 mediatek/BT_RAM_CODE_MT7961_1_2_hdr.bin mediatek/BT_RAM_CODE_MT7961_1_2_hdr.bin
usb-bluetooth 255473f7dc97ca135bfa30efd0245023b414c8adc3cdbf190720798b147abed6 mediatek/mt7925/BT_RAM_CODE_MT7925_1_1_hdr.bin mediatek/mt7925/BT_RAM_CODE_MT7925_1_1_hdr.bin
EOF

# base /etc (the data partition's /etc, the stock one, has the Hub's own files on top)
echo 'root::0:0:root:/home/root:/bin/sh' > etc/passwd
echo 'root:x:0:' > etc/group
echo HarmonyHub > etc/hostname
# the system version the web UI shows as "Firmware" (hub_info_firmware): kernel release + the day
# of SOURCE_DATE_EPOCH (it changes with the sources, not with each build)
echo "$(ls lib/modules | sed -n 1p) ($(date -u -d "@$SOURCE_DATE_EPOCH" +%Y-%m-%d))" > etc/version
# The platform of this root file system (payload/source/ota_source.h), from its C library:
# v4-time64 for uClibc-ng 1.0.59 (64-bit time_t), else v4. update.sh and deploy_hub.py read it as
# /rom/etc/harmony/platform and refuse to leave Hub binaries of another platform on it.
mkdir -p etc/harmony
if grep -q '__UCLIBC_USE_TIME64__' "$SYSROOT/usr/include/bits/uClibc_config.h"; then
    echo v4-time64 > etc/harmony/platform
else
    echo v4 > etc/harmony/platform
fi
echo '127.0.0.1 localhost' > etc/hosts
echo /bin/sh > etc/shells
printf 'export PATH=/data/harmony/bin:/cache/bin:/usr/sbin:/usr/bin:/sbin:/bin\nexport PS1="\\h:\\w\\$ "\n' > etc/profile
printf 'ctrl_interface=/var/run/wpa_supplicant\nupdate_config=1\n' > etc/wpa_supplicant.conf

echo "=== Kernel module packages (build $KBUILD) ==="
# each: PACKAGE (what it is and the kernel build it fits), modules/ (build_kernel6.sh), and its
# other files. The Hub unpacks it to /cache/kernel6/pkg/<build>/<name>/ (update.sh kpkg-install).
KREL=$(ls lib/modules | sed -n 1p)
rm -rf "$OUT/kpkg"/*.tar.gz
for name in $(cut -d' ' -f1 "$OUT/kpkg/index" | sort -u); do
    mkdir -p "$KPKG/$name"
    tar -xzf "$OUT/kpkg/$name-modules.tgz" -C "$KPKG/$name"
    printf 'name=%s\nbuild=%s\nkernel=%s\nplatform=%s\n' "$name" "$KBUILD" "$KREL" "$(cat etc/harmony/platform)" \
        > "$KPKG/$name/PACKAGE"
    # reproducible: sorted names, the source time, no owner, no gzip name or time
    (cd "$KPKG/$name" && find . -mindepth 1 | LC_ALL=C sort | sed 's|^\./||' |
        tar --no-recursion --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner -cf - -T - |
        gzip -9n > "$OUT/kpkg/$name.tar.gz")
    echo "kpkg/$name.tar.gz: $(stat -c %s "$OUT/kpkg/$name.tar.gz") bytes ($(du -sk "$KPKG/$name" | cut -f1) KB unpacked)"
done

echo "=== Checking the binaries' libraries ==="
for f in bin/busybox usr/sbin/dropbearmulti usr/lib/kernel6/bin/* "$KPKG"/*/bin/*; do
    [ -e "$f" ] || continue
    [ ! -L "$f" ] || continue   # the BlueZ tool links: their binary is checked
    [ "$(head -c 4 "$f" | od -An -c | tr -d ' ')" = '177ELF' ] || { echo "Error: $f is not an ELF binary" >&2; exit 1; }
    for lib in $("${CROSS}readelf" -d "$f" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'); do
        [ -e "lib/$lib" ] || { echo "Error: $f needs $lib, not in the image" >&2; exit 1; }
    done
done

# The Hub Pro 2400's own root file system, for the same kernel. Its USB port carries power only: no
# drivers for USB adapters and no USB device side. USB host mode stays: the IR outputs are switched
# by a controller on an internal USB hub (payload/source/ir_i2s.c). NBD is in the image, so
# kpkg.index lists no package for this Hub. A new folder each time, in STAGE's parent.
echo "=== The Hub Pro 2400's root file system ==="
PRO="$(mktemp -d "$STAGE.pro.XXXXXX")"
chmod 755 "$PRO"
cp -a "$STAGE/." "$PRO/"
cp -a "$KPKG/nbd/modules/." "$PRO/lib/modules/$KREL/"
cp "$KPKG/nbd/bin/"* "$PRO/usr/lib/kernel6/bin/"
ln -sf ../lib/kernel6/bin/mke2fs "$PRO/usr/sbin/mkfs.ext4"
: > "$PRO/usr/lib/kernel6/kpkg.index"
python3 - "$PRO/lib/modules/$KREL" <<'EOF'
# the modules for plugged-in devices go, with their lines in modules.dep and modules.alias
# (modprobe.sh reads both); a module that stays and needs one of them is an error
import pathlib
import sys
root = pathlib.Path(sys.argv[1])
GONE = ("kernel/drivers/net/usb/", "kernel/drivers/net/mii.ko", "kernel/drivers/net/wireless/mediatek/",
        "kernel/drivers/usb/gadget/function/", "kernel/drivers/usb/gadget/libcomposite.ko", "kernel/fs/configfs/")
for p in list(root.rglob("*.ko")):
    if str(p.relative_to(root)).startswith(GONE):
        p.unlink()
for p in root.glob("modules.*.bin"):
    p.unlink()
here = {str(p.relative_to(root)) for p in root.rglob("*.ko")}
lines = [line.split(":", 1) for line in (root / "modules.dep").read_text().splitlines() if ":" in line]
dep = {m: needs.split() for m, needs in lines if m in here}
bad = [f"{m} needs {n}" for m, needs in dep.items() for n in needs if n not in here]
bad += [f"{m} is not in modules.dep" for m in sorted(here - set(dep))]
if bad:
    sys.exit("Error: the modules of the Pro 2400's image: " + "; ".join(bad))
(root / "modules.dep").write_text("".join(f"{m}: {' '.join(n)}".rstrip() + "\n" for m, n in dep.items()))
names = {pathlib.Path(m).stem.replace("-", "_") for m in here}
alias = (root / "modules.alias").read_text().splitlines(keepends=True)
(root / "modules.alias").write_text("".join(
    line for line in alias if line.startswith("#") or line.split()[-1].replace("-", "_") in names))
EOF
find "$PRO/lib/modules" -type d -empty -delete

echo "=== mksquashfs ==="
mkdir -p "$OUT"
make_image() {  # $1 folder, $2 image (an old one is overwritten: -noappend)
    mksquashfs "$1" "$OUT/$2" -comp xz -b 256K -all-root -no-xattrs -noappend -quiet
    size=$(stat -c %s "$OUT/$2")
    echo "$2: $size bytes, $((ROOT_SIZE - size)) of the $ROOT_SIZE byte root partition free"
    [ "$size" -le "$ROOT_SIZE" ] || { echo "Error: the image does not fit the root partition" >&2; exit 1; }
}
make_image "$STAGE" harmony-hub-rootfs.sqfs
make_image "$PRO" harmony-hub-pro-rootfs.sqfs
