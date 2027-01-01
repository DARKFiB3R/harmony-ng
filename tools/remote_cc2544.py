#!/usr/bin/env python3
"""The radio firmware (CC2544) of a Linux 6.18 screen remote, over its USB cable.

    remote_cc2544.py read FILE         saves the radio's 32 KB flash
    remote_cc2544.py fast BACKUP       saves the flash as BACKUP, then installs the fast receive loop
                                       (tools/cc2544) for faster transfers to the remote
    remote_cc2544.py restore BACKUP    writes the firmware of BACKUP back

    --host root@192.168.2.1            where the remote answers ssh (its USB network address)
    --ssh "ssh -i key"                 the ssh command

Leave the cable in, which also powers the remote, until the tool is done; the radio is off for
about a minute for each step. A write that was cut leaves a remote without radio, not a dead one:
"restore BACKUP" repairs it. Pairings are kept. The firmware is Logitech's: BACKUP is yours alone.
"""
import argparse
import pathlib
import shlex
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent / "cc2544"))
import patch  # noqa: E402

FLASH, FIRMWARE = 32 * 1024, 28 * 1024

# remote_ui holds the hardware watchdog (about 60 s, it cannot be stopped): it is fed here meanwhile.
# Only one program can have it open and remote_ui tries once, so the feeder ends before remote_ui
# starts; else nobody feeds it and the remote restarts a minute later. The script runs detached from ssh, so a cut link does not cut a write.
SCRIPT = r'''
cd /tmp; exec > /tmp/cc2544.log 2>&1
restore() {
    rmmod harmony_cc2544_prog; modprobe harmony_cc2544 || insmod /lib/modules/$(uname -r)/updates/harmony_cc2544.ko
    rm -f /tmp/feed; wait $feeder; rm -f /tmp/remote_stop; pkill -CONT init.sh
}
touch /tmp/remote_stop; pkill -STOP init.sh; killall remote_ui; sleep 1; killall -9 remote_ui 2>/dev/null
touch /tmp/feed; ( exec 9>/dev/watchdog; while [ -e /tmp/feed ]; do printf x >&9; sleep 1; done ) & feeder=$!
rmmod harmony_cc2544
modprobe harmony_cc2544_prog || insmod /lib/modules/$(uname -r)/updates/harmony_cc2544_prog.ko || { restore; echo FAILED no programmer; exit; }
sleep 1; r="FAILED the radio's flash was not read"
if [ -f /tmp/cc2544.new ]; then
    for t in 1 2 3; do
        dd if=/tmp/cc2544.new of=/dev/rffw bs=28672 count=1
        dd if=/dev/rffw of=/tmp/cc2544.bin bs=1024 count=32
        head -c 28672 /tmp/cc2544.bin | cmp - /tmp/cc2544.new && { r=DONE; break; }
        r="FAILED the firmware read back differs"
    done
else
    dd if=/dev/rffw of=/tmp/cc2544.bin bs=1024 count=32 && dd if=/dev/rffw of=/tmp/cc2544.2 bs=1024 count=32 &&
        cmp /tmp/cc2544.bin /tmp/cc2544.2 && r=DONE
fi
restore; echo "$r"
'''


class Remote:
    def __init__(self, ssh, host):
        self.cmd = [*shlex.split(ssh), "-o", "ConnectTimeout=10", host]

    def run(self, command, data=None, timeout=60):
        return subprocess.run([*self.cmd, command], input=data, capture_output=True, timeout=timeout, check=True).stdout

    def program(self, image=None):
        """writes image (28 KB) if given; returns the whole flash as read back"""
        self.run("cat > /tmp/cc2544.sh", SCRIPT.encode())
        self.run("rm -f /tmp/cc2544.new /tmp/cc2544.bin /tmp/cc2544.log")
        if image:
            self.run("cat > /tmp/cc2544.new", image)
            if self.run("cat /tmp/cc2544.new") != image:
                raise SystemExit("the firmware did not arrive whole; nothing was written")
        self.run("setsid sh /tmp/cc2544.sh </dev/null >/dev/null 2>&1 &")
        log = self.run("for i in $(seq 120); do grep -qE '^(DONE|FAILED)' /tmp/cc2544.log && break; sleep 1; done;"
                       " cat /tmp/cc2544.log", timeout=150).decode()
        if not log.strip().endswith("DONE"):
            raise SystemExit(f"{log}\nnot done: see above. 'restore BACKUP' repairs a cut write")
        flash = self.run("cat /tmp/cc2544.bin")
        self.run("rm -f /tmp/cc2544.sh /tmp/cc2544.new /tmp/cc2544.bin /tmp/cc2544.2 /tmp/cc2544.log")
        if len(flash) != FLASH:
            raise SystemExit(f"{len(flash)} bytes read instead of {FLASH}")
        return flash


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("action", choices=("read", "fast", "restore"))
    p.add_argument("file", type=pathlib.Path)
    p.add_argument("--host", default="root@192.168.2.1")
    p.add_argument("--ssh", default="ssh")
    a = p.parse_args()
    remote = Remote(a.ssh, a.host)
    if a.action == "restore":
        image = a.file.read_bytes()
        if len(image) != FLASH or not patch.stock_ok(image):
            raise SystemExit(f"{a.file} is not a backup of the stock firmware")
        remote.program(image[:FIRMWARE])
        print("the stock radio firmware is back")
        return
    if a.file.exists():
        raise SystemExit(f"{a.file} exists already: choose another name, it may be the only backup")
    flash = remote.program()
    a.file.write_bytes(flash)
    print(f"radio flash saved as {a.file}")
    if a.action == "fast":
        remote.program(patch.patched(flash))
        print(f"the fast receive loop is installed. Keep {a.file}: only it brings the stock firmware back")


if __name__ == "__main__":
    main()
