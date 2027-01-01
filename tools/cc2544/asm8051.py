"""Assembler for the few 8051 instructions fast_v72.asm uses."""
import re

SFR = {"SP": 0x81, "DPL": 0x82, "DPH": 0x83, "RFIRQF0": 0x91, "ST0": 0x95, "ST1": 0x96, "WDCTL": 0xC9, "RFD": 0xD9,
       "U0CSR": 0x86, "U0DBUF": 0xC1, "ACC": 0xE0, "RFST": 0xE1, "B": 0xF0, "PSW": 0xD0,
       "P0IFG": 0x89, "U0UCR": 0xC4, "DMAIRQ": 0xD1, "D1CFGL": 0xD2, "D1CFGH": 0xD3, "D0CFGL": 0xD4,
       "D0CFGH": 0xD5, "DMAARM": 0xD6, "DMAREQ": 0xD7}
BITS = {"P0.0": 0x80, "P1.2": 0x92, "P1.3": 0x93, "EA": 0xAF, "IRCON.5": 0xC5, "ACC.0": 0xE0, "ACC.1": 0xE1, "ACC.2": 0xE2, "ACC.3": 0xE3, "ACC.5": 0xE5, "ACC.6": 0xE6, "ACC.7": 0xE7}


def assemble(text, org):
    """(code, labels). Numbers are hexadecimal with a 0x prefix, or names set with `name = value`."""
    names, lines = dict(SFR), []
    for raw in text.splitlines():
        s = raw.split(";")[0].strip()
        m = re.match(r"(\w+)\s*=\s*(\S+)$", s)
        if m:
            names[m[1]] = int(m[2], 0)
            continue
        m = re.match(r"(\w+):\s*(.*)$", s)
        if m:
            lines.append((m[1], None))
            s = m[2]
        if s:
            lines.append((None, s))
    code = b""
    for final in (False, True):
        pc, code = org, b""
        for label, s in lines:
            if label:
                if not final and label in names:
                    raise ValueError(f"label {label} twice")
                names[label] = pc
                continue
            out = encode(s, pc, names, final)
            code += out
            pc += len(out)
    return code, names


def encode(s, pc, names, final):
    op, _, rest = s.partition(" ")
    op, a = op.upper(), [x.strip() for x in rest.split(",")] if rest.strip() else []

    def val(x):
        x, _, more = x.lstrip("#").partition("+")
        if more:
            return val(x) + int(more, 0)
        if x[0].isdigit():
            return int(x, 0)
        if x not in names and final:
            raise ValueError(f"unknown name in: {s}")
        return names.get(x, pc)

    def rel(x, size):
        d = val(x) - (pc + size)
        if final and not -128 <= d <= 127:
            raise ValueError(f"jump too far: {s}")
        return d & 0xFF

    def kind(x):
        if x in ("A", "DPTR", "C"):
            return x
        if x[0] == "#":
            return "#"
        if x in ("@R0", "@R1"):
            return "@"
        return "R" if re.fullmatch(r"R[0-7]", x) else "@D" if x == "@DPTR" else "d"

    k = [kind(x) for x in a]
    n = [int(x[-1]) if q in "@R" else 0 for x, q in zip(a, k)]
    if op in ("RET", "RETI", "NOP"):
        return bytes([{"RET": 0x22, "RETI": 0x32, "NOP": 0}[op]])
    if op in ("LCALL", "LJMP"):
        return bytes([0x12 if op == "LCALL" else 2]) + val(a[0]).to_bytes(2, "big")
    if op in ("SJMP", "JZ", "JNZ", "JC", "JNC"):
        return bytes([{"SJMP": 0x80, "JZ": 0x60, "JNZ": 0x70, "JC": 0x40, "JNC": 0x50}[op], rel(a[0], 2)])
    if op in ("JB", "JNB"):
        return bytes([0x20 if op == "JB" else 0x30, BITS[a[0]], rel(a[1], 3)])
    if op == "SETB" or (op == "CLR" and a[0] in BITS):
        return bytes([0xD2 if op == "SETB" else 0xC2, BITS[a[0]]])
    if op == "CJNE":        # with a constant
        return bytes([0xB4 if k[0] == "A" else 0xB8 + n[0], val(a[1]) & 0xFF, rel(a[2], 3)])
    if op == "DJNZ":
        return bytes([0xD8 + n[0], rel(a[1], 2)]) if k[0] == "R" else bytes([0xD5, val(a[0]), rel(a[1], 3)])
    if op in ("PUSH", "POP"):
        return bytes([0xC0 if op == "PUSH" else 0xD0, val(a[0])])
    if op == "MUL":
        return b"\xa4"
    if op == "CLR" and a == ["A"]:
        return b"\xe4"
    if op in ("RR", "RL", "RRC", "RLC"):
        return {"RR": b"\x03", "RL": b"\x23", "RRC": b"\x13", "RLC": b"\x33"}[op]
    if op == "CLR" and a == ["C"]:
        return b"\xc3"
    if op == "CPL" and a == ["A"]:
        return b"\xf4"
    if op in ("INC", "DEC"):
        o = 0x10 if op == "DEC" else 0
        return {"DPTR": b"\xa3", "A": bytes([o + 4]), "R": bytes([o + 8 + n[0]]),
                "d": bytes([o + 5]) + bytes([val(a[0]) & 0xFF] if k[0] == "d" else [])}[k[0]]
    if op in ("ADD", "ADDC", "ORL", "ANL", "XRL", "SUBB") and k[0] == "A":
        o = {"ADD": 0x20, "ADDC": 0x30, "ORL": 0x40, "ANL": 0x50, "XRL": 0x60, "SUBB": 0x90}[op]
        return bytes([o + 8 + n[1]]) if k[1] == "R" else bytes([o + 6 + n[1]]) if k[1] == "@" else bytes([o + (4 if k[1] == "#" else 5), val(a[1]) & 0xFF])
    if op in ("ORL", "ANL") and k == ["d", "#"]:
        return bytes([0x43 if op == "ORL" else 0x53, val(a[0]), val(a[1])])
    if op == "MOVX":
        return {("A", "@D"): b"\xe0", ("@D", "A"): b"\xf0", ("A", "@"): bytes([0xE2 + n[1]]),
                ("@", "A"): bytes([0xF2 + n[0]])}[tuple(k)]
    if op == "MOV":
        if k[0] == "DPTR":
            return b"\x90" + val(a[1]).to_bytes(2, "big")
        t = tuple(k)
        v = [val(x) & 0xFF if q in ("#", "d") else 0 for x, q in zip(a, k)]
        table = {("A", "R"): [0xE8 + n[1]], ("A", "d"): [0xE5, v[1]], ("A", "#"): [0x74, v[1]],
                 ("R", "A"): [0xF8 + n[0]], ("R", "d"): [0xA8 + n[0], v[1]], ("R", "#"): [0x78 + n[0], v[1]],
                 ("d", "A"): [0xF5, v[0]], ("d", "R"): [0x88 + n[1], v[0]], ("d", "d"): [0x85, v[1], v[0]],
                 ("d", "#"): [0x75, v[0], v[1]], ("@", "A"): [0xF6 + n[0]], ("A", "@"): [0xE6 + n[1]], ("@", "#"): [0x76 + n[0], v[1]]}
        return bytes(table[t])
    raise ValueError(f"cannot assemble: {s}")
