#!/usr/bin/env python3
"""Generate a 65C02 from the Reload emulator's 6502.

Reads third_party/reload-emulator/src/chips/mos6502cpu.h (never edited) and
writes mos65c02cpu.h: the same cycle-stepped CPU under the prefix
mos65c02cpu, with the CMOS 65C02's instructions in place of the NMOS
6502's undocumented ones. What changes from the 6502:

- the new instructions: BRA, PHX/PHY/PLX/PLY, STZ, TRB/TSB, INC A/DEC A,
  the (zp) addressing of ORA/AND/EOR/ADC/STA/LDA/CMP/SBC, BIT #/zp,X/abs,X
  and JMP (abs,X);
- JMP (abs) reads its pointer across a page boundary, in 6 cycles;
- BRK, IRQ, NMI and reset clear the decimal flag;
- ADC and SBC in decimal mode set N and Z from the decimal result;
- every other undefined opcode is a NOP with the 65C02's length and cycles.

The Apple //e enhanced has a 65C02 without the Rockwell bit instructions, so
their opcodes (x7, xF) are one-byte NOPs. --rockwell builds BBR/BBS/RMB/SMB
instead, which Klaus Dormann's prebuilt 65C02 test needs.

The includer may define MOS65C02CPU_TICK_ATTR, attributes for the
implementation of mos65c02cpu_tick (a section in RAM, for instance).

Not modelled: the extra cycle of ADC/SBC in decimal mode, the 6-cycle
ASL/LSR/ROL/ROR abs,X without a page crossing, and the 65C02's dummy
accesses where they differ from the 6502's (read-read-write instead of
read-write-write, the last operand byte read on an indexed page crossing).

Usage: gen_65c02.py [--rockwell] <mos6502cpu.h> <mos65c02cpu.h>
"""

import re
import sys

ROCKWELL = False


def operation(name):
    """The C statements of a read instruction's last cycle, value in _GD()."""
    return {
        "ORA": ["c->A |= _GD();", "_NZ(c->A);"],
        "AND": ["c->A &= _GD();", "_NZ(c->A);"],
        "EOR": ["c->A ^= _GD();", "_NZ(c->A);"],
        "ADC": ["_mos65c02cpu_adc(c, _GD());"],
        "LDA": ["c->A = _GD();", "_NZ(c->A);"],
        "CMP": ["_mos65c02cpu_cmp(c, c->A, _GD());"],
        "SBC": ["_mos65c02cpu_sbc(c, _GD());"],
        "BIT": ["_mos65c02cpu_bit(c, _GD());"],
    }[name]


def zp_indirect_read(name):
    return [
        ["_SA(c->PC++);"],
        ["c->AD = _GD();", "_SA(c->AD);"],
        ["_SA((c->AD + 1) & 0xFF);", "c->AD = _GD();"],
        ["_SA((_GD() << 8) | c->AD);"],
        operation(name) + ["_FETCH();"],
    ]


def zp_indirect_store():
    return [
        ["_SA(c->PC++);"],
        ["c->AD = _GD();", "_SA(c->AD);"],
        ["_SA((c->AD + 1) & 0xFF);", "c->AD = _GD();"],
        ["_SA((_GD() << 8) | c->AD);", "_SD(c->A);", "_WR();"],
        ["_FETCH();"],
    ]


def test_and_set(zero_page, write):
    """TSB/TRB: Z from A AND memory, then the changed byte written back."""
    head = [["_SA(c->PC++);"], ["_SA(_GD());"]] if zero_page else [
        ["_SA(c->PC++);"],
        ["_SA(c->PC++);", "c->AD = _GD();"],
        ["_SA((_GD() << 8) | c->AD);"],
    ]
    return head + [
        ["c->AD = _GD();"],
        ["c->zf = (c->AD & c->A) == 0;", "_SD(%s);" % write, "_WR();"],
        ["_FETCH();"],
    ]


def push(reg):
    return [["_SA(c->PC);"], ["_SAD(0x0100 | c->S--, c->%s);" % reg, "_WR();"], ["_FETCH();"]]


def pull(reg):
    return [
        ["_SA(c->PC);"],
        ["_SA(0x0100 | c->S++);"],
        ["_SA(0x0100 | c->S);"],
        ["c->%s = _GD();" % reg, "_NZ(c->%s);" % reg, "_FETCH();"],
    ]


def jump_indirect(index):
    add = " + c->X" if index else ""
    return [
        ["_SA(c->PC++);"],
        ["_SA(c->PC++);", "c->AD = _GD();"],
        ["c->AD = ((_GD() << 8) | c->AD)%s;" % add, "_SA(c->PC - 1);"],
        ["_SA(c->AD);"],
        ["_SA(c->AD + 1);", "c->AD = _GD();"],
        ["c->PC = (_GD() << 8) | c->AD;", "_FETCH();"],
    ]


def nop(length, cycles):
    if length == 1 and cycles == 1:
        return [["_FETCH();"]]
    steps = [["_SA(c->PC++);"]]
    if length == 2 and cycles == 3:
        steps.append(["_SA(_GD());"])
    elif length == 2 and cycles == 4:
        steps += [["c->AD = _GD();", "_SA(c->AD);"], ["_SA((c->AD + c->X) & 0x00FF);"]]
    elif length == 3 and cycles == 4:
        steps += [["_SA(c->PC++);", "c->AD = _GD();"], ["_SA((_GD() << 8) | c->AD);"]]
    elif length == 3 and cycles == 8:
        steps += [["_SA(c->PC++);"]] + [["_SA(c->PC - 1);"]] * 5
    else:
        assert (length, cycles) == (2, 2)
    return steps + [["_FETCH();"]]


def rmb_smb(bit, setting):
    write = "c->AD | 0x%02X" % (1 << bit) if setting else "c->AD & 0x%02X" % (0xFF ^ (1 << bit))
    return [
        ["_SA(c->PC++);"],
        ["_SA(_GD());"],
        ["c->AD = _GD();"],
        ["_SD(%s);" % write, "_WR();"],
        ["_FETCH();"],
    ]


def bbr_bbs(bit, setting):
    test = ("(c->AD & 0x%02X)" if setting else "!(c->AD & 0x%02X)") % (1 << bit)
    return [
        ["_SA(c->PC++);"],
        ["_SA(_GD());"],
        ["c->AD = _GD();"],
        ["_SA(c->PC++);"],
        [
            "if (%s) {" % test,
            "    c->AD = c->PC + (int8_t)_GD();",
            "    _SA(c->PC);",
            "} else {",
            "    _FETCH();",
            "}",
        ],
        [
            "if ((c->AD & 0xFF00) == (c->PC & 0xFF00)) {",
            "    c->PC = c->AD;",
            "    _FETCH();",
            "}",
        ],
        ["c->PC = c->AD;", "_FETCH();"],
    ]


def bra():
    return [
        ["_SA(c->PC++);"],
        ["_SA(c->PC);", "c->AD = c->PC + (int8_t)_GD();"],
        [
            "_SA((c->PC & 0xFF00) | (c->AD & 0x00FF));",
            "if ((c->AD & 0xFF00) == (c->PC & 0xFF00)) {",
            "    c->PC = c->AD;",
            "    c->irq_pip >>= 1;",
            "    c->nmi_pip >>= 1;",
            "    _FETCH();",
            "}",
        ],
        ["c->PC = c->AD;", "_FETCH();"],
    ]


def opcodes():
    """65C02 opcode -> (name, cycle steps); each step a list of C statements."""
    ops = {}
    for i, name in enumerate(["ORA", "AND", "EOR", "ADC", "STA", "LDA", "CMP", "SBC"]):
        op = 0x12 + 0x20 * i
        ops[op] = (name + " (zp)", zp_indirect_store() if name == "STA" else zp_indirect_read(name))
    ops[0x04] = ("TSB zp", test_and_set(True, "c->AD | c->A"))
    ops[0x0C] = ("TSB abs", test_and_set(False, "c->AD | c->A"))
    ops[0x14] = ("TRB zp", test_and_set(True, "c->AD & ~c->A"))
    ops[0x1C] = ("TRB abs", test_and_set(False, "c->AD & ~c->A"))
    ops[0x1A] = ("INC A", [["_SA(c->PC);"], ["c->A++;", "_NZ(c->A);", "_FETCH();"]])
    ops[0x3A] = ("DEC A", [["_SA(c->PC);"], ["c->A--;", "_NZ(c->A);", "_FETCH();"]])
    ops[0x89] = ("BIT #", [["_SA(c->PC++);"], ["c->zf = (c->A & _GD()) == 0;", "_FETCH();"]])
    ops[0x34] = ("BIT zp,X", [
        ["_SA(c->PC++);"],
        ["c->AD = _GD();", "_SA(c->AD);"],
        ["_SA((c->AD + c->X) & 0x00FF);"],
        operation("BIT") + ["_FETCH();"],
    ])
    ops[0x3C] = ("BIT abs,X", [
        ["_SA(c->PC++);"],
        ["_SA(c->PC++);", "c->AD = _GD();"],
        [
            "c->AD |= _GD() << 8;",
            "_SA((c->AD & 0xFF00) | ((c->AD + c->X) & 0xFF));",
            "c->IR += (~((c->AD >> 8) - ((c->AD + c->X) >> 8))) & 1;",
        ],
        ["_SA(c->AD + c->X);"],
        operation("BIT") + ["_FETCH();"],
    ])
    ops[0x5A] = ("PHY", push("Y"))
    ops[0xDA] = ("PHX", push("X"))
    ops[0x7A] = ("PLY", pull("Y"))
    ops[0xFA] = ("PLX", pull("X"))
    ops[0x64] = ("STZ zp", [["_SA(c->PC++);"], ["_SAD(_GD(), 0);", "_WR();"], ["_FETCH();"]])
    ops[0x74] = ("STZ zp,X", [
        ["_SA(c->PC++);"],
        ["c->AD = _GD();", "_SA(c->AD);"],
        ["_SAD((c->AD + c->X) & 0x00FF, 0);", "_WR();"],
        ["_FETCH();"],
    ])
    ops[0x9C] = ("STZ abs", [
        ["_SA(c->PC++);"],
        ["_SA(c->PC++);", "c->AD = _GD();"],
        ["_SAD((_GD() << 8) | c->AD, 0);", "_WR();"],
        ["_FETCH();"],
    ])
    ops[0x9E] = ("STZ abs,X", [
        ["_SA(c->PC++);"],
        ["_SA(c->PC++);", "c->AD = _GD();"],
        ["c->AD |= _GD() << 8;", "_SA((c->AD & 0xFF00) | ((c->AD + c->X) & 0xFF));"],
        ["_SAD(c->AD + c->X, 0);", "_WR();"],
        ["_FETCH();"],
    ])
    ops[0x6C] = ("JMP (abs)", jump_indirect(False))
    ops[0x7C] = ("JMP (abs,X)", jump_indirect(True))
    ops[0x80] = ("BRA", bra())

    for hi in range(16):
        for lo in (0x03, 0x0B):
            ops.setdefault(hi << 4 | lo, ("NOP", nop(1, 1)))
        for lo in (0x07, 0x0F):
            op = hi << 4 | lo
            bit, setting = hi & 7, hi >= 8
            if not ROCKWELL:
                ops[op] = ("NOP", nop(1, 1))
            elif lo == 0x07:
                ops[op] = (("SMB%d zp" if setting else "RMB%d zp") % bit, rmb_smb(bit, setting))
            else:
                ops[op] = (("BBS%d zp,rel" if setting else "BBR%d zp,rel") % bit, bbr_bbs(bit, setting))
    for op in (0x02, 0x22, 0x42, 0x62, 0x82, 0xC2, 0xE2):
        ops[op] = ("NOP #", nop(2, 2))
    ops[0x44] = ("NOP zp", nop(2, 3))
    for op in (0x54, 0xD4, 0xF4):
        ops[op] = ("NOP zp,X", nop(2, 4))
    ops[0x5C] = ("NOP abs", nop(3, 8))
    for op in (0xDC, 0xFC):
        ops[op] = ("NOP abs", nop(3, 4))
    return ops


def block(op, name, steps):
    assert 1 <= len(steps) <= 8, "%02X" % op
    out = ["        // %s (65C02)\n" % name]
    for k in range(8):
        out.append("        case (0x%02X << 3) | %d:\n" % (op, k))
        for line in steps[k] if k < len(steps) else ["assert(false);"]:
            out.append("            %s\n" % line)
        out.append("            break;\n")
    return "".join(out)


def replace_once(text, old, new, count=1):
    found = text.count(old)
    if found != count:
        sys.exit("gen_65c02.py: expected %d of %r, found %d" % (count, old, found))
    return text.replace(old, new)


def main(argv):
    global ROCKWELL
    if argv and argv[0] == "--rockwell":
        ROCKWELL = True
        argv = argv[1:]
    if len(argv) != 2:
        sys.exit(__doc__)
    src = open(argv[0]).read()

    # The cycle table: each opcode's block runs from its comment line to the
    # next opcode's, the last one to the end of the switch.
    starts = []
    for op in range(256):
        m = re.search(r"^(        //[^\n]*\n)?        case \(0x%02X << 3\) \| 0:\n" % op, src, re.M)
        if not m:
            sys.exit("gen_65c02.py: opcode %02X not found" % op)
        starts.append((m.start(), m.group(1) or ""))
    end = src.index("    }\n    MOS6510CPU_SET_PORT")
    bounds = [s for s, _ in starts] + [end]
    if bounds != sorted(bounds):
        sys.exit("gen_65c02.py: opcodes out of order")

    ops = opcodes()
    out = [src[: bounds[0]]]
    for op in range(256):
        comment = starts[op][1]
        undocumented = "undoc" in comment or "JAM" in comment
        if op in ops:
            if not undocumented and op != 0x6C:
                sys.exit("gen_65c02.py: %02X is documented on the 6502: %s" % (op, comment.strip()))
            out.append(block(op, *ops[op]))
        else:
            if undocumented:
                sys.exit("gen_65c02.py: undocumented %02X has no 65C02 meaning" % op)
            out.append(src[bounds[op] : bounds[op + 1]])
    out.append(src[end:])
    text = "".join(out)

    # BRK, IRQ, NMI and reset clear the decimal flag.
    text = replace_once(
        text,
        "            c->iflag = true;\n            c->bf = true;\n",
        "            c->iflag = true;\n            c->df = false;\n            c->bf = true;\n",
    )
    # N and Z from the decimal result (ADC and SBC; V and C as on the 6502).
    text = replace_once(
        text,
        "        c->A = (ah << 4) | (al & 0x0F);\n    } else {\n",
        "        c->A = (ah << 4) | (al & 0x0F);\n        _NZ(c->A);\n    } else {\n",
        count=2,
    )

    # A hook for the tick's attributes.
    text = replace_once(
        text,
        "void mos6502cpu_tick(mos6502cpu_t* c) {\n",
        "#ifndef MOS65C02CPU_TICK_ATTR\n#define MOS65C02CPU_TICK_ATTR\n#endif\n"
        "MOS65C02CPU_TICK_ATTR void mos6502cpu_tick(mos6502cpu_t* c) {\n",
    )

    # Its own names, so that the 6502 and the 65C02 can be built side by side.
    for old, new in (
        ("mos6502cpu", "mos65c02cpu"),
        ("MOS6502CPU", "MOS65C02CPU"),
        ("mos6510cpu", "mos65c10cpu"),
        ("MOS6510CPU", "MOS65C10CPU"),
        ("_get_flags", "_mos65c02cpu_get_flags"),
        ("_set_flags", "_mos65c02cpu_set_flags"),
    ):
        text = text.replace(old, new)

    header = (
        "// Generated by tools/gen_65c02.py from Reload's src/chips/mos6502cpu.h:\n"
        "// the 65C02%s. Do not edit; edit the generator.\n"
    ) % (" with the Rockwell bit instructions" if ROCKWELL else "")
    with open(argv[1], "w") as f:
        f.write(header + text)


if __name__ == "__main__":
    main(sys.argv[1:])
