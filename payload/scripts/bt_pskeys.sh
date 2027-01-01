#!/bin/sh
# Loads the settings (PSKEYs) into the Hub's own Bluetooth chip, the CSR8811 on ttyS0, which
# restarts with them at 115200 baud. For init.sh (before hciattach) and hub_sup (before every
# start of hub_btstack --bcsp: a chip that was reset is back at its ROM's settings).
# Nobody else may use the UART. Returns 0 when the chip has the settings.
LOG=/tmp/harmony-init.log
KEYS=/tmp/pskeys.psr
LOCK=/tmp/hub_btstack.lock

[ -f "$LOCK" ] && exit 1 # a helper such as ps5-wake uses the chip
killall -9 hciattach 2>/dev/null && sleep 1 # one that it left holds the UART

# The rate the chip answers at: 115200 when it had its settings before, else that of its ROM
# (bccmd's own). Asked first: psload at the wrong rate waits for every key.
_fast="-b 115200"
_first=""; _second=$_fast
[ -f "$KEYS" ] && { _first=$_fast; _second=""; }
_rate=$_first
_bname=$(bccmd -t bcsp $_rate buildname 2>/dev/null) || {
  _rate=$_second
  _bname=$(bccmd -t bcsp $_rate buildname 2>/dev/null) || {
    echo "$(date) The Bluetooth chip does not answer (bccmd buildname)" >> "$LOG"
    exit 1
  }
}

# The file of this chip and board, made once per boot
if [ ! -f "$KEYS" ]; then
  _mfg=/dev/$(grep mfg /proc/mtd 2>/dev/null | cut -d: -f1)
  _hw_ver=$(sed -n '/hw_ver/{N N N N s/^[^0-9]*\([0-9][0-9]\)/\1/p}' "$_mfg" 2>/dev/null)
  case "$_bname" in
    *A06*) _pskeys=csr8811-a06.psr ;;
    *A08*) case "$_hw_ver" in
      00.40) _pskeys=csr8811-a08-pb1.psr ;;
      *)     _pskeys=csr8811-a08.psr ;;
    esac ;;
    *)
      echo "$(date) Bluetooth cannot start: no key file is known for this chip ($_bname)" >> "$LOG"
      exit 1 ;;
  esac
  if [ -f "/lib/firmware/$_pskeys" ]; then
    cat "/lib/firmware/$_pskeys" > "$KEYS.new"
  else
    # The stock file is gone (a factory reset by the kernel of v4.0.0 erased it, #602):
    # its board settings alone (26 MHz clock, BCSP, 115200 baud, sleep, clock request,
    # TX power, crystal trim) are enough to attach; CSR's ROM patches are missing
    echo "$(date) Bluetooth: /lib/firmware/$_pskeys (stock firmware) is missing, starting with the basic settings, without the chip's patches (docs/FIRST_INSTALL_HUB.md)" >> "$LOG"
    case "$_pskeys" in
      *-a08.psr)     _keys="0x0021=0x0004 0x0017=0x0004 0x01f6=0x0019" ;;
      *-a08-pb1.psr) _keys="0x0021=0x0014 0x01f6=0x0035" ;;
      *)             _keys="0x0021=0x0014" ;;
    esac
    echo "&0x01ea = 0x0001 0xc200" > "$KEYS.new"
    for _k in 0x01fe=0x6590 0x01f9=0x0001 0x2578=0x0008 0x0246=0x0000 $_keys; do
      echo "&${_k%=*} = ${_k#*=}" >> "$KEYS.new"
    done
  fi
  for _i in 1 2 3 4 5; do
    [ -f /sys/class/net/ath0/address ] && break
    sleep 1
  done
  cat /sys/class/net/ath0/address 2>/dev/null | sed 's/\([0-9a-f][0-9a-f]\):\([0-9a-f][0-9a-f]\):\([0-9a-f][0-9a-f]\):\([0-9a-f][0-9a-f]\):\([0-9a-f][0-9a-f]\):\([0-9a-f][0-9a-f]\).*/\&0x0001 = 0x\4 0x\5\6 0x\3 0x\1\2/' >> "$KEYS.new"
  mv "$KEYS.new" "$KEYS"
fi

[ -f "$LOCK" ] && exit 1
bccmd -t bcsp $_rate psload -r "$KEYS" 2>/dev/null
_rc=$?
sleep 1
exit $_rc
