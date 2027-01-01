"""cc2544_fw.c against patch.py, for the tests with a dump"""
import pathlib
import subprocess
import tempfile


def test_c(stock, new):
    """the devices' own patcher (cc2544_fw.c) makes the same bytes, and the stock ones again"""
    src = pathlib.Path(__file__).resolve().parents[2] / "payload/source"
    with tempfile.TemporaryDirectory() as d:
        main_c = pathlib.Path(d, "main.c")
        main_c.write_text('''#include <stdlib.h>
#include <string.h>
#define CC2544_REMOTE
#define CC2544_HUB
#include "cc2544_fast.h"
int main(int argc, char **argv) {
    static uint8_t in[CC2544_FW_SIZE], fw[CC2544_FW_SIZE];
    const cc2544_change_t *changes[] = { &cc2544_remote, &cc2544_hub };
    bool fast;
    if (argc != 2 || fread(in, 1, sizeof(in), stdin) != sizeof(in)) return 1;
    for (int i = 0; i < 2; i++) {
        memcpy(fw, in, sizeof(fw));
        if (cc2544_fw_patch(changes[i], fw, atoi(argv[1]), &fast)) return fwrite(fw, 1, sizeof(fw), stdout) != sizeof(fw);
    }
    return 1;
}''')
        exe = pathlib.Path(d, "patch")
        subprocess.run(["cc", "-Wall", f"-I{src}", main_c, src / "cc2544_fw.c", src / "sha256.c", "-o", exe], check=True)

        def run(image, fast):
            return subprocess.run([exe, str(fast)], input=image, capture_output=True)
        firmware = stock[:len(new)]
        assert run(firmware, 1).stdout == new == run(new, 1).stdout
        assert run(firmware, 0).stdout == firmware == run(new, 0).stdout
        assert run(firmware, -1).stdout == firmware and run(new, -1).stdout == new
        bad = bytearray(firmware)
        bad[0x100] ^= 1
        assert run(bytes(bad), 1).returncode == 1
    print("cc2544_fw.c: the same firmware")
