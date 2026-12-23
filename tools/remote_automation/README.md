# Harmony 950 input control

This is a command-line controller for a Harmony Elite 950 connected over USB Ethernet, allowing you (or an AI agent) to tap, swipe, press keys and jump straight to named screens on the remote, with a receipt from `remote_ui` for every action.

The handset must be running Harmony-NG `remote_ui` with the v1 input automation service. The helper connects to the handset's root-only local socket and writes real evdev events after the UI acquires both input devices. The stock Logitech kernel is sufficient.

From ARES, in this folder (PowerShell):

```powershell
python 950ui.py install
python 950ui.py state
python 950ui.py destinations
python 950ui.py go graphic-themes
python 950ui.py go activities
python 950ui.py key activities 1100
python 950ui.py tap 100 105
python 950ui.py key rockerdown
python 950ui.py key devices
python 950ui.py drag 120 245 120 115 400 150
python 950ui.py fling 120 105 120 250 180
python 950ui.py swipe 200 150 40 150 180
python 950ui.py shot live.png
```

`install` verifies the local binary's hash on the 950 before atomically replacing `/tmp/ui_inject`. Commands also reinstall the helper when the digest preflight reports it is missing or outdated (for example after reboot). A failed input or lost connection never triggers an automatic action replay. `state` reads state without acquiring input or waking the display. Actions wake the UI and wait for readiness, then release both grabs on completion. `do` runs a validated sequence within one renewable lease, for example:

```powershell
python 950ui.py do "down 120 245; move 120 115 400; sleep 150; up; state"
```

Each complete contact or key press receives a JSON response from the running UI. A successful input receipt shows the actual down/up coordinates, motion-frame count or key code, and the view, selection, menu and scroll state. Check `ready` and `settled` before interpreting a screenshot or planning the next action, and check the resulting view/selection/offset against the intended navigation. A completed contact may still leave a transition or other asynchronous work in progress. `shot` explicitly captures the displayed framebuffer page.

`go DESTINATION` uses a native direct screen entry and presents the destination without simulating touch or key input or drawing intermediate screens. `destinations` lists the available names. For example, `go graphic-themes` opens the picker with its normal data and parent-navigation context, and `go device INDEX` opens the command list of a zero-based device index. An unavailable screen or active modal/workflow is refused. Direct jumps cannot change a setting, switch equipment or open destructive confirmation dialogs. Their receipt has `status` `jumped`, a destination identifier, and the current UI state. Multiple direct jumps can share a `do` lease:

```powershell
python 950ui.py do "go preferences; go activities; go graphic-themes; go activities"
```

The lease is renewed by commands, expires after 60 seconds without a request, and releases automatically if the controller disconnects. Only one controller can act at a time. Avoid touching the remote during automation because physical and injected events share the same input stream. Keys capable of controlling equipment require `--rf`; the bottom navigation keys are accepted without it only in verified local contexts. Touching activity or command tiles can also operate equipment. A receipt verifies handling by `remote_ui`; RF delivery is a separate outcome.

## Building the helper

`950ui.py` installs `ui_inject.armv5`, which must sit next to it. It isn't kept in the repository; build it on a Linux or WSL host from a clone:

```bash
CC=/path/to/armv5-eabi--uclibc--stable/bin/arm-buildroot-linux-uclibcgnueabi-gcc \
    tools/remote_automation/build_helper.sh
```

The helper includes the firmware's own `payload/source/remote/remote_automation_protocol.h`, so it always matches the `remote_ui` built from the same commit. It was tested with the Bootlin ARMv5 uClibc **2017.05** toolchain (gcc 5.4.0, 32-bit `time_t`), the compiler of the 950's static handset `remote_ui`; give that compiler as `CC`. The build is static, `-Os -Wall -Wextra -Werror`.

To use a build from a clone, copy `950ui.py` and the new `ui_inject.armv5` to the folder you run it from (or run it in place), then `python 950ui.py install`. `install` and the per-command digest check compare the helper on the 950 with the local `ui_inject.armv5`, so a stale copy on the remote is replaced.

## Tests

Run `python -B tools/remote_automation/test_950ui.py` (Python 3.13) for the host parser, RF guard, receipt and PNG regression tests. The firmware side is covered by `tests/test_remote_automation.c` in test group `60-remote`.
