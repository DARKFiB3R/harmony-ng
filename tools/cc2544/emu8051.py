"""Small 8051 emulator with the CC2544's cycle counts (CC253x user guide, table 2-3).

It runs functions, or the main loop, of a CC2544 image on a computer: used by test_patch.py to
compare the patched routines with the stock ones, and to see where the time goes.
"""

ACC, B, PSW, SP, DPL, DPH, MPAGE = 0xE0, 0xF0, 0xD0, 0x81, 0x82, 0x83, 0x93


class Cpu:
    def __init__(self, code):
        self.code = bytes(code) + b"\xff" * (0x10000 - len(code))
        self.ram = bytearray(256)
        self.sfr = bytearray(256)
        self.x = bytearray(0x10000)
        self.pc = 0
        self.cyc = 0
        self.sfr[SP] = 0x25
        self.sfr_read = {}      # address: function() -> value
        self.sfr_write = {}     # address: function(value)
        self.x_read = {}

    # memory
    def rd(self, a):
        if a < 0x80:
            return self.ram[a]
        if a in self.sfr_read:
            return self.sfr_read[a]()
        if a == PSW:
            return (self.sfr[PSW] & 0xFE) | (bin(self.sfr[ACC]).count("1") & 1)
        return self.sfr[a]

    def wr(self, a, v):
        v &= 0xFF
        if a < 0x80:
            self.ram[a] = v
            return
        self.sfr[a] = v
        if a in self.sfr_write:
            self.sfr_write[a](v)

    def xr(self, a):
        return self.x_read[a]() if a in self.x_read else self.x[a]

    def reg(self, n):
        return (self.sfr[PSW] & 0x18) + n

    def bit(self, b):
        a = b & 0xF8 if b >= 0x80 else 0x20 + (b >> 3)
        return a, b & 7

    def rbit(self, b):
        a, n = self.bit(b)
        return self.rd(a) >> n & 1

    def wbit(self, b, v):
        a, n = self.bit(b)
        # a read-modify-write works on the latch, not on the pin
        old = self.ram[a] if a < 0x80 else self.sfr[a]
        self.wr(a, old & ~(1 << n) | (v << n))

    @property
    def c(self):
        return self.sfr[PSW] >> 7

    @c.setter
    def c(self, v):
        self.sfr[PSW] = self.sfr[PSW] & 0x7F | (0x80 if v else 0)

    @property
    def dptr(self):
        return self.sfr[DPH] << 8 | self.sfr[DPL]

    @dptr.setter
    def dptr(self, v):
        self.sfr[DPH], self.sfr[DPL] = v >> 8 & 0xFF, v & 0xFF

    def push(self, v):
        self.sfr[SP] = self.sfr[SP] + 1 & 0xFF
        self.ram[self.sfr[SP]] = v & 0xFF

    def pop(self):
        v = self.ram[self.sfr[SP]]
        self.sfr[SP] = self.sfr[SP] - 1 & 0xFF
        return v

    def call(self, target, ret):
        self.push(ret)
        self.push(ret >> 8)
        self.pc = target

    def fetch(self):
        v = self.code[self.pc]
        self.pc = self.pc + 1 & 0xFFFF
        return v

    def jrel(self, cond=True):
        d = self.fetch()
        if cond:
            self.pc = self.pc + (d - 256 if d > 127 else d) & 0xFFFF

    def add(self, v, carry=0):
        a = self.sfr[ACC]
        r = a + v + carry
        self.c = r > 255
        ov = (~(a ^ v) & (a ^ r)) >> 7 & 1
        self.sfr[PSW] = self.sfr[PSW] & ~0x44 | ov << 2 | (((a & 15) + (v & 15) + carry) > 15) << 6
        self.sfr[ACC] = r & 0xFF

    def sub(self, v):
        a = self.sfr[ACC]
        carry = self.c
        r = a - v - carry
        ov = ((a ^ v) & (a ^ r)) >> 7 & 1
        self.sfr[PSW] = self.sfr[PSW] & ~0x44 | ov << 2 | (((a & 15) - (v & 15) - carry) < 0) << 6
        self.c = r < 0
        self.sfr[ACC] = r & 0xFF

    def step(self):
        op = self.fetch()
        lo, hi = op & 15, op >> 4
        s = self.sfr
        if lo == 1:                                             # AJMP / ACALL
            t = self.fetch()
            t = self.pc & 0xF800 | (op >> 5) << 8 | t
            if hi & 1:
                self.call(t, self.pc)
                n = 6
            else:
                self.pc = t
                n = 3
        elif lo >= 4 and hi in (0, 1):                          # INC / DEC
            d = -1 if hi else 1
            if lo == 4:
                s[ACC] = s[ACC] + d & 0xFF
                n = 1
            elif lo == 5:
                a = self.fetch()
                self.wr(a, self.rd(a) + d)
                n = 3
            else:
                a = self.ram[self.reg(lo - 6)] if lo < 8 else self.reg(lo - 8)
                self.ram[a] = self.ram[a] + d & 0xFF
                n = 3 if lo < 8 else 2
        elif lo >= 4 and hi in (2, 3, 4, 5, 6, 9):              # arithmetic, logic with A
            if lo == 4:
                v, n = self.fetch(), 2
            elif lo == 5:
                v, n = self.rd(self.fetch()), 2
            elif lo < 8:
                v, n = self.ram[self.ram[self.reg(lo - 6)]], 2
            else:
                v, n = self.ram[self.reg(lo - 8)], 1
            if hi == 2:
                self.add(v)
            elif hi == 3:
                self.add(v, self.c)
            elif hi == 4:
                s[ACC] |= v
            elif hi == 5:
                s[ACC] &= v
            elif hi == 6:
                s[ACC] ^= v
            else:
                self.sub(v)
        elif lo in (2, 3) and hi in (4, 5, 6):                  # ORL ANL XRL direct
            a = self.fetch()
            v, n = (s[ACC], 3) if lo == 2 else (self.fetch(), 4)
            o = self.rd(a)
            self.wr(a, o | v if hi == 4 else o & v if hi == 5 else o ^ v)
        elif lo >= 4 and hi == 7:                               # MOV x,#
            if lo == 4:
                s[ACC] = self.fetch()
                n = 2
            elif lo == 5:
                a = self.fetch()
                self.wr(a, self.fetch())
                n = 3
            elif lo < 8:
                self.ram[self.ram[self.reg(lo - 6)]] = self.fetch()
                n = 3
            else:
                self.ram[self.reg(lo - 8)] = self.fetch()
                n = 2
        elif lo >= 5 and hi == 8:                               # MOV direct,x
            if lo == 5:
                v = self.rd(self.fetch())
                self.wr(self.fetch(), v)
                n = 4
            elif lo < 8:
                self.wr(self.fetch(), self.ram[self.ram[self.reg(lo - 6)]])
                n = 4
            else:
                self.wr(self.fetch(), self.ram[self.reg(lo - 8)])
                n = 3
        elif lo >= 6 and hi == 10:                              # MOV x,direct
            v = self.rd(self.fetch())
            if lo < 8:
                self.ram[self.ram[self.reg(lo - 6)]] = v
                n = 5
            else:
                self.ram[self.reg(lo - 8)] = v
                n = 4
        elif lo >= 4 and hi == 11:                              # CJNE
            v = (s[ACC] if lo < 6 else self.ram[self.ram[self.reg(lo - 6)]] if lo < 8
                 else self.ram[self.reg(lo - 8)])
            w = self.fetch()
            if lo == 5:
                w = self.rd(w)
            self.c = v < w
            self.jrel(v != w)
            n = 4
        elif lo >= 5 and hi == 12:                              # XCH
            if lo == 5:
                a = self.fetch()
                v = self.rd(a)
                self.wr(a, s[ACC])
                n = 3
            else:
                a = self.ram[self.reg(lo - 6)] if lo < 8 else self.reg(lo - 8)
                v = self.ram[a]
                self.ram[a] = s[ACC]
                n = 3 if lo < 8 else 2
            s[ACC] = v
        elif hi == 13 and (lo == 5 or lo >= 8):                 # DJNZ
            if lo == 5:
                a = self.fetch()
                v = self.rd(a) - 1 & 0xFF
                self.wr(a, v)
                n = 4
            else:
                a = self.reg(lo - 8)
                v = self.ram[a] = self.ram[a] - 1 & 0xFF
                n = 3
            self.jrel(v)
        elif hi == 13 and lo in (6, 7):
            a = self.ram[self.reg(lo - 6)]
            v = self.ram[a]
            self.ram[a] = v & 0xF0 | s[ACC] & 15
            s[ACC] = s[ACC] & 0xF0 | v & 15
            n = 3
        elif hi == 14 and lo >= 5:                              # MOV A,x
            if lo == 5:
                s[ACC] = self.rd(self.fetch())
                n = 2
            elif lo < 8:
                s[ACC] = self.ram[self.ram[self.reg(lo - 6)]]
                n = 2
            else:
                s[ACC] = self.ram[self.reg(lo - 8)]
                n = 1
        elif hi == 15 and lo >= 5:                              # MOV x,A
            if lo == 5:
                self.wr(self.fetch(), s[ACC])
                n = 3
            elif lo < 8:
                self.ram[self.ram[self.reg(lo - 6)]] = s[ACC]
                n = 3
            else:
                self.ram[self.reg(lo - 8)] = s[ACC]
                n = 2
        else:
            n = self.misc(op)
        self.cyc += n

    def misc(self, op):
        s = self.sfr
        a = s[ACC]
        if op == 0x00:
            return 1
        if op in (0x02, 0x12):
            t = self.fetch() << 8
            t |= self.fetch()
            if op == 2:
                self.pc = t
                return 4
            self.call(t, self.pc)
            return 6
        if op in (0x22, 0x32):
            h = self.pop()
            self.pc = h << 8 | self.pop()
            return 4
        if op == 0x73:
            self.pc = self.dptr + a & 0xFFFF
            return 2
        if op == 0x03:
            s[ACC] = a >> 1 | (a & 1) << 7
        elif op == 0x23:
            s[ACC] = a << 1 & 0xFF | a >> 7
        elif op == 0x13:
            s[ACC] = a >> 1 | self.c << 7
            self.c = a & 1
        elif op == 0x33:
            s[ACC] = a << 1 & 0xFF | self.c
            self.c = a >> 7
        elif op == 0x84:
            b = s[B]
            self.c = 0
            if b:
                s[ACC], s[B] = divmod(a, b)
            return 5
        elif op == 0xA4:
            r = a * s[B]
            s[ACC], s[B] = r & 0xFF, r >> 8
            self.c = 0
            return 5
        elif op == 0xA3:
            self.dptr = self.dptr + 1 & 0xFFFF
        elif op == 0xC3:
            self.c = 0
        elif op == 0xD3:
            self.c = 1
        elif op == 0xB3:
            self.c = not self.c
        elif op == 0xC4:
            s[ACC] = a << 4 & 0xFF | a >> 4
        elif op == 0xE4:
            s[ACC] = 0
        elif op == 0xF4:
            s[ACC] = a ^ 0xFF
        elif op == 0xE0:
            s[ACC] = self.xr(self.dptr)
            return 3
        elif op == 0xF0:
            assert self.dptr < 0x800 or self.dptr >= 0x6000, f"write to {self.dptr:04x} at {self.pc - 1:04x}"
            self.x[self.dptr] = a
            return 4
        elif op in (0xE2, 0xE3):
            s[ACC] = self.xr(s[MPAGE] << 8 | self.ram[self.reg(op & 1)])
            return 3
        elif op in (0xF2, 0xF3):
            self.x[s[MPAGE] << 8 | self.ram[self.reg(op & 1)]] = a
            return 4
        elif op == 0x83:
            s[ACC] = self.code[self.pc + a & 0xFFFF]
            return 3
        elif op == 0x93:
            s[ACC] = self.code[self.dptr + a & 0xFFFF]
            return 3
        elif op in (0x10, 0x20, 0x30):
            b = self.fetch()
            v = self.rbit(b)
            if op == 0x10 and v:
                self.wbit(b, 0)
            self.jrel(v if op != 0x30 else not v)
            return 4
        elif op in (0x40, 0x50, 0x60, 0x70):
            self.jrel({0x40: self.c, 0x50: not self.c, 0x60: not a, 0x70: a}[op])
            return 3
        elif op == 0x80:
            self.jrel()
            return 3
        elif op == 0x90:
            self.dptr = self.fetch() << 8 | self.fetch()
            return 3
        elif op == 0xC0:
            self.push(self.rd(self.fetch()))
            return 4
        elif op == 0xD0:
            self.wr(self.fetch(), self.pop())
            return 3
        elif op == 0x72:
            self.c = self.c | self.rbit(self.fetch())
            return 2
        elif op == 0x82:
            self.c = self.c & self.rbit(self.fetch())
            return 2
        elif op == 0xA0:
            self.c = self.c | (self.rbit(self.fetch()) ^ 1)
            return 2
        elif op == 0xB0:
            self.c = self.c & (self.rbit(self.fetch()) ^ 1)
            return 2
        elif op == 0xA2:
            self.c = self.rbit(self.fetch())
            return 2
        elif op == 0x92:
            self.wbit(self.fetch(), self.c)
            return 3
        elif op == 0xB2:
            b = self.fetch()
            self.wbit(b, self.rbit(b) ^ 1)
            return 3
        elif op == 0xC2:
            self.wbit(self.fetch(), 0)
            return 3
        elif op == 0xD2:
            self.wbit(self.fetch(), 1)
            return 3
        else:
            raise ValueError(f"opcode {op:02x} at {self.pc - 1:04x}")
        return 1

    def run(self, addr, limit=200000, **regs):
        """calls the function at addr with r0..r7=, until it returns; the cycles it took"""
        for k, v in regs.items():
            self.ram[self.reg(int(k[1:]))] = v
        start, top = self.cyc, self.sfr[SP]
        self.call(addr, 0xFFF0)
        while self.pc != 0xFFF0 or self.sfr[SP] != top:
            self.step()
            if self.cyc - start > limit:
                raise RuntimeError(f"no return from {addr:04x}, at {self.pc:04x}")
        return self.cyc - start
