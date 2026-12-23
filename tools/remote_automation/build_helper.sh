#!/bin/sh
# Builds ui_inject.armv5, the on-remote input helper that 950ui.py installs in /tmp on a Harmony
# Elite 950. It includes the firmware's own protocol header, so the helper and remote_ui always
# share one definition (payload/source/remote/remote_automation_protocol.h).
#
# CC must name the ARMv5 uClibc compiler. Tested: Bootlin armv5-eabi--uclibc--stable 2017.05
# (gcc 5.4.0, 32-bit time_t), the compiler of the 950's static handset remote_ui. For example:
#   CC=/path/to/armv5-eabi--uclibc--stable/bin/arm-buildroot-linux-uclibcgnueabi-gcc \
#       tools/remote_automation/build_helper.sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)

if [ -z "${CC:-}" ]; then
    echo "build_helper.sh: set CC to the ARMv5 uClibc compiler (see the comment at the top)" >&2
    exit 2
fi

# Built from inside the folder with a relative source name, so the output does not depend on
# where the checkout lives
cd "$here"
"$CC" -static -Os -Wall -Wextra -Werror -I"$repo/payload/source/remote" \
    -o ui_inject.armv5 ui_inject.c
echo "Built $here/ui_inject.armv5"
md5sum ui_inject.armv5 2>/dev/null || true
