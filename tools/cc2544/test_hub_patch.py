#!/usr/bin/env python3
"""Runs the additions to the Hub's CC2544 firmware with a model of its radio and its host.

    test_hub_patch.py STOCK.bin
"""
import pathlib
import random
import sys

from emu8051 import MPAGE, SP, Cpu
from patch import HUB_PRO, PRO_MOVE, patched, stock_ok
from test_c import test_c

RFST, RFD = 0xE1, 0xD9
OFFER = 0x3E93          # where the stock code goes on without a frame, and with one:
STOCK = 0x3ED1
MOST = 9                # frames of a burst
SLOTS = 11
MOVE = 0                # of these addresses in the firmware of a Pro 2400


class Pages(bytearray):
    """XDATA with the radio's memory pages (RFRAMCFG)."""
    pages = {}

    def __setitem__(self, a, v):
        if isinstance(a, int) and 0x6000 <= a < 0x6080 and self[0x61C0]:
            self.pages[self[0x61C0], a] = v
        else:
            super().__setitem__(a, v)

    def __getitem__(self, a):
        if isinstance(a, int) and 0x6000 <= a < 0x6080 and super().__getitem__(0x61C0):
            return self.pages.get((super().__getitem__(0x61C0), a), 0)
        return super().__getitem__(a)


class Hub:
    def __init__(self, image, entry):
        c = self.c = Cpu(image)
        c.x = Pages(c.x)
        c.x.pages = {}
        self.entry, self.air, self.ram, self.tx = entry, [], bytearray(0x200), []
        self.end, self.open, self.irq = 0, 0, None
        c.sfr[SP], c.sfr[MPAGE], c.ram[0x10], c.ram[0x2E], c.sfr[0xA8] = 0xC0, 6, 0x80, entry, 0x80
        c.sfr[0x80] = 1
        c.x[0x61C6] = 0x20
        c.x[0x6018 + 12 * entry], c.x[0x6020 + 12 * entry] = 0x11, 9
        c.sfr_write[RFST], c.sfr_read[RFST] = self.command, lambda: 0
        c.sfr_write[RFD] = self.tx.append
        c.x_read[0x61D0] = lambda: (self.radio(), len(self.tx) + self.left())[1]
        c.x_read[0x6188] = lambda: (self.radio(), 4 * (self.mode is None))[1]
        c.x_read[0x61C5] = lambda: (self.radio(), 0x80 * (self.ready > 0))[1]
        c.sfr_read[0x95] = lambda: c.cyc // 977 & 0xFF      # the 32 kHz clock
        self.busy, self.again, self.first, self.gap, self.over, self.slow = None, 0, 0, 0, 0, lambda: 0
        c.sfr_read[0x96] = lambda: c.cyc // 977 >> 8 & 0xFF
        self.done, self.flags = None, 0     # the task-done flag comes a little after the radio is idle
        c.sfr_read[0x91], c.sfr_write[0x91] = self.flag, self.flag_set
        self.mode, self.ready, self.now = "rx", 0, None
        # at the start
        self.call(self.word(0x3682 + MOVE + 1), until=0x40CD + MOVE)

    def word(self, a):
        return self.c.code[a] << 8 | self.c.code[a + 1]

    def left(self):         # what the radio still holds of the frame it sends
        return self.now[1] if self.now else 0

    def flag(self):
        self.radio()
        if self.done is not None and self.c.cyc >= self.done:
            self.flags, self.done = self.flags | 0x40, None
        return self.flags

    def flag_set(self, v):
        self.flag()
        self.flags = v

    def idle(self, at):
        self.mode, self.done = None, at + 5 * 32

    def radio(self):
        """A frame of 64 bytes takes 275 us, the first one 150 us more."""
        t = self.c.cyc
        while self.mode == "tx":
            if self.now:
                if t < self.now[0]:
                    return
                self.end, self.now = self.now[0], None
            size = self.tx[0] + 1 if self.tx else 0
            if not self.ready:
                self.idle(self.end)
                return
            assert self.ready >= size, "sent before it was whole"
            f, self.tx[:size] = self.tx[:size], []
            self.ready -= size
            entry, conf = f[1] & 7, self.c.x[0x6018 + 12 * self.entry]
            assert f[0] == 63 and entry == self.entry and f[1] & 0x20 and conf == 0x31, (f[:3], conf)
            if self.air:
                self.gap = max(self.gap, self.end - self.over)
            self.air.append((f[1] >> 6, bytes(f[2:])))
            self.over = self.end + 275 * 32
            self.c.x[0x6020 + 12 * self.entry] += 1
            self.now = (self.end + 275 * 32, size)

    def command(self, v):
        self.radio()
        if v == 0x0B:
            self.idle(self.c.cyc)
        elif v == 0x91:
            assert self.mode is None
            self.tx.clear()
            self.ready = 0
        elif v == 0x95:
            self.ready = len(self.tx)
        elif v == 9:
            assert self.mode is None and self.ready
            self.mode, self.end = "tx", self.c.cyc + 150 * 32
            if not self.air:
                self.first = self.c.cyc
        elif v == 8:
            assert self.mode is None
            self.mode, self.rx = "rx", self.c.cyc

    def call(self, pc, until=None):
        c = self.c
        sp = c.sfr[SP]
        c.call(pc, 0xEEEE)
        n = 0
        while c.pc not in (0xEEEE, until):
            if self.irq and c.cyc >= self.irq[0] and c.sfr[0xA8] & 0x80:
                f, self.irq = self.irq[1], None
                self.took = max(self.host(f)[2:4]) != 0xA0
            c.step()
            n += 1
            assert n < 200000, f"stuck at {c.pc:04x}"
        at = c.pc
        if until is None:
            assert c.sfr[SP] == sp
        c.sfr[SP] = sp
        return at

    def host(self, data, cut=None, gap=16):
        """One exchange: (what came back). The first bytes with a pause, the others at once."""
        c = self.c
        keep, back = (c.pc, bytes(c.ram), bytes(c.sfr)), []
        state = {"n": 0, "next": c.cyc + 32 * 20, "full": False, "byte": 0, "out": 0,
                 "total": len(data) if cut is None else cut}

        def tick():
            if state["n"] < state["total"] and c.cyc >= state["next"]:
                state["byte"], state["full"] = data[state["n"]], True
                back.append(state["out"])
                state["n"] += 1
                if self.busy and state["n"] == 4 and max(back[2:4]) == 0xA0:
                    state["total"] = 4         # refused
                state["next"] = c.cyc + (64 + (32 * 5 if state["n"] < 5 else gap))
            elif state["n"] == state["total"] and c.cyc >= state["next"] + 64:
                c.sfr[0x80] |= 1

        def status():
            tick()
            return c.sfr[0x86] & 0xFB | 4 * state["full"]

        def take():
            state["full"] = False
            return state["byte"]

        c.sfr[0x80] &= 0xFE
        c.sfr_read[0x86], c.sfr_read[0xC1] = status, take
        c.sfr_read[0x80] = lambda: (tick(), c.sfr[0x80])[1]
        c.sfr_write[0xC1] = lambda v: state.update(out=v)
        c.call(0x006B, 0xEEEE)
        while c.pc != 0xEEEE:
            c.step()
        for f in (0x86, 0xC1, 0x80):
            c.sfr_read.pop(f)
        c.sfr_write.pop(0xC1)
        assert (bytes(c.sfr)[SP], bytes(c.sfr)[0xE0], bytes(c.sfr)[0x82:0x84]) == (keep[2][SP], keep[2][0xE0], keep[2][0x82:0x84])
        assert c.ram[:0x08] == keep[1][:0x08]
        c.pc = keep[0]
        assert not c.sfr[0x90] & 8 or data[0] != 0x2D, "not ready"
        return back

    def host_goes_on(self):
        """The host has much to send: the next frame after 40 us, after a refusal once more after 130 us."""
        c = self.c
        if self.busy and c.cyc >= self.again and c.sfr[0xA8] & 0x80:
            taken = max(self.busy()[2:4]) != 0xA0
            self.given += taken
            self.again = c.cyc + 32 * (40 + self.slow() if taken else 130)

    def main(self):
        assert self.call(self.word(0x36A8 + MOVE + 1), until=0x3670 + MOVE) == 0x3670 + MOVE

    def frame(self, data):
        c = self.c
        c.ram[8], c.ram[9], c.ram[7] = 0xA6, 6, len(data)
        c.x[0x6A6:0x6A6 + len(data)] = data
        c.pc = 0x3ECB + MOVE
        at = None
        c.call(0x3ECB + MOVE, 0xEEEE)
        n = 0
        while c.pc not in (OFFER, STOCK):
            if self.irq and c.cyc >= self.irq[0]:
                f, self.irq = self.irq[1], None
                self.took = max(self.host(f)[2:4]) != 0xA0
            self.host_goes_on()
            c.step()
            n += 1
            assert n < 200000, f"stuck at {c.pc:04x}"
        at = c.pc
        c.sfr[SP] = 0xC0
        c.cyc += 50 * 32
        # the stock loop starts the reception again at this flag, which ends the one that runs and sets it again
        assert not self.flag() & 0x40, "the radio restarts for ever"
        assert at == OFFER or (c.dptr == 0x6A6 and c.ram[7] == len(data))
        return at


def poll(nxt, have=0, room=16, rnd=0):
    return bytes([0, 0x4E, nxt & 63]) + have.to_bytes(4, "little") + bytes([room, rnd])


def unmix(d):
    x, out = 0x5A, bytearray()
    for b in d:
        out.append(b ^ x)
        x = x * 109 + 89 & 0xFF
    return bytes(out)


def main(stock):
    global MOVE, OFFER, STOCK
    stock = pathlib.Path(stock).read_bytes()
    if stock_ok(stock, HUB_PRO):
        MOVE = PRO_MOVE
        OFFER, STOCK = OFFER + MOVE, STOCK + MOVE
    image = patched(stock)
    test_c(stock, image)
    rnd = random.Random(1)
    for entry in range(6):
        h = Hub(image, entry)
        own = 0x30 | entry
        body = lambda: bytes(rnd.randrange(256) for _ in range(61))
        put = lambda f, **k: h.host(bytes([0x2D, own, 0, 0]) + f, **k)
        free = lambda b: max(b[2:4])
        silent = lambda: [v for p in range(entry + 1) for v in h.c.x[0xC8 + 29 * p:0xCA + 29 * p]]
        usual = b"\x00\x40\x00\x01\xbf"
        assert h.frame(usual) == STOCK
        b = put(body())
        assert free(b) == 0xA0, b[:5]          # another owner
        h.main()
        sent, base = [], 0
        assert h.c.x[0x61C0] == 0
        for i in range(SLOTS):
            f = body()
            assert free(put(f)) == 0xA0 + min(7, SLOTS - i)
            sent.append(f)
        assert free(put(body())) == 0xA0
        put(body(), cut=30)
        # the offer
        assert h.frame(usual) == STOCK
        at = 0x6000 | (entry & 1) << 6
        page = (entry & 6) >> 1 or 7
        assert h.c.x[0x601C + 12 * entry] == 6 and h.c.x[0x61C0] == 0
        off = bytes(h.c.x.pages.get((page, at + i), 0) for i in range(6))
        assert off[:5] == bytes([3, 0x13, 0x4E, 0, own]) and sum(off) & 0xFF == 0, off.hex()
        air = len(h.air)
        assert h.frame(poll(0)) == OFFER and len(h.air) == air, "a frame waits for its ACK"
        h.c.x[0x601C + 12 * entry] = 0
        got, nxt, seqs, rounds = {}, 0, [], 0
        while nxt < 200:
            have = sum(1 << i for i in range(32) if nxt + 1 + i in got)
            h.air.clear()
            h.c.ram[0x22] = 2
            for p in range(6):
                h.c.x[0xC8 + 29 * p:0xCA + 29 * p] = b"\x05\x01"
            t0 = h.c.cyc
            if rounds % 3 == 0 and len(sent) - nxt < SLOTS:
                f = body()
                h.irq = (t0 + rnd.randrange(5000, 40000), bytes([0x2D, own, 0, 0]) + f)
            else:
                f = None
            assert h.frame(poll(nxt, have, 16, rounds)) == OFFER
            assert h.mode == "rx" and h.c.x[0x6018 + 12 * entry] == 0x11 and h.c.x[0x6020 + 12 * entry] == 9
            assert h.c.x[0x61C6] == 0x20
            assert silent() == [0x05, 0x01] * entry + [0, 0] and h.c.ram[0x22] == 0, "the Hub takes the remote for lost"
            if f and not h.irq and h.took:
                sent.append(f)
            h.irq = None
            want = [n for n in range(nxt, len(sent)) if n not in got]
            nums = [d[0] & 63 for _, d in h.air]
            assert nums == [n & 63 for n in want][:len(nums)] and len(nums) >= min(MOST, len(want) - 1), (nums, want)
            for i, (seq, d) in enumerate(h.air):
                seqs.append(seq)
                assert bool(d[0] & 0x80) == (i == len(h.air) - 1) and bool(d[0] & 0x40) == bool(rounds & 1)
                n = nxt + ((d[0] - nxt) & 63)
                data = unmix(d[1:]) if d[0] & 0x40 else d[1:]
                assert data == sent[n], n
                if rnd.random() > 0.2:
                    got[n] = data
            while nxt in got:
                nxt += 1
            rounds += 1
            h.main()
            # what the remote has is only known with its next poll
            while len(sent) - min(nxt, known(h, nxt)) < SLOTS:
                f = body()
                b = free(put(f))
                if b == 0xA0:
                    break
                sent.append(f)
        assert all((b - a) & 3 == 1 for a, b in zip(seqs, seqs[1:]))
        # the host fills the ring while the burst goes out
        while len(sent) > nxt:
            h.air.clear()
            h.frame(poll(nxt))
            nxt += len(h.air)
        assert h.frame(poll(nxt)) == OFFER
        h.busy = lambda: h.host(bytes([0x2D, own, 0, 0]) + sent[h.given])
        h.given, h.again, rates = len(sent), h.c.cyc, []
        for slow in (0, 600):
            h.slow = lambda: rnd.randrange(slow + 1)
            late, deaf, count, t0, h.gap = 0, 0, 0, h.c.cyc, 0
            sent += [body() for _ in range(700)]
            for _ in range(60):
                h.air.clear()
                t = h.c.cyc
                h.frame(poll(nxt, rnd=count & 255))
                assert [unmix(d[1:]) if d[0] & 0x40 else d[1:] for _, d in h.air] == sent[nxt:nxt + len(h.air)]
                if h.air:
                    late = max(late, h.first - t)
                    deaf = max(deaf, h.rx - h.end)
                nxt += len(h.air)
                count += len(h.air)
                wait = max(h.end, h.rx) + 32 * 500      # until the next poll is here
                while h.c.cyc < wait:
                    h.host_goes_on()
                    h.c.cyc += 32 * 10
            rates.append((round(count * 61 * 32000 / (h.c.cyc - t0)), late // 32, deaf // 32, h.gap // 32))
            # the remote waits 7.6 ms for the first and for the next frame
            assert late < 32 * 7000 and deaf < 32 * 80 and h.gap + 32 * 275 < 32 * 7000, rates
        h.busy = None
        for _ in range(3):
            h.air.clear()
            h.frame(poll(nxt))
            nxt += len(h.air)
        assert nxt == h.given
        h.frame(poll(nxt))
        # to look and to try
        h.host(bytes([0x2D, 0xFF, 0x84, 0x9D, 3]))
        assert h.c.x[0x49D] == 3 and h.host(bytes([0x2D, 0xFF, 0x04, 0x9D, 0, 0, 0]), gap=160)[4:] == [3, 0xCD, 8]
        h.c.x[0x49D] = MOST
        # an exchange that was over before the interrupt came: what the host gave before is not done again
        h.c.x[0x37D], h.c.ram[0x69], h.c.ram[0x67] = 0x10, 0, 1
        h.c.sfr[0x80] |= 1
        h.call(0x006B)
        assert (h.c.ram[0x69], h.c.ram[0x67]) == (0, 1)
        # room for one only
        h.air.clear()
        h.frame(poll(nxt, 0, 1, 0))
        assert len(h.air) <= 1
        h.air.clear()
        h.frame(poll(nxt + 20))                 # not of these
        assert not h.air
        # a frame of the stock kind still goes the stock way
        cmd = bytes([0x10, 0xFF, 0x81, 0xF1, 1, 0, 0])
        h.c.ram[0x67] = 1
        b = h.host(cmd)
        assert bytes(h.c.x[0x37D:0x384]) == cmd and h.c.ram[0x69] & 0x80
        print(f"entry {entry}: {rounds} bursts, {len(seqs)} frames, (KB/s, us to the start, deaf, gap): {rates}")


def known(h, nxt):
    return nxt - ((nxt - h.c.ram[0x17]) & 0xFF)



if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
