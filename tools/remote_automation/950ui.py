"""Drive the Harmony Elite 950 from ARES using its local evdev automation service.

    py -3.13 950ui.py install
    py -3.13 950ui.py state
    py -3.13 950ui.py go DESTINATION [DEVICE_INDEX]
    py -3.13 950ui.py destinations
    py -3.13 950ui.py tap X Y [MS]
    py -3.13 950ui.py hold X Y MS
    py -3.13 950ui.py swipe X1 Y1 X2 Y2 [MS] [STILL]
    py -3.13 950ui.py left|right|up|down|scrollup|scrolldown
    py -3.13 950ui.py key NAME|CODE [MS] [--rf]
    py -3.13 950ui.py do "tap 100 100; sleep 200; left"
    py -3.13 950ui.py do "down 120 240; move 120 110 400; sleep 100; up"
    py -3.13 950ui.py log [N]
    py -3.13 950ui.py shot [OUT.png]

Every completed input action returns a JSON receipt from remote_ui, including
observed contact coordinates or key events, current view, focus, scroll position,
readiness and settling status. A receipt verifies UI consumption, not delivery
of an RF command to external equipment. Taps on command and activity tiles can
operate the equipment. Hard keys that can use RF require --rf. Bottom navigation
keys are allowed without --rf only when the handset confirms their local context.

The helper is installed in /tmp and automatically reinstalled if missing or outdated.
Only an explicit shot command captures a framebuffer. During a do sequence,
each action is verified before the next starts; down/move/up form one contact.
"""

import hashlib
import json
import os
from pathlib import Path
import secrets
import shlex
import struct
import subprocess
import sys
import zlib


HERE = Path(__file__).resolve().parent
BINARY = HERE / "ui_inject.armv5"
REMOTE_BIN = "/tmp/ui_inject"
HOST = "root@192.168.2.1"
SSH = ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8",
       "-o", "UserKnownHostsFile=~/.ssh/harmony_ng_known_hosts",
       "-i", os.path.expanduser("~/.ssh/harmony_owner_ed25519"), "-o", "IdentitiesOnly=yes", HOST]

KEYS = {
    "devices": 102, "activities": 364,
    "up": 103, "down": 108, "left": 105, "right": 106,
    "ok": 352, "exit": 174, "menu": 139,
    "info": 358, "guide": 395, "dvr": 389, "power": 116,
    "volup": 115, "voldown": 114, "mute": 113,
    "chup": 402, "chdown": 403, "prev": 412,
    "play": 207, "pause": 119, "record": 167, "ff": 159, "rew": 168, "stop": 128,
    "red": 398, "green": 399, "yellow": 400, "blue": 401,
    "lighton": 148, "lightoff": 149, "plugon": 202, "plugoff": 203,
    "rockerup": 78, "rockerdown": 74,
}
POSSIBLY_LOCAL = {102, 364, 74, 78, 148, 149, 202, 203}
SUPPORTED_CODES = set(KEYS.values())
GESTURES = {
    "left": (200, 170, 40, 170, 180, 0),
    "right": (40, 170, 200, 170, 180, 0),
    "up": (120, 250, 120, 110, 220, 0),
    "down": (120, 110, 120, 250, 220, 0),
    "scrollup": (120, 230, 120, 130, 400, 150),
    "scrolldown": (120, 130, 120, 230, 400, 150),
}
MAX_MS = 10000
MAX_SEGMENTS = 24
HELPER_PREFLIGHT = "ui_inject missing or outdated"
DESTINATIONS = dict(zip((
    "activities", "devices", "activity-commands", "numpad", "favorites", "gestures",
    "settings", "preferences", "display", "controls", "power", "system", "updates", "themes",
    "graphic-themes", "colour-themes", "wallpaper", "theme-schedule", "day-theme", "night-theme", "device",
), range(1, 22)))


def numeric(value, low, high):
    if not value or not value.isascii() or not value.isdecimal():
        raise ValueError(f"expected an integer between {low} and {high}, got {value!r}")
    n = int(value)
    if not low <= n <= high:
        raise ValueError(f"{n} is outside {low}..{high}")
    return n


def xy(x, y):
    return numeric(x, 0, 239), numeric(y, 0, 319)


def key_code(value):
    if value.isascii() and value.isdecimal():
        code = numeric(value, 0, 767)
        if code not in SUPPORTED_CODES:
            raise ValueError(f"key {code} is not in the 950 key map")
        return code
    if value not in KEYS:
        raise ValueError(f"unknown key {value!r}; known: {', '.join(sorted(KEYS))}")
    return KEYS[value]


def checked_tokens(tokens):
    if not tokens or any(not t or any(ord(c) < 32 or ord(c) == 127 for c in t) for t in tokens):
        raise ValueError("empty command or invalid control character")
    return tokens


def canonical(tokens, rf=False):
    cmd, *args = checked_tokens(tokens)
    if cmd == "go" and args and args[0] in DESTINATIONS:
        destination = args[0]
        number = DESTINATIONS[destination]
        if destination == "device" and len(args) == 2:
            return f"go {number} {numeric(args[1], 0, 65535)}"
        if destination != "device" and len(args) == 1:
            return f"go {number}"
        raise ValueError("go device requires a device index; other destinations take no index")
    if cmd in GESTURES and not args:
        return "swipe " + " ".join(map(str, GESTURES[cmd]))
    if cmd in ("tap", "hold") and len(args) in ((2, 3) if cmd == "tap" else (3,)):
        x, y = xy(*args[:2])
        ms = numeric(args[2], 20, MAX_MS) if len(args) == 3 else 60
        return f"{cmd} {x} {y} {ms}"
    if cmd in ("swipe", "drag", "fling") and 4 <= len(args) <= 6:
        x1, y1 = xy(*args[:2])
        x2, y2 = xy(*args[2:4])
        ms = numeric(args[4], 20, MAX_MS) if len(args) >= 5 else (400 if cmd == "drag" else 180 if cmd == "fling" else 250)
        still = numeric(args[5], 0, MAX_MS) if len(args) == 6 else (150 if cmd == "drag" else 0)
        if still:
            still = max(still, 100)
        if ms + still + 12 > MAX_MS:
            raise ValueError("gesture exceeds the 10-second limit")
        return f"swipe {x1} {y1} {x2} {y2} {ms} {still}"
    if cmd == "key" and 1 <= len(args) <= 2:
        code = key_code(args[0])
        ms = numeric(args[1], 20, MAX_MS) if len(args) == 2 else 60
        if code not in POSSIBLY_LOCAL and not rf:
            raise ValueError(f"key {args[0]} ({code}) can operate equipment; add --rf when intended")
        return f"key {code} {ms}"
    if cmd == "state" and not args:
        return "state"
    if cmd == "sleep" and len(args) == 1:
        return f"sleep {numeric(args[0], 0, MAX_MS)}"
    raise ValueError(f"invalid action or arguments: {' '.join(tokens)!r}")


def sequence(text, rf=False):
    """Validate the entire sequence before communicating with the 950."""
    if any(ord(c) < 32 or ord(c) == 127 for c in text):
        raise ValueError("control characters are forbidden in action sequences")
    commands = []
    path = None
    current = None
    duration = 0
    for phrase in text.split(";"):
        words = phrase.split()
        if not words:
            continue
        cmd, *args = words
        if path is None:
            if cmd == "down" and len(args) == 2:
                current = xy(*args)
                path = list(current)
                duration = 12
            else:
                commands.append(canonical(words, rf))
        elif cmd == "up" and not args:
            if len(path) == 2:
                path.extend((*current, 60))
            commands.append("path " + " ".join(map(str, path)))
            path = None
        elif cmd == "move" and len(args) in (2, 3):
            current = xy(*args[:2])
            ms = numeric(args[2], 0, MAX_MS) if len(args) == 3 else 0
            path.extend((*current, ms))
            duration += ms
        elif cmd == "sleep" and len(args) == 1:
            ms = numeric(args[0], 0, MAX_MS)
            path.extend((*current, ms))
            duration += ms
        else:
            raise ValueError("a down contact accepts move, sleep and up only")
        if path is not None and ((len(path) - 2) // 3 > MAX_SEGMENTS or duration > MAX_MS):
            raise ValueError("contact has too many segments or exceeds 10 seconds")
    if path is not None:
        raise ValueError("down requires a matching up in the same sequence")
    if not commands or len(commands) > 100:
        raise ValueError("a sequence requires 1 to 100 complete actions")
    return commands


def md5_local():
    return hashlib.md5(BINARY.read_bytes()).hexdigest()


def run_remote(command, input_data=None, timeout=30):
    return subprocess.run(SSH + [command], input=input_data, capture_output=True, timeout=timeout)


def check_process(p):
    if p.stderr:
        sys.stderr.write(p.stderr.decode(errors="replace"))
    if p.returncode:
        raise SystemExit(p.returncode)


def install(quiet=False):
    data = BINARY.read_bytes()
    wanted = hashlib.md5(data).hexdigest()
    stage = f"{REMOTE_BIN}.new.{secrets.token_hex(8)}"
    script = (f"set -e; umask 077; trap 'rm -f {stage}' EXIT; "
              f"cat > {stage}; test \"$(md5sum {stage} | awk '{{print $1}}')\" = {wanted}; "
              f"chmod 700 {stage}; mv -f {stage} {REMOTE_BIN}; md5sum {REMOTE_BIN}")
    p = run_remote(script, data, timeout=60)
    check_process(p)
    if p.stdout.decode().split()[:1] != [wanted]:
        raise ValueError("helper installation digest mismatch")
    print(f"installed {REMOTE_BIN} ({wanted})", file=sys.stderr if quiet else sys.stdout)


def helper(arguments, input_data=None, timeout=30):
    wanted = md5_local()
    command = (f"if [ \"$(md5sum {REMOTE_BIN} 2>/dev/null | awk '{{print $1}}')\" != {wanted} ]; then "
               f"echo '{HELPER_PREFLIGHT}' >&2; exit 125; fi; "
               f"exec {REMOTE_BIN} " + " ".join(map(shlex.quote, arguments)))
    result = run_remote(command, input_data, timeout)
    # Only retry a failed digest preflight, which occurs before execution.
    # A transport error or input failure can have already performed an action.
    if (result.returncode == 125 and not result.stdout and
            HELPER_PREFLIGHT.encode() in result.stderr.splitlines()):
        install(quiet=True)
        result = run_remote(command, input_data, timeout)
    return result


def act(commands, rf=False):
    args = ["--rf", "run"] if rf else ["run"]
    p = helper(args, ("\n".join(commands) + "\n").encode("ascii"), timeout=15 + 30 * len(commands))
    replies = p.stdout.decode(errors="strict").splitlines()
    for index, line in enumerate(replies):
        if index >= len(commands):
            raise ValueError("unexpected extra UI result")
        result = json.loads(line)
        parts = commands[index].split()
        want = "jumped" if parts[0] == "go" else "state" if parts[0] in ("state", "sleep") else "verified"
        if want == "jumped":
            result["destination"] = next(name for name, target in DESTINATIONS.items() if target == int(parts[1]))
        print(json.dumps({"action": commands[index], **result}, ensure_ascii=False), flush=True)
        if result.get("ok") is not True or result.get("status") != want:
            raise ValueError(f"unexpected UI acknowledgement for {commands[index]}")
        if want == "jumped" and (result.get("jump_target") != int(parts[1]) or
                not result.get("ready") or not result.get("settled")):
            raise ValueError(f"unverified direct destination for {commands[index]}")
    check_process(p)
    if len(replies) != len(commands):
        raise ValueError(f"expected {len(commands)} UI acknowledgements, received {len(replies)}")


def state():
    p = helper(["state"])
    check_process(p)
    value = json.loads(p.stdout)
    if value.get("ok") is not True or value.get("status") != "state":
        raise ValueError("invalid UI state response")
    print(json.dumps(value, ensure_ascii=False))


def write_png(rgb565, path, scale=2, w=240, h=320):
    if len(rgb565) != 2 * w * h or scale < 1:
        raise ValueError("invalid RGB565 image dimensions")
    rows = bytearray()
    for y in range(h):
        line = bytearray()
        for x in range(w):
            v = rgb565[2 * (y * w + x)] | (rgb565[2 * (y * w + x) + 1] << 8)
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            line += bytes((r * 255 // 31, g * 255 // 63, b * 255 // 31)) * scale
        for _ in range(scale):
            rows += b"\x00" + line

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    path.write_bytes(b"\x89PNG\r\n\x1a\n" +
                     chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))


def shot(path):
    p = helper(["shot"])
    check_process(p)
    if len(p.stdout) != 240 * 320 * 2:
        raise ValueError(f"unexpected screenshot size {len(p.stdout)} bytes")
    path.parent.mkdir(parents=True, exist_ok=True)
    write_png(p.stdout, path)
    print(path)


def main(argv):
    if not argv or argv == ["--help"]:
        print(__doc__)
        return
    if argv.count("--rf") > 1:
        raise ValueError("--rf may appear only once")
    rf = "--rf" in argv
    argv = [a for a in argv if a != "--rf"]
    cmd, *args = checked_tokens(argv)
    if cmd == "install" and not args and not rf:
        install()
    elif cmd == "destinations" and not args and not rf:
        print("\n".join(name + (" INDEX" if name == "device" else "") for name in DESTINATIONS))
    elif cmd == "state" and not args and not rf:
        state()
    elif cmd == "shot" and len(args) <= 1 and not rf:
        shot(Path(args[0]) if args else HERE / "shots" / "live.png")
    elif cmd == "log" and len(args) <= 1 and not rf:
        count = numeric(args[0], 1, 1000) if args else 40
        p = run_remote(f"/data/busybox tail -n {count} /tmp/remote_ui.log")
        check_process(p)
        print(p.stdout.decode(errors="replace"), end="")
    elif cmd == "do" and args:
        act(sequence(" ".join(args), rf), rf)
    else:
        act([canonical(argv, rf)], rf)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(f"950ui: {exc}")
