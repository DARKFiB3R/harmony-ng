#!/bin/sh
# /usb_root.sh <system>: the USB boot image's helper (build/build_kernel6.sh, harmony-hub-usb.uImage).
# init (build/kernel6/init.c) runs it with the image's static BusyBox when U-Boot-NG booted a
# system from a USB stick (kernel argument harmony.usb=<system>, U-Boot-NG's boot_usb).
#
# The stick (ext4, the whole disk or a partition; tools/install_usb_boot.py prepares it):
#   /harmony/boot.env             hng_system=<system>: the one U-Boot-NG boots
#   /harmony/<system>/uImage      this image (kernel, its drivers and this helper)
#   /harmony/<system>/rootfs.sqfs the root file system of the same kernel build
#   /harmony/<system>/rootfs.sqfs.new  an update: it replaces rootfs.sqfs at the next boot, under
#                                 the kernel of rootfs.sqfs.new.kernel (when there is one)
#   /harmony/<system>/data/       the overlay's writable layer (upper/, work/)
#   /harmony/<system>/cache/      /cache
#
# It loads the USB host and storage drivers, sets the port to host mode, finds the stick and
# mounts it on /usb, then the root file system on /rom (squashfs over a loop device). A factory
# reset empties data/ first, keeping the Bluetooth chip's PSKEY files: on the stick system,
# touch /cache/kernel6/factory-reset and restart (rc.sh does not set it on a stick boot: the
# software reset there is the flash system's). Exit 0: /usb and /rom are mounted. The flash is
# not touched.
#
#   usb_root.sh --reset <dir>   only the factory reset of the system in <dir>
#   usb_root.sh --new <dir>     only the new root file system of the system in <dir> put in place
#   usb_root.sh --convert <dir> only the move of the old data-on-stick mode's data into <dir>
#   usb_root.sh --seed <dir>    only the first-boot unpack of a host-prepared stick's .seed/
#                               (all four: tests/test_usb_root_reset.py)
SYS="$1"
R=/sys/bus/platform/devices/1b000000.usb/ci_hdrc.0/role

say() { echo "usb_root: $*" > /dev/kmsg 2>/dev/null; echo "usb_root: $*"; }
die() { say "$*"; exit 1; }

# The factory reset of the system in $1 (its cache/kernel6/factory-reset): data/ emptied but for
# the PSKEY files, which no image has. Again after a cut, at any point: pskeys-keep holds them
# while data/ goes, and is replaced only by a firmware/ folder that is there; the flag goes last.
factory_reset() {
    [ -f "$1/cache/kernel6/factory-reset" ] || return 0
    say "factory reset: emptying data/"
    if [ -d "$1/data/upper/kernel6/firmware" ]; then
        rm -rf "$1/pskeys-keep"
        mv "$1/data/upper/kernel6/firmware" "$1/pskeys-keep" || die "factory reset: cannot keep the PSKEY files"
    fi
    rm -rf "$1/data"
    if [ -d "$1/pskeys-keep" ]; then
        mkdir -p "$1/data/upper/kernel6" && mv "$1/pskeys-keep" "$1/data/upper/kernel6/firmware" ||
            die "factory reset: cannot put the PSKEY files back"
    fi
    sync
    rm -f "$1/cache/kernel6/factory-reset"
    sync
}

# The new root file system of the system in $1 (an update: update.sh kernel6_stick, usb_boot.sh
# update), in place of rootfs.sqfs. With its kernel tag (rootfs.sqfs.new.kernel: the data CRC of
# the uImage header it goes with), only under that kernel, as init.c does for the flash: an update
# cut between its two renames left the old kernel, and the new root is dropped.
new_root() {
    [ -f "$1/rootfs.sqfs.new" ] || { rm -f "$1/rootfs.sqfs.new.kernel"; return 0; }
    if [ -f "$1/rootfs.sqfs.new.kernel" ]; then
        tag=$(head -c 8 "$1/rootfs.sqfs.new.kernel")
        have=$(od -An -tx1 -j24 -N4 "$1/uImage" 2>/dev/null | tr -d ' \n')
        # also a tag file a power cut left empty or short: it names no kernel
        if [ ${#tag} != 8 ] || [ "$tag" != "$have" ]; then
            say "the new root file system is not of the kernel $1/uImage: dropped"
            rm -f "$1/rootfs.sqfs.new" "$1/rootfs.sqfs.new.kernel"
            sync
            return 0
        fi
    fi
    mv -f "$1/rootfs.sqfs.new" "$1/rootfs.sqfs" && say "the new root file system is in place"
    rm -f "$1/rootfs.sqfs.new.kernel"
    sync
}

# merge <from> <into>: each entry of <from> moved into <into>, folders merged; what <into> has
# already stays (kernel module packages put on the system before its first boot: usb_boot.sh
# packages). <from> goes at the end. Again after a cut: what was moved is not in <from> any more.
merge() {
    local e t
    mkdir -p "$2" || return 1
    for e in "$1"/* "$1"/.[!.]*; do
        [ -e "$e" ] || [ -L "$e" ] || continue
        t=$2/${e##*/}
        if [ -d "$e" ] && [ ! -L "$e" ] && [ -d "$t" ] && [ ! -L "$t" ]; then
            merge "$e" "$t" || return 1
        elif [ ! -e "$t" ] && [ ! -L "$t" ]; then
            mv "$e" "$t" || return 1
        fi
    done
    rm -rf "$1"
}

# A stick that held a flash system's data (the old data-on-stick mode, usb_storage.sh), made a
# system by usb_boot.sh convert: its data/ and cache/ move into the system's folder $1 at the first
# boot, with what the conversion left in $1/.convert (the flash's kernel module packages, the
# Bluetooth PSKEY files). Again after a cut, at any point: each step only while its source is there.
convert() {
    [ -d "$1/.convert" ] || return 0
    top=${1%/harmony/*}
    say "moving the data of the old USB storage into $1"
    # the flash's packages first: they replace the old mode's cache/kernel6, not what is in $1
    if [ -d "$1/.convert/kernel6" ]; then
        rm -rf "$top/cache/kernel6"
        merge "$1/.convert/kernel6" "$1/cache/kernel6" || die "convert: cannot move the kernel module packages"
    fi
    if [ -d "$top/data" ]; then merge "$top/data" "$1/data" || die "convert: cannot move data/"; fi
    if [ -d "$top/cache" ]; then merge "$top/cache" "$1/cache" || die "convert: cannot move cache/"; fi
    if [ -d "$1/.convert/firmware" ]; then
        mkdir -p "$1/data/upper/kernel6/firmware" && cp -a "$1/.convert/firmware/." "$1/data/upper/kernel6/firmware/" ||
            die "convert: cannot copy the PSKEY files"
    fi
    # the old mode's mount points
    rmdir "$1/data/upper/usb" "$1/data/upper/flash" 2>/dev/null
    # leftover downloaded images if a conversion was cut before stick-convert cleaned up
    rm -rf "$top/.hng-convert"
    sync
    rm -rf "$1/.convert"
    sync
}

# A stick prepared on a host computer (tools/host_usb_stick.py): Linux tarballs and PSKEYs sit in
# $1/.seed/ as plain regular files so Windows/macOS never have to unpack Linux symlinks, modes,
# case-sensitive paths, or overlayfs whiteouts onto NTFS/APFS. Unpacked here on real Linux 6.18.
seed() {
    [ -d "$1/.seed" ] || return 0
    say "unpacking host-prepared system seed in $1"
    mkdir -p "$1/data/upper/kernel6/firmware" "$1/data/work" "$1/cache/kernel6" ||
        die "seed: cannot create system directories"
    if [ -f "$1/.seed/upper.tar.gz" ]; then
        tar -xzpf "$1/.seed/upper.tar.gz" -C "$1/data/upper" || die "seed: upper.tar.gz unpack failed"
    fi
    if [ -f "$1/.seed/cache.tar.gz" ]; then
        tar -xzpf "$1/.seed/cache.tar.gz" -C "$1/cache" || die "seed: cache.tar.gz unpack failed"
        mkdir -p "$1/cache/kernel6"
    fi
    if [ -d "$1/.seed/firmware" ]; then
        for f in "$1/.seed/firmware"/csr8811-*.psr; do
            [ -f "$f" ] && { cp -a "$f" "$1/data/upper/kernel6/firmware/" || die "seed: cannot copy $f"; }
        done
    fi
    if [ -d "$1/.seed/kpkg" ]; then
        for t in "$1/.seed/kpkg"/*.tar.gz; do
            [ -f "$t" ] || continue
            T="$1/cache/kernel6/pkg/.new"
            rm -rf "$T"
            mkdir -p "$T" && tar -xzf "$t" -C "$T" || { rm -rf "$T"; die "seed: cannot unpack $t"; }
            n=$(sed -n 's/^name=//p' "$T/PACKAGE" 2>/dev/null)
            b=$(sed -n 's/^build=//p' "$T/PACKAGE" 2>/dev/null)
            case "$n" in "" | -* | *[!a-z0-9-]*) rm -rf "$T"; die "seed: $t is not a kernel module package" ;; esac
            case "$b" in "" | *[!0-9a-f]*) rm -rf "$T"; die "seed: $t names no kernel build" ;; esac
            command -v sha256sum > /dev/null && sha256sum "$t" | cut -d' ' -f1 > "$T/.sha256"
            D="$1/cache/kernel6/pkg/$b"
            mkdir -p "$D" && rm -rf "$D/$n" && mv "$T" "$D/$n" || { rm -rf "$T"; die "seed: cannot install $n"; }
        done
    fi
    rmdir "$1/data/upper/usb" "$1/data/upper/flash" 2>/dev/null || true
    sync
    rm -rf "$1/.seed"
    sync
}

case "$1" in
--convert) convert "$2"; exit ;;
--seed) seed "$2"; exit ;;
--reset) factory_reset "$2"; exit ;;
--new) new_root "$2"; exit ;;
esac
export PATH=/bin:/sbin
/bin/busybox --install -s /bin
echo /sbin/modprobe > /proc/sys/kernel/modprobe

case "$SYS" in "" | *[!A-Za-z0-9._-]*) die "bad system name '$SYS'" ;; esac
for m in phy-ath79-usb ci_hdrc_usb2 usb-storage sd_mod ext4 loop; do
    modprobe "$m" || say "$m did not load"
done
n=0
while [ ! -e $R ] && [ $n -lt 50 ]; do sleep 0.1; n=$((n + 1)); done
[ "$(cat $R 2>/dev/null)" = host ] || echo host > $R || die "no USB host mode"

# the stick: the first ext4 file system (whole disk, then partitions) that holds the system;
# up to 20 s (a stick shows up a few seconds after host mode)
mkdir -p /usb /rom
found=
n=0
while [ -z "$found" ] && [ $n -lt 40 ]; do
    for dev in /dev/sd[a-z] /dev/sd[a-z][1-9]; do
        [ -b "$dev" ] || continue
        mount -t ext4 -o noatime "$dev" /usb 2>/dev/null || continue
        if [ -f "/usb/harmony/$SYS/rootfs.sqfs" ] || [ -f "/usb/harmony/$SYS/rootfs.sqfs.new" ]; then
            found=$dev
            break
        fi
        umount /usb
    done
    [ -n "$found" ] && break
    sleep 0.5
    n=$((n + 1))
done
[ -n "$found" ] || die "no USB stick with /harmony/$SYS"
say "$SYS on $found"

S=/usb/harmony/$SYS
convert "$S"
seed "$S"
new_root "$S"
factory_reset "$S"
mkdir -p "$S/data/upper" "$S/data/work" "$S/cache/kernel6"
mount -t squashfs -o loop,ro "$S/rootfs.sqfs" /rom || { umount /usb; die "cannot mount $S/rootfs.sqfs"; }
exit 0
