#!/usr/bin/env python3
"""Runs the main loop of the stock and of the patched CC2544 firmware with the same radio answers:
both must give the host the same frames, and send the same ones. Needs the firmware of a remote.

    test_patch.py STOCK.bin
"""
import concurrent.futures
import pathlib
import random
import subprocess
import sys
import tempfile

from emu8051 import MPAGE, SP, Cpu
from patch import patched

ADDR = 5            # address byte of the remote
US = 32             # cycles per microsecond
TICK = 30278


class Chip:
    """answers: one per poll: bytes (payload of the ACK), b"" (empty ACK) or None (no ACK).
    sends: {time in ms: frame of the host}"""

    def __init__(self, image, answers, sends=None, spi_us=330, air_us=500, host_us=80, pitch_us=430):
        c = self.c = Cpu(image)
        self.answers, self.sends = list(answers), sorted((sends or {}).items())
        self.spi_us, self.air_us, self.host_us, self.pitch_us = spi_us, air_us, host_us, pitch_us
        self.fifo, self.txfifo, self.air, self.host = [], [], [], []
        self.done = None
        self.irqf = 0
        self.cs, self.byte_ready, self.out, self.inp, self.count = 1, 0, [], b"", 0
        self.sleep = 0
        self.dma, self.taken, self.p0ifg = [None, None], 0, 0
        c.sfr[0xA8], c.sfr[SP] = 0x80, 0xC1
        self.rx, self.burst, self.overflow, self.hub = False, [], 0, None
        self.stuck = ()         # polls that never end by themselves
        c.sfr[MPAGE], c.ram[0x10], c.ram[0x17] = 6, 0x80, 1
        c.x[1], c.x[2], c.x[4], c.x[5], c.x[6], c.x[0x3F6] = 2, 0x35, 1, 3, 1, 1
        c.x[0x8B:0x90] = bytes([1, 2, 3, 4, ADDR])
        c.x[0x6001], c.x[0x6012:0x6014] = 0x82, b"\x40\x06"
        r, w = c.sfr_read, c.sfr_write
        c.x[0x610:0x616] = bytes([0x86, 0, 0, 0x50, 0x61, 33])
        c.x[0x6E2:0x6E4], c.x[0x6E6:0x6F0] = b"\x70\xc1", bytes([15, 0x42, 0x70, 0xC1, 6, 0xB0, 0, 32, 14, 0x12])
        c.x[0x6F0:0x6F5] = bytes([6, 6, 0, 0, 3])
        r[0x9E] = lambda: c.sfr[0xC6]
        r[0xE1] = lambda: 0
        w[0xE1] = self.command
        w[0xD9] = self.txfifo.append
        r[0xD9] = lambda: self.fifo.pop(0) if self.fifo else 0
        r[0x91] = self.radio
        w[0x91] = self.radio_clear
        c.x_read[0x61C5] = self.rxavail
        c.x_read[0x6188] = lambda: 0 if self.rx or self.done else 4
        r[0x9D] = self.sleepsta
        r[0x80] = lambda: c.sfr[0x80] & 0xFE | self.cs
        r[0x86] = self.spi_status
        w[0x86] = self.spi_clear
        r[0xC1] = self.host_byte
        w[0xC1] = lambda v: self.out.append(v)
        r[0x95] = lambda: c.cyc // 977 & 0xFF      # the 32 kHz clock
        r[0x89] = lambda: self.p0ifg
        w[0x89] = self.p0ifg_clear
        w[0xC4] = self.flush
        w[0xD6] = self.dma_arm
        w[0xD7] = self.dma_request

    def sleepsta(self):
        self.sleep ^= 1
        return self.sleep

    def command(self, v):
        if v == 0xF1:
            self.txfifo.clear()
        elif v == 8:
            assert self.done is None, "receiver started while the radio works"
            assert self.c.x[0x6001] & 4 and not any(self.c.x[0x6012:0x6014]), "ends after a frame, or without one"
            self.rx = True
        elif v == 1:
            self.rx, self.burst, self.done = False, [], None
        elif v == 9:
            assert self.c.x[0x6001] == 0x82 and self.c.x[0x6012:0x6014] == b"\x40\x06", "settings of a burst"
            assert not self.rx, "poll started while receiving"
            assert self.done is None and not self.fifo, "poll started while the radio works"
            assert not any(f and t > self.c.cyc for t, f in self.burst), "sent into a burst: its frame passes for the ACK"
            assert self.txfifo and self.txfifo[0] == len(self.txfifo) - 1, "poll without its frame"
            self.done = self.c.cyc + self.air_us * US if len(self.air) not in self.stuck else float("inf")
            self.air.append(bytes(self.txfifo[1:]))

    def radio(self):
        if self.done and self.c.cyc >= self.done:
            self.done = None
            if self.hub:
                a, frames = self.hub(self.air[-1])
                self.burst = [(self.c.cyc + int((200 + self.pitch_us * (i + 1)) * US), f) for i, f in enumerate(frames)]
            else:
                a = self.answers.pop(0) if self.answers else b""
            self.irqf |= 0x40 if a is None else 0x60
            if a:
                self.fifo[:] = [len(a) + 1, 0, *a]
        return self.irqf

    def rxavail(self):
        """also the time a burst goes on: a frame into the FIFO of 128 bytes each AIR_GAP"""
        while self.burst and self.c.cyc >= self.burst[0][0]:
            f = self.burst.pop(0)[1]
            if self.rx and f and len(self.fifo) + len(f) + 2 <= 128:
                self.fifo += [len(f) + 1, 0, *f]
            elif f:
                self.overflow += 1
        return 8 if self.fifo else 0

    def radio_clear(self, v):
        self.irqf &= v

    def spi_clear(self, v):
        if not v & 4:
            self.byte_ready = 0

    def host_byte(self):
        return self.inp[self.count - 1] if 0 < self.count <= len(self.inp) else 0

    def p0ifg_clear(self, v):
        self.p0ifg &= v

    def flush(self, v):
        assert v & 0x80 and (self.cs or not self.large and not self.count), "flushed while the host clocks"
        self.out = []

    def dma_arm(self, v):
        if v & 0x80:
            self.dma = [None if v >> i & 1 else d for i, d in enumerate(self.dma)]
            return
        for i in range(2):
            if v >> i & 1:
                s = self.c.sfr
                cfg = self.c.x[s[0xD5 - 2 * i] << 8 | s[0xD4 - 2 * i]:][:8]
                src, dst, n = cfg[0] << 8 | cfg[1], cfg[2] << 8 | cfg[3], cfg[4] << 8 | cfg[5]
                assert 0 < n <= 448 and cfg[6] == 15 - i and cfg[7] == (0x42, 0x12)[i], cfg.hex()
                assert (src, dst)[1 - i] == 0x70C1, cfg.hex()
                self.dma[i] = [src, dst, n]

    def dma_request(self, v):
        assert v == 1 and self.dma[0] and self.cs and not self.out, "first byte of large frames"
        self.dma_send()
        self.dma_send()     # that one went into the shift register: the buffer is empty again

    def dma_send(self):
        d = self.dma[0]
        self.out.append(self.c.x[d[0]])
        d[0], d[2] = d[0] + 1, d[2] - 1
        if not d[2]:
            self.dma[0] = None

    def dma_byte(self):
        """a byte came from the host, and one went to it"""
        d = self.dma[1]
        if d:
            self.c.x[d[1]] = self.host_byte()
            d[1], d[2] = d[1] + 1, d[2] - 1
            self.byte_ready = 0
            if not d[2]:
                self.dma[1] = None
        if self.dma[0]:
            self.dma_send()

    def clock(self):
        """the host's clock of an exchange of large frames, 2 us for a byte; it reads the length first"""
        while self.cs == 0 and self.large and self.c.cyc >= self.next_byte:
            if self.count == 64 * (self.out[0] - 0x20):
                self.cs = 1
                self.host += [[0x21, *self.out[i + 1:i + 63]] for i in range(0, self.count, 64)]
                self.taken = max(self.taken, self.count // 64)
                self.out, self.line_due = [], None
                break
            self.count += 1
            self.next_byte += 2 * US
            self.dma_byte()

    def spi_status(self):
        if self.cs == 0:
            assert not self.large
            size = 32
            if self.count < size and self.c.cyc >= self.next_byte:
                self.count += 1
                self.next_byte += self.spi_us * US // 32
                self.byte_ready = 1
            elif self.count >= size and not self.byte_ready:
                self.cs = 1
        return 4 if self.byte_ready else 0

    def interrupt(self, vector):
        self.c.call(vector, self.c.pc)
        self.c.cyc += 6

    def run(self, ms):
        c = self.c
        c.pc = 0x2784
        tick, irq, line, due = TICK, False, 0, None
        self.large = False
        while c.cyc < ms * 1000 * US:
            op = c.code[c.pc]
            c.step()
            if op == 0x32:
                irq = False
            p = c.sfr[0x90] >> 2 & 1
            if p and not line:
                due = c.cyc + self.host_us * US
            line = p
            self.clock()
            if irq or not c.sfr[0xA8] & 0x80:
                continue
            send = b""
            if due is None and self.cs and self.sends and c.cyc >= self.sends[0][0] * 1000 * US:
                due, send = c.cyc, self.sends.pop(0)[1]
            if due is not None and c.cyc >= due and self.cs:
                due, irq = None, True
                self.large = bool(self.dma[0])
                if line and self.sends and c.cyc >= self.sends[0][0] * 1000 * US:
                    send = self.sends.pop(0)[1]     # goes out while the frame comes in
                if not self.large:
                    self.out = []
                self.cs, self.count, self.inp, self.byte_ready = 0, 0, send, 0
                self.next_byte = c.cyc + 12 * US
                self.p0ifg = 1
                self.interrupt(0x6B)
                assert self.p0ifg == 1
                if line and not self.large:
                    self.host.append(self.out)
                c.sfr[0x86] &= 0xFB
            elif c.cyc >= tick:
                tick += TICK
                irq = True
                self.interrupt(0x2B)
        return self


def frame(kind, seq, addr=ADDR, size=32, bad=0):
    p = bytearray([0, kind, addr, 0x60 | seq & 15, seq >> 4 & 0xFF])
    p += bytes((seq * 7 + i) & 0xFF for i in range(size - len(p)))
    p[0] = -sum(p) + bad & 0xFF
    return bytes(p[:size])


class Hub:
    """An nRF52840 Hub with large frames for the remote; loses some of the polls and frames"""

    def __init__(self, n, rng, loss=0.0, ack_loss=0.0):
        self.data = [bytes((i >> 8 * k if k < 2 else i * 5 + k) & 0xFF for k in range(61)) for i in range(n)]
        self.ack_loss = ack_loss
        self.base, self.rng, self.loss, self.polls, self.sent, self.usual = 0, rng, loss, 0, 0, 0

    def lost(self):
        return self.rng.random() < self.loss

    def __call__(self, poll):
        self.polls += 1
        if self.lost():
            return None, []
        ask = len(poll) == 9 and poll[1] == 0x4E
        if ask:
            step = (poll[2] - self.base) & 63
            assert step <= 33, step
            self.base += step
        left = len(self.data) - self.base
        if not ask:
            offer = bytearray(frame(0x13, 0))
            offer[0], offer[2], offer[3], offer[4] = 0x03, 0x4E, self.base & 63, 0x5A
            offer[31] = -sum(offer[:31]) & 0xFF
            return (bytes(offer) if left else b""), []
        if self.polls % 9 == 0:         # a frame of the usual kind waits
            self.usual += 1
            return frame(0x13, self.usual), []
        want = [k for k in range(min(33, left)) if k == 0 or not int.from_bytes(poll[3:7], "little") >> (k - 1) & 1][:poll[7]]
        air = [bytes([(self.base + k) & 63 | (0x80 if k == want[-1] else 0)]) + self.data[self.base + k] for k in want]
        self.sent += len(air)
        return None if self.rng.random() < self.ack_loss else b"", [None if self.lost() else f for f in air]


def bursts(new, loss, n=600, ms=400, **kw):
    chip = Chip(new, [], **kw)
    chip.hub = hub = Hub(n, random.Random(5), loss)
    chip.run(ms)
    got = [bytes(f[2:63]) for f in chip.host if len(f) == 63 and f[0] == 0x21]
    return chip, hub, got


def test_ack_lost(stock, new):
    """the burst comes though the ACK of its poll was lost; a frame of the host must not go into it"""
    chip = Chip(new, [], sends={5 + i * 3.7: bytes([0x20, 0x31, 0, 0, 0, 0, i]) + bytes(range(25)) for i in range(40)})
    chip.hub = hub = Hub(300, random.Random(5), 0, 0.2)
    chip.run(250)
    got = {bytes(f[2:63]) for f in chip.host if len(f) == 63 and f[0] == 0x21}
    assert got == set(hub.data) and not chip.sends, (len(got), len(chip.sends))
    print(f"ACKs lost: {len(got)} of {len(hub.data)} frames, {hub.sent} sent")


def test_stuck(stock, new):
    chip = Chip(new, [])
    chip.stuck = (4, 8)
    chip.hub = hub = Hub(200, random.Random(5))
    chip.run(200)
    got = {bytes(f[2:63]) for f in chip.host if len(f) == 63 and f[0] == 0x21}
    assert len(chip.air) > 8 and got == set(hub.data), (len(chip.air), len(got))
    print(f"polls that never end: {len(got)} of {len(hub.data)} frames in 200 ms")


def script(rng, n):
    for seq in range(n):
        r = rng.random()
        yield (None if r < 0.04 else b"" if r < 0.08 else frame(0x12, seq, bad=1) if r < 0.11 else
               frame(0x12, seq, addr=9) if r < 0.13 else frame(0x0F, seq) if r < 0.15 else
               frame(0x15, seq) if r < 0.17 else frame(0x32, seq) if r < 0.19 else
               frame(0x52, seq) if r < 0.21 else frame(0x11, seq, size=rng.choice((4, 9, 20, 31))) if r < 0.25
               else frame(rng.choice((0x10, 0x11, 0x12, 0x13, 0x13, 0x93)), seq))


def seen(chip):
    """frames the host read, without what a short frame leaves of an older one behind it"""
    return [bytes(f[:32]) for f in chip.host if any(f)]


def test_speed(stock, new):
    # 0x13: what an nRF52840 Hub sends
    fast = Chip(new, (frame(0x13, i) for i in range(4000))).run(100)
    slow = Chip(stock, (frame(0x13, i) for i in range(4000))).run(100)
    print(f"model: stock {len(slow.host) * 10} frames/s, patched {len(fast.host) * 10}")
    assert seen(fast)[:len(slow.host)] == seen(slow)
    assert len(fast.host) > 3 * len(slow.host)
    # 2E: bytes into the RAM
    chip = Chip(new, (frame(0x13, i) for i in range(400)), {5: bytes([0x2E, 0x04, 0x4E, 2, 0xAB, 0xCD])}).run(20)
    assert chip.c.x[0x44E:0x450] == b"\xab\xcd"


def test_bursts(stock, new, loss):
    chip, hub, got = bursts(new, loss, 120 if loss else 600, 400 if loss else 150, spi_us=100, host_us=60)
    assert set(got) <= set(hub.data)
    if loss:
        assert set(got) == set(hub.data), (loss, len(set(got)), len(hub.data))
    else:
        assert len(set(got)) == len(got), "a frame twice"
        chip, hub, got = bursts(new, 0, 600, 100, host_us=60, pitch_us=330)
        assert len(set(got)) == len(got) and chip.overflow == 0
        print(f"bursts, 330 us a frame: {len(got) * 61 / 100:.0f} KB/s, {hub.sent} sent, up to {chip.taken} frames in one exchange")
        assert hub.usual and hub.usual - sum(len(f) > 3 and f[0] == 0x20 and f[2] == 0x13 and f[3] != 0x4E for f in chip.host) in (0, 1)
        chip, hub, got = bursts(new, 0, 600, 60, host_us=60, sends={
            10 + i * .7: bytes([0x20, 0x30, 0, 0, 0, 0, i]) + bytes(range(25)) for i in range(20)})
        assert len(set(got)) == len(got), "a frame twice after one of the host"
        assert not chip.sends and chip.c.ram[0x15] == chip.c.ram[0x16], "a frame of the host in its queue"
        print(f"bursts with 20 frames of the host: {len(got)} frames")
        print(f"bursts: {len(got) / .15:.0f} frames/s, {len(got) * 59 / 150:.0f} KB/s, {hub.polls} polls")
    print(f"bursts, loss {loss}: {len(set(got))} of {len(hub.data)} frames, {hub.sent} sent, {chip.overflow} too many for the radio")


def test_seed(stock, new, seed):
    answers = list(script(random.Random(seed), 60))
    sends = {30 + 9 * i: bytes([0x10, 1, 0x41 + i]) + bytes(4) for i in range(4)}
    a, b = (Chip(img, answers, sends).run(400) for img in (stock, new))
    fa, fb = seen(a), seen(b)
    sizes = {bytes(x[1:2] + (b"\1" if 0x10 <= x[1] <= 0x12 else x[2:3]) + x[3:5]): len(x) for x in answers if x}

    def cut(fs):
        return [f[:sizes.get(f[2:6], 31) + 1] for f in fs]

    # frames of the radio in order; the chip's own (0x10: a frame of the host sent or not) come when they come
    def radio(fs):
        return [f for f in cut(fs) if f[0] == 0x20]

    def own(fs):
        return sorted(f[:8] for f in fs if f[0] != 0x20)

    assert not a.answers and not b.answers
    diff = [(i, x.hex(), y.hex()) for i, (x, y) in enumerate(zip(radio(fa), radio(fb))) if x != y]
    assert radio(fa) == radio(fb), (seed, diff[:2], len(fa), len(fb))
    assert own(fa) == own(fb), (seed, own(fa), own(fb))
    assert set(a.air) == set(b.air), (seed, set(a.air) ^ set(b.air))
    print(f"seed {seed}: {len(fa)} frames to the host, {len(set(a.air))} kinds of frame sent: same")


def test_remote_c(stock, new):
    """the remote's own patcher (remote_radio.c) makes the same bytes, and the stock ones again"""
    src = pathlib.Path(__file__).resolve().parents[2] / "payload/source"
    with tempfile.TemporaryDirectory() as d:
        main_c = pathlib.Path(d, "main.c")
        main_c.write_text('''#include "remote_radio.h"
int main(int argc, char **argv) {
    static uint8_t fw[28672];
    if (argc != 2 || fread(fw, 1, sizeof(fw), stdin) != sizeof(fw) || !remote_radio_patch(fw, argv[1][0] == '1')) return 1;
    return fwrite(fw, 1, sizeof(fw), stdout) != sizeof(fw);
}''')
        exe = pathlib.Path(d, "patch")
        subprocess.run(["cc", "-Wall", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", f"-I{src}",
                        f"-I{src}/remote", main_c, src / "remote/remote_radio.c", src / "sha256.c", "-o", exe], check=True)

        def run(image, fast):
            return subprocess.run([exe, str(fast)], input=image, capture_output=True)
        firmware = stock[:len(new)]
        assert run(firmware, 1).stdout == new == run(new, 1).stdout
        assert run(firmware, 0).stdout == firmware == run(new, 0).stdout
        bad = bytearray(firmware)
        bad[0x100] ^= 1
        assert run(bytes(bad), 1).returncode == 1
    print("remote_radio.c: the same firmware")


def main():
    stock = pathlib.Path(sys.argv[1]).read_bytes()
    new = patched(stock)
    with concurrent.futures.ProcessPoolExecutor(3) as pool:
        jobs = [pool.submit(t, stock, new) for t in (test_speed, test_stuck, test_ack_lost, test_remote_c)]
        jobs += [pool.submit(test_bursts, stock, new, loss) for loss in (0, 0.03, 0.3)]
        jobs += [pool.submit(test_seed, stock, new, seed) for seed in range(6)]
        for j in jobs:
            j.result()


if __name__ == "__main__":
    main()
