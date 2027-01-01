#!/bin/sh
# A disk on the network (NBD with ext4) for files that are large and that the Hub can do without:
# the icon archive, the remote themes and the screen preview of the web UI, and, on a 32 MB Hub, the
# downloads of an update (update.sh). Linux 6.18 system only. Design and limits: docs/NET_DISK.md.
#
#   net_disk.sh probe HOST PORT EXPORT          what the disk holds: content=empty|ours|other
#   net_disk.sh setup HOST PORT EXPORT [erase]  use this disk from now on. An empty one is formatted,
#                                               one with other data only with "erase"
#   net_disk.sh off                             stop using it: the files go back to flash if they fit
#   net_disk.sh start                           in the background: keeps it mounted (init.sh)
#   net_disk.sh stop                            unmount it until the next start (safe_reboot.sh)
#   net_disk.sh status                          state=..., for GET /api/net-disk
#
# $LINK is there only while the disk answers: every reader opens its files through it, so without
# the server it finds no file and goes on, where it would wait on the mount itself. nbd_client takes
# the link away as soon as the kernel misses an answer, and puts it back with the new connection.
#
# The file system's UUID comes from this Hub's unit id: the Hub knows its own disk again without
# a note of it, and never mounts one that another Hub uses (two would destroy it).
CONF=/data/harmony/net_disk.conf      # HOST PORT EXPORT
LINK=/tmp/netdisk
MNT=/tmp/netdisk.mnt
STATE=/tmp/netdisk.state
PIDFILE=/tmp/netdisk.pid
DEV=/dev/nbd0
SYS=/sys/block/nbd0
MOUNTS=/proc/mounts
HUB_UTIL=/data/harmony/bin/hub_util
UPDATE_SH=/data/harmony/update.sh
KLIB=/usr/lib/kernel6
KB=$(cat $KLIB/kpkg.build 2>/dev/null)
HOLD=15            # seconds the kernel holds reads and writes for a new connection, after the 15 s
                   # without an answer that end one (nbd_client.c IO_TIMEOUT)
EVERY=30           # seconds between two looks at the disk
MAX_KB=16777216    # 16 GB: a larger disk is used up to here (e2fsck's memory grows with the size)
KEEP_KB=1024       # flash that "off" leaves free

BIN=$KLIB/bin
[ -x "$BIN/nbd_client" ] || BIN=/cache/kernel6/pkg/$KB/nbd/bin

say() { echo "net_disk: $*"; }
# the state for status, and one line on why
state() { printf 'state=%s\nmessage=%s\n' "$1" "$2" > $STATE.new && mv -f $STATE.new $STATE; }
fail() { state "$1" "$2"; echo "net_disk: $2" >&2; return 1; }

args_ok() {
    case "$1" in ''|-*|*[!A-Za-z0-9.:_-]*) return 1 ;; esac
    case "$2" in ''|*[!0-9]*) return 1 ;; esac
    case "$3" in ''|*[!A-Za-z0-9._-]*) return 1 ;; esac
    [ ${#2} -le 5 ] && [ "$2" -ge 1 ] && [ "$2" -le 65535 ]
}

mounted() { grep -q "^$DEV $MNT " $MOUNTS; }

own_uuid() {
    _id=$("$HUB_UTIL" mfg unitid 2>/dev/null)
    [ -n "$_id" ] || _id=$(cat /sys/class/net/ath0/address 2>/dev/null)
    [ -n "$_id" ] || return 1
    printf 'harmony-net-disk %s' "$_id" | md5sum |
        sed 's/^\(.\{8\}\)\(.\{4\}\)\(.\{4\}\)\(.\{4\}\)\(.\{12\}\).*/\1-\2-\3-\4-\5/'
}

hex() { od -An -v -tx1 -j "$1" -N "$2" $DEV 2>/dev/null | tr -d ' \n'; }

# what the connected device holds: ours, empty (its first MB is zero) or other
content() {
    _magic=$(hex 1080 2)
    [ ${#_magic} = 4 ] || return 1
    if [ "$_magic" = 53ef ] && [ "$(hex 1128 16)" = "$(own_uuid | tr -d -)" ]; then
        echo ours
    elif [ "$(dd if=$DEV bs=64k count=16 2>/dev/null | tr -d '\000' | wc -c)" -eq 0 ]; then
        echo empty
    else
        echo other
    fi
}

drivers() {
    if [ ! -x "$BIN/nbd_client" ]; then
        # wanted from then on (kpkg-wanted), so every update brings it for its own kernel
        [ -f "$UPDATE_SH" ] && sh "$UPDATE_SH" kpkg-install nbd
        [ -x "$BIN/nbd_client" ] || { fail no-package "The network disk package (nbd) is not installed"; return 1; }
    fi
    [ -d $SYS ] || modprobe nbd nbds_max=1
    grep -q 'ext4$' /proc/filesystems || modprobe ext4
    [ -d $SYS ] || fail error "The nbd driver did not load"
}

# everything off the device. "dead": no server, so the kernel gives up what waits for it first
down() {
    rm -f /tmp/netdisk
    [ "$1" = dead ] && [ -e $SYS/pid ] && "$BIN/nbd_client" disconnect 0
    if mounted; then umount $MNT 2>/dev/null || umount -l $MNT; fi
    [ -e $SYS/pid ] && "$BIN/nbd_client" disconnect 0
    return 0
}

attach() {
    drivers || return 1
    [ -e $SYS/pid ] && down
    _err=$("$BIN/nbd_client" connect "$1" "$2" "$3" 0 $HOLD $LINK $MNT 2>&1 >/dev/null </dev/null) && return 0
    fail connecting "No connection to the disk: $(echo "$_err" | sed -n '$p')"
}

# put SRC DEST: a whole copy, or none
put() {
    mkdir -p "${2%/*}" || return 1
    dd if="$1" of="$2.new" bs=64k conv=fsync 2>/dev/null && cmp -s "$1" "$2.new" && mv -f "$2.new" "$2" && return 0
    rm -f "$2.new"
    return 1
}

# the files of a web UI folder that can go to the disk, by their names in it
movable() {
    (cd "$1" 2>/dev/null && ls assets/themes/* assets/remote_render.wasm.gz 2>/dev/null)
}

# what an install from a PC, or an update without the disk, left on flash goes to the disk
adopt() {
    movable /cache/www | while read -r _f; do
        put "/cache/www/$_f" "$MNT/www/$_f" && rm -f "/cache/www/$_f"
    done
    if [ -f /cache/icons.tar.gz ] && [ ! -L /cache/icons.tar.gz ]; then
        put /cache/icons.tar.gz $MNT/icons.tar.gz && rm -f /cache/icons.tar.gz
    fi
    return 0
}

# mounts the connected disk, which is this Hub's own
use() {
    mkdir -p $MNT
    "$BIN/e2fsck" -p $DEV > /tmp/netdisk.fsck 2>&1
    if [ $? -ge 4 ]; then
        "$BIN/e2fsck" -y $DEV > /tmp/netdisk.fsck 2>&1
        [ $? -lt 4 ] || { fail error "The disk's file system is damaged (/tmp/netdisk.fsck)"; return 1; }
    fi
    mount -t ext4 -o noatime,nosuid,nodev,noexec,errors=remount-ro $DEV $MNT ||
        { fail error "The disk could not be mounted"; return 1; }
    mkdir -p $MNT/www $MNT/ota
    # the link first: a file that moves is always there, on flash or through the link
    ln -sfn $MNT $LINK
    state up ""
    adopt
}

up() {
    attach "$@" || return 1
    case "$(content)" in
        ours) use && return 0 ;;
        empty) fail not-ours "The disk is empty: set it up again" ;;
        other) fail not-ours "The disk holds other data than this Hub's" ;;
        *) fail connecting "The disk could not be read" ;;
    esac
    down
    return 1
}

# 0 while the mounted disk answers and takes writes. The read goes past the cache
healthy() {
    mounted && dd if=$DEV of=/dev/null bs=4096 count=1 iflag=direct 2>/dev/null &&
        ! grep "^$DEV $MNT " $MOUNTS | cut -d' ' -f4 | tr ',' '\n' | grep -qxE 'ro|emergency_ro'
}

run() {
    while [ -s $CONF ] && read -r _host _port _export < $CONF && args_ok "$_host" "$_port" "$_export"; do
        if ! mounted; then
            up "$_host" "$_port" "$_export"
            # each try asks the update source
            grep -q '^state=no-package' $STATE && sleep 600
        elif healthy; then
            adopt
        else
            say "the disk is lost, its files are away until it is back"
            state connecting "The server does not answer"
            down dead
        fi
        sleep $EVERY
    done
}

running() {
    _p=$(cat $PIDFILE 2>/dev/null)
    [ -n "$_p" ] && grep -q net_disk "/proc/$_p/cmdline" 2>/dev/null
}

stop_run() {
    running && kill "$_p" 2>/dev/null
    rm -f /tmp/netdisk.pid
}

start() {
    [ -s $CONF ] || return 0
    running && return 0
    sh "$0" run < /dev/null > /tmp/netdisk.log 2>&1 &
    echo $! > $PIDFILE
}

case "$1" in
probe)
    args_ok "$2" "$3" "$4" || { say "bad address" >&2; exit 2; }
    mounted && { say "a disk is in use: turn it off first" >&2; exit 1; }
    attach "$2" "$3" "$4" || exit 1
    echo "content=$(content)"
    echo "size_kb=$(( $(cat $SYS/size) / 2 ))"
    down
    ;;

setup)
    args_ok "$2" "$3" "$4" || { say "bad address" >&2; exit 2; }
    stop_run
    down
    state connecting ""
    attach "$2" "$3" "$4" || { start; exit 1; }
    _has=$(content)
    if [ "$(cat $SYS/ro)" = 1 ]; then
        fail error "The server does not allow writing to this disk"
        down; exit 1
    fi
    if [ "$_has" = empty ] || { [ "$_has" = other ] && [ "$5" = erase ]; }; then
        _kb=$(( $(cat $SYS/size) / 2 ))
        [ $_kb -gt $MAX_KB ] && _kb=$MAX_KB
        _uuid=$(own_uuid) && "$BIN/mke2fs" -q -F -t ext4 -m 0 -L hng-net -U "$_uuid" $DEV ${_kb}k < /dev/null ||
            { fail error "The disk could not be formatted"; down; exit 1; }
    elif [ "$_has" != ours ]; then
        fail not-ours "The disk holds other data than this Hub's: nothing was changed"
        down; exit 3
    fi
    use || { down; exit 1; }
    echo "$2 $3 $4" > $CONF.new && mv -f $CONF.new $CONF
    start
    say "the disk is in use"
    ;;

off)
    stop_run
    _left=
    if [ -e $LINK ] && healthy; then
        for _f in $(movable $MNT/www) icons.tar.gz; do
            case "$_f" in icons.tar.gz) _s=$MNT/$_f _d=/cache/$_f ;; *) _s=$MNT/www/$_f _d=/cache/www/$_f ;; esac
            [ -f "$_s" ] && [ ! -e "$_d" ] || continue
            _free=$(df -Pk /cache/www | awk 'NR == 2 { print $4 }')
            [ $(( ${_free:-0} - $(wc -c < "$_s") / 1024 )) -ge $KEEP_KB ] && put "$_s" "$_d" || _left=1
        done
        down
    else
        [ -s $CONF ] && _left=1
        down dead
    fi
    rm -f /data/harmony/net_disk.conf
    state off "${_left:+Some files did not fit on flash or could not be read. The next update brings the themes back, an install from a PC the icon archive}"
    say "the disk is not used any more"
    ;;

start) start ;;
run) run ;;
stop) stop_run; if healthy; then down; else down dead; fi ;;

status)
    if [ -s $CONF ]; then
        read -r _host _port _export < $CONF
        printf 'host=%s\nport=%s\nexport=%s\n' "$_host" "$_port" "$_export"
        # nbd_client took the link away: the server is missing, before the loop above saw it
        if [ -e $LINK ]; then
            cat $STATE
            df -Pk $MNT | awk 'NR == 2 { print "total_kb=" $2; print "free_kb=" $4 }'
        elif grep -q '^state=up' $STATE 2>/dev/null || [ ! -f $STATE ]; then
            echo state=connecting
        else
            cat $STATE
        fi
    elif [ -f $STATE ]; then
        cat $STATE
    else
        echo state=off
    fi
    ;;

*)
    sed -n '6,14p' "$0" >&2
    exit 2
    ;;
esac
