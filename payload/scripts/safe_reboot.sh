#!/bin/sh
# Safe reboot script for Harmony Hub (Atheros AR9330)
# Prevents warm reset SPI arbiter / NOR flash bus lockups.

# The last update could not write the Linux 6.18 kernel and the kernel partition holds no
# bootable kernel (update.sh apply_kernel6): a restart would not come back. Refused (nothing
# stopped) unless --force. Exit 0: the API routes call "safe_reboot.sh || reboot -f".
if [ -e /tmp/harmony_kernel_incomplete ] && [ "$1" != "--force" ]; then
  echo "safe_reboot: the kernel partition is incomplete (the last update could not write it): not restarting. Run the update again, or the install tool from a PC; --force restarts anyway." >&2
  exit 0
fi

# Kernel module packages for the system an update staged for this restart (docs/KERNEL_PACKAGES.md):
# the root file system it brings may leave out drivers this Hub uses (USB storage, which the next
# boot needs when the data are on a stick), and an update by an update.sh that did not know
# packages did not fetch them. update.sh kpkg-sync returns at once when nothing is staged, nothing
# is used, or the update fetched them (apply_kernel6). Before anything stops: it downloads.
# When it fails and the Hub reaches its data (a USB stick) or its network (a USB Wi-Fi adapter)
# only with such a package, the Hub does not restart: the new system would start without them, and
# the old one still runs. The services the update stopped start again, and the reason is shown as
# the update's error (hub_daemon: state=failed, the first "[-]" line of the log). The next restart
# tries again; --force restarts anyway. Exit 0 as above.
if [ -f /cache/kernel6/rootfs.sqfs ] && [ -x /data/harmony/update.sh ] && grep -q 'kpkg-sync' /data/harmony/update.sh 2>/dev/null; then
  if ! /data/harmony/update.sh kpkg-sync > /tmp/kpkg_sync.log 2>&1 < /dev/null && [ "$1" != "--force" ] &&
     { [ -s /cache/kernel6/usb-storage ] || [ -e /tmp/harmony_wifi_adapter ]; }; then
    _why=$(sed -n 's/^\[-\] //p' /tmp/kpkg_sync.log 2>/dev/null | sed -n 1p)
    _msg="[-] Not restarted: the update is installed, but its new system needs a driver package for the USB stick or the USB Wi-Fi adapter this Hub uses, and that package is missing: ${_why:-kpkg-sync failed.} The old system keeps running. Restart the Hub to try again."
    echo "$_msg" >&2
    echo "$_msg" > /tmp/update_apply.log 2>/dev/null
    _run=$(sed -n 's/^run=//p' /tmp/hub_update.state 2>/dev/null | sed -n 1p)
    { echo "state=failed"; [ -z "$_run" ] || echo "run=$_run"; } > /tmp/hub_update.state.tmp 2>/dev/null &&
      mv -f /tmp/hub_update.state.tmp /tmp/hub_update.state 2>/dev/null
    rm -f /tmp/hub_updating.flag 2>/dev/null
    if [ -e /tmp/harmony_stop ]; then
      rm -f /tmp/harmony_stop 2>/dev/null
      [ -x /data/harmony/init.sh ] && /data/harmony/init.sh restart >/dev/null 2>&1 </dev/null &
    fi
    exit 0
  fi
fi

# 0. Stop the init.sh supervisor loops first: they restart a killed daemon after 5 s, which would
#    put hub_rf back on /dev/rfspi inside the reboot window below (same steps as "init.sh stop")
touch /tmp/harmony_stop 2>/dev/null || true
for _spid in $(cat /tmp/harmony_supervisors.pid 2>/dev/null); do
  kill -9 "$_spid" 2>/dev/null || true
done
rm -f /tmp/harmony_supervisors.pid 2>/dev/null || true

# 1. Terminate RF and background workers immediately to release /dev/rfspi and Bluetooth UART
killall -9 hub_rf hub_btstack hub_daemon 2>/dev/null || true

# A requested reboot is not a failed boot: keep it out of the emergency recovery counter
rm -f /data/harmony/reboot_counter 2>/dev/null || true

# The network disk while the network is still there (at most 20 s: its server may be gone)
[ -s /data/harmony/net_disk.conf ] && [ -f /data/harmony/net_disk.sh ] &&
  timeout 20 sh /data/harmony/net_disk.sh stop >/dev/null 2>&1

# 2. Wait for in-flight SPI hardware transactions to complete
sleep 2

# 3. Flush write buffers to NOR flash
/cache/bin/sync 2>/dev/null || sync 2>/dev/null || true
# Allow JFFS2 eraseblock garbage collection and flash sector erasures to settle
sleep 6

# 4. Remount overlay, jffs2 and ext4 filesystems read-only to commit clean superblocks.
#    Hardcoded /data and /cache miss /mnt/data (stock 2.6.31), /overlay (Linux 6.18), and
#    /flash or /usb (USB stick layouts). On Linux 6.18, / is an overlayfs backed by
#    /overlay/upper that keeps /overlay and /cache (both mtd:data) EBUSY; stop the
#    jffs2_gcd_mtdN kernel thread then (as hub_util.c restore_remount_ro / restore_stop_gc)
#    so background GC erases cannot run right as reboot -f fires.
mtd_num_of() {
  case "$1" in
    /dev/mtdblock[0-9]*) _n="${1#/dev/mtdblock}" ;;
    mtd[0-9]*) _n="${1#mtd}" ;;
    mtd:*)
      _mname="${1#mtd:}"
      _n=$(awk -v want="\"${_mname}\"" '$4 == want { n = $1; sub(/^mtd/, "", n); sub(/:$/, "", n); print n; exit }' /proc/mtd 2>/dev/null)
      ;;
    *) return 1 ;;
  esac
  case "$_n" in
    ''|*[!0-9]*) return 1 ;;
  esac
  echo "$_n"
}

stop_jffs2_gc() {
  _n=$(mtd_num_of "$1") || return 0
  _gc="jffs2_gcd_mtd${_n}"
  _gcpids=""
  for _st in /proc/[0-9]*/stat; do
    [ -r "$_st" ] || continue
    _pid=${_st#/proc/}
    _pid=${_pid%/stat}
    case "$(cat "$_st" 2>/dev/null)" in
      "$_pid ($_gc) Z "*) ;;
      "$_pid ($_gc) "*) _gcpids="$_gcpids $_pid" ;;
    esac
  done
  [ -n "$_gcpids" ] || return 0
  for _p in $_gcpids; do
    kill -9 "$_p" 2>/dev/null || true
  done
  _i=0
  while [ "$_i" -lt 20 ]; do
    _still=""
    for _p in $_gcpids; do
      case "$(cat "/proc/$_p/stat" 2>/dev/null)" in
        "$_p ($_gc) Z "*|"") ;;
        "$_p ($_gc) "*) _still=1 ;;
      esac
    done
    [ -z "$_still" ] && break
    sleep 0.1 2>/dev/null || sleep 1
    _i=$((_i + 1))
  done
}

_has_overlay=0
_jffs2_rw=""
_ext4_rw=""
_mounts=$(cat /proc/mounts 2>/dev/null || true)
while read -r _src _dir _type _opts _rest; do
  [ -n "$_dir" ] || continue
  case ",$_opts," in *,ro,*) continue ;; esac
  case "$_type" in
    overlay)
      _has_overlay=1
      mount -o remount,ro "$_dir" 2>/dev/null || true
      ;;
    jffs2)
      _jffs2_rw="$_jffs2_rw
$_src $_dir"
      ;;
    ext4)
      _ext4_rw="$_ext4_rw
$_dir"
      ;;
  esac
done <<EOF
$_mounts
EOF

while read -r _src _dir; do
  [ -n "$_dir" ] || continue
  if ! mount -o remount,ro "$_dir" 2>/dev/null && [ "$_has_overlay" = 1 ]; then
    stop_jffs2_gc "$_src"
  fi
done <<EOF
$_jffs2_rw
EOF

for _dir in $_ext4_rw; do
  mount -o remount,ro "$_dir" 2>/dev/null || true
done

# 5. Final sync and reset
sync 2>/dev/null || true
sleep 3
reboot -f
