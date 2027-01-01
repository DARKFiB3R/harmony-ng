#!/bin/sh
# A disk on the network (NBD with ext4) for files that are large and that the Hub can do without:
# all icons, the plugins' programs, the remote themes and the screen preview of the web UI, and, on a
# 32 MB Hub, the downloads of an update (update.sh). Linux 6.18 system only. Design and limits:
# docs/NET_DISK.md.
#
#   net_disk.sh probe HOST PORT EXPORT          what the disk holds: content=empty|ours|other
#   net_disk.sh setup HOST PORT EXPORT [erase]  use this disk from now on. An empty one is formatted,
#                                               one with other data only with "erase". Not while
#                                               another disk is in use; as off, not during an update
#   net_disk.sh off                             stop using it: the files go back to flash. Exit 4 and
#                                               still in use when icons and plugins do not fit there
#   net_disk.sh start                           in the background: keeps it mounted (init.sh)
#   net_disk.sh stop                            unmount it until the next start (safe_reboot.sh)
#   net_disk.sh status                          state=..., for GET /api/net-disk
#
# $LINK is there only while the disk answers: every reader opens its files through it, so without
# the server it finds no file and goes on, where it would wait on the mount itself. nbd_client takes
# the link away as soon as the kernel misses an answer, and puts it back with the new connection.
#
# Uploaded icons, the icons in use and plugins leave a link on flash in their place (through $LINK):
# the Hub still knows what it has while the disk is away. What has no link any more was deleted.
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

# the processes of plugins that run from the disk: it cannot be unmounted under them
disk_users() {
    for _p in $(ls -l /proc/[0-9]*/exe /proc/[0-9]*/cwd /proc/[0-9]*/fd/* 2>/dev/null |
                sed -n 's|.* /proc/\([0-9]*\)/.* -> /tmp/netdisk\.mnt.*|\1|p' | sort -u); do
        tr '\000' '\n' 2>/dev/null < "/proc/$_p/environ" | grep -q '^HARMONY_PLUGIN_ID=' && echo "$_p"
    done
}

# hub_daemon stops them once the link is gone (plugin_mgr.c); what is left after that is killed
release() {
    _i=0
    while [ -n "$(disk_users)" ] && [ $_i -lt 8 ]; do sleep 1; _i=$((_i + 1)); done
    for _p in $(disk_users); do kill -9 "$_p" 2>/dev/null; done
}

# everything off the device. "dead": no server, so the kernel gives up what waits for it first
down() {
    rm -f /tmp/netdisk
    [ "$1" = dead ] && [ -e $SYS/pid ] && "$BIN/nbd_client" disconnect 0
    if mounted; then
        umount $MNT 2>/dev/null || { release; umount $MNT 2>/dev/null; } || umount -l $MNT
    fi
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

plugin_action() {
    wget -q -T 15 -O /dev/null --header "Content-Type: application/json" \
        --post-data "{\"id\":\"$1\",\"action\":\"$2\"}" http://127.0.0.1:8089/api/plugins/action 2>/dev/null
}

# as in update.sh: hub_daemon gives each process of a plugin HARMONY_PLUGIN_ID
plugin_runs() {
    for _pe in /proc/[0-9]*/environ; do
        tr '\000' '\n' 2>/dev/null < "$_pe" | grep -qx "HARMONY_PLUGIN_ID=$1" && return 0
    done
    return 1
}

# same_tree A B: both folders hold the same files
same_tree() {
    [ "$(cd "$1" && find . -type f -exec md5sum {} \; | sort)" = "$(cd "$2" && find . -type f -exec md5sum {} \; | sort)" ]
}

# move_plugin ID disk|flash: its folder goes there, and it stands still meanwhile. .ID.old is what
# hub_daemon puts back after a power cut (recover_replaced_dir)
move_plugin() {
    _here=/data/harmony/plugins/$1
    _old=/data/harmony/plugins/.$1.old
    _disk=$MNT/plugins/$1
    _runs=
    if plugin_runs "$1"; then
        _runs=1
        plugin_action "$1" stop || return 1
        _i=0
        while plugin_runs "$1" && [ $_i -lt 10 ]; do sleep 1; _i=$((_i + 1)); done
    fi
    _ok=1
    if [ "$2" = disk ]; then
        mkdir -p $MNT/plugins && rm -rf "$MNT/plugins/$1" && cp -a "$_here" "$_disk" && sync &&
            same_tree "$_here" "$_disk" && mv "$_here" "$_old" && ln -s "$LINK/plugins/$1" "$_here" && _ok=0
    else
        rm -rf "/data/harmony/plugins/.$1.back"
        cp -a "$_disk" "/data/harmony/plugins/.$1.back" && same_tree "$_disk" "/data/harmony/plugins/.$1.back" &&
            mv "$_here" "$_old" && mv "/data/harmony/plugins/.$1.back" "$_here" && _ok=0
        rm -rf "/data/harmony/plugins/.$1.back"
    fi
    [ -e "$_here" ] || { [ -e "$_old" ] && mv "$_old" "$_here"; }
    rm -rf "/data/harmony/plugins/.$1.old"
    [ -n "$_runs" ] && plugin_action "$1" start
    return $_ok
}

# icons FOLDER: the images of /data/harmony/FOLDER to the disk, each with a link in its place
icons_to_disk() {
    for _f in "/data/harmony/$1"/*.png; do
        [ -f "$_f" ] && [ ! -L "$_f" ] || continue
        _n=${_f##*/}
        put "$_f" "$MNT/$1/$_n" && ln -s "$LINK/$1/$_n" "$_f.link" && mv -f "$_f.link" "$_f" || { rm -f "$_f.link"; return 1; }
        # the web UI folder can hold a second copy of an uploaded one
        [ "$1" = custom_icons ] && rm -f "/cache/www/assets/icons/$_n"
    done
    return 0
}

# what was deleted on the Hub, maybe while the disk was away
drop_deleted() {
    for _f in $MNT/custom_icons/*.png $MNT/stock_icons/*.png; do
        [ -f "$_f" ] || continue
        _n=${_f#"$MNT"/}
        [ -e "/data/harmony/$_n" ] || [ -L "/data/harmony/$_n" ] || rm -f "/tmp/netdisk.mnt/$_n"
    done
    for _f in $MNT/plugins/*; do
        _n=${_f##*/}
        [ -d "$_f" ] && [ ! -L "/data/harmony/plugins/$_n" ] && [ ! -e "/data/harmony/plugins/.$_n.old" ] &&
            [ ! -L "/data/harmony/plugins/.$_n.old" ] && rm -rf "/tmp/netdisk.mnt/plugins/$_n"
    done
    return 0
}

# an update moves plugins and replaces files itself
updating() {
    _u=$(cat /tmp/ota_update.lock/pid 2>/dev/null)
    [ -n "$_u" ] && kill -0 "$_u" 2>/dev/null
}

# what an install from a PC, or an update without the disk, left on flash goes to the disk
adopt() {
    updating && return 0
    icons_to_disk custom_icons
    icons_to_disk stock_icons
    for _d in /data/harmony/plugins/*; do
        _id=${_d##*/}
        [ -d "$_d" ] && [ ! -L "$_d" ] && [ -f "$_d/manifest.json" ] || continue
        # an install that runs
        [ -e "/data/harmony/plugins/.$_id.new" ] || [ -e "/data/harmony/plugins/.$_id.old" ] && continue
        move_plugin "$_id" disk || say "plugin $_id stays on flash"
    done
    drop_deleted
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
    mount -t ext4 -o noatime,nosuid,nodev,errors=remount-ro $DEV $MNT ||
        { fail error "The disk could not be mounted"; return 1; }
    mkdir -p $MNT/www $MNT/ota
    # the link first: a file that moves is always there, on flash or through the link
    ln -sfn $MNT $LINK
    state up ""
    if [ -n "$_again" ]; then
        mkdir -p /data/harmony/custom_icons
        for _f in $MNT/custom_icons/*.png; do
            _n=/data/harmony/custom_icons/${_f##*/}
            [ -f "$_f" ] && [ ! -e "$_n" ] && [ ! -L "$_n" ] && ln -s "$LINK/custom_icons/${_f##*/}" "$_n"
        done
    fi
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

nap() { [ -n "$_stop" ] || { sleep "$1" & wait $!; }; }

# 0 while the mounted disk answers and takes writes. The read goes past the cache
healthy() {
    mounted && dd if=$DEV of=/dev/null bs=4096 count=1 iflag=direct 2>/dev/null &&
        ! grep "^$DEV $MNT " $MOUNTS | cut -d' ' -f4 | tr ',' '\n' | grep -qxE 'ro|emergency_ro'
}

run() {
    # a stop waits for the file or plugin that moves
    _stop=
    trap '_stop=1; kill $! 2>/dev/null' TERM
    while [ -z "$_stop" ] && [ -s $CONF ] && read -r _host _port _export < $CONF && args_ok "$_host" "$_port" "$_export"; do
        if ! mounted; then
            up "$_host" "$_port" "$_export"
            # each try asks the update source
            grep -q '^state=no-package' $STATE && nap 600
        elif healthy; then
            adopt
        else
            say "the disk is lost, its files are away until it is back"
            state connecting "The server does not answer"
            down dead
        fi
        nap $EVERY
    done
}

running() {
    _p=$(cat $PIDFILE 2>/dev/null)
    [ -n "$_p" ] && grep -q net_disk "/proc/$_p/cmdline" 2>/dev/null
}

stop_run() {
    if running; then
        kill "$_p" 2>/dev/null
        _i=0
        while running && [ $_i -lt 15 ]; do sleep 1; _i=$((_i + 1)); done
        running && kill -9 "$_p" 2>/dev/null
    fi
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
    updating && { say "an update runs: try again after it" >&2; exit 1; }
    # the links on flash lead to the files of the disk in use
    if [ -s $CONF ] && read -r _host _port _export < $CONF && [ "$_host $_port $_export" != "$2 $3 $4" ]; then
        say "a disk is in use: turn it off first" >&2
        exit 1
    fi
    stop_run
    down
    state connecting ""
    attach "$2" "$3" "$4" || { start; exit 1; }
    _has=$(content)
    if [ "$(cat $SYS/ro)" = 1 ]; then
        fail error "The server does not allow writing to this disk"
        down; start; exit 1
    fi
    if [ "$_has" = empty ] || { [ "$_has" = other ] && [ "$5" = erase ]; }; then
        _kb=$(( $(cat $SYS/size) / 2 ))
        [ $_kb -gt $MAX_KB ] && _kb=$MAX_KB
        _uuid=$(own_uuid) && "$BIN/mke2fs" -q -F -t ext4 -m 0 -L hng-net -U "$_uuid" $DEV ${_kb}k < /dev/null ||
            { fail error "The disk could not be formatted"; down; start; exit 1; }
    elif [ "$_has" != ours ]; then
        fail not-ours "The disk holds other data than this Hub's: nothing was changed"
        down; start; exit 3
    fi
    # icons that were uploaded before a factory reset are there again
    _again=1
    use || { down; start; exit 1; }
    echo "$2 $3 $4" > $CONF.new && mv -f $CONF.new $CONF
    start
    say "the disk is in use"
    ;;

off)
    updating && { say "an update runs: try again after it" >&2; exit 1; }
    stop_run
    _left=
    if [ -e $LINK ] && healthy; then
        # icons and plugins cannot be fetched again by themselves: all of them or none
        _need=$(cat $MNT/custom_icons/*.png $MNT/stock_icons/*.png $(find $MNT/plugins -type f 2>/dev/null) 2>/dev/null | wc -c)
        _need=$((_need / 1024))
        _free=$(df -Pk /cache/www | awk 'NR == 2 { print $4 }')
        _ok=1
        if [ $(( ${_free:-0} - _need )) -ge $KEEP_KB ]; then
            _ok=0
            for _f in /data/harmony/custom_icons/*.png /data/harmony/stock_icons/*.png; do
                [ -L "$_f" ] && [ -f "$_f" ] || continue
                cp "$_f" "$_f.back" && cmp -s "$_f" "$_f.back" && mv -f "$_f.back" "$_f" || { rm -f "$_f.back"; _ok=1; break; }
            done
            for _d in /data/harmony/plugins/*; do
                [ $_ok = 0 ] && [ -L "$_d" ] && [ -d "$_d" ] || continue
                move_plugin "${_d##*/}" flash || _ok=1
            done
        fi
        if [ $_ok != 0 ]; then
            state up "Still in use: the icons and plugins on the disk need $_need KB of flash, ${_free:-0} KB are free"
            start
            say "no room on flash for the icons and plugins" >&2
            exit 4
        fi
        drop_deleted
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
    state off "${_left:+Some files did not fit on flash or could not be read. The next update brings the themes back, an install from a PC the icon archive. Icons and plugins that are missing come back when this disk is set up again}"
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
    sed -n '7,15p' "$0" >&2
    exit 2
    ;;
esac
