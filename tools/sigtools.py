"""Signature tools for the COTW SDK (game exe only - never used on other people's binaries).

  python3 sigtools.py disas <exe> <rva> [n_bytes]          capstone listing
  python3 sigtools.py fn    <exe> <rva>                     shortest unique pattern starting at rva
  python3 sigtools.py xref  <exe> <global_rva>              unique pattern for an instruction that loads the global
                                                            (prints pattern, disp_off, insn_len)
  python3 sigtools.py check <exe> <sigs.inc>                every row: 1 match, resolves to expected rva
"""
import re
import struct
import sys

import capstone
import numpy as np
import pefile


class Exe:
    def __init__(self, path):
        self.pe = pefile.PE(path, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.md.detail = True
        self.sections = []  # (va, bytes, executable)
        for s in self.pe.sections:
            data = s.get_data()
            vs = s.Misc_VirtualSize or len(data)
            data = data[:vs] + b"\0" * max(0, vs - len(data))
            self.sections.append((s.VirtualAddress, data, bool(s.Characteristics & 0x20000000)))

    def read(self, rva, n):
        for va, data, _ in self.sections:
            if va <= rva < va + len(data):
                return data[rva - va: rva - va + n]
        raise ValueError("rva %x not in a section" % rva)

    def code(self):
        return [(va, data) for va, data, x in self.sections if x]

    def count(self, pat, limit=2):
        """matches of pat (list of int, -1 = any) in executable sections -> list of rvas (up to limit)"""
        out = []
        fixed = [(i, b) for i, b in enumerate(pat) if b >= 0]
        if not fixed:
            return out
        a0, b0 = fixed[0]
        for va, data in self.code():
            arr = np.frombuffer(data, dtype=np.uint8)
            n = len(arr) - len(pat) + 1
            if n <= 0:
                continue
            mask = arr[a0:a0 + n] == b0
            for i, b in fixed[1:]:
                mask &= arr[i:i + n] == b
                if not mask.any():
                    break
            for idx in np.nonzero(mask)[0]:
                out.append(va + int(idx))
                if len(out) >= limit:
                    return out
        return out

    def insn_pattern(self, rva):
        """bytes of the instruction at rva with rip-disp / rel immediates wildcarded -> (pattern list, insn)"""
        buf = self.read(rva, 16)
        insn = next(self.md.disasm(buf, self.base + rva, 1))
        pat = list(insn.bytes)
        x = insn
        try:
            if x.disp_size and any(op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP
                                   for op in x.operands):
                for k in range(x.disp_offset, x.disp_offset + x.disp_size):
                    pat[k] = -1
            if x.imm_size and x.group(capstone.CS_GRP_BRANCH_RELATIVE):
                for k in range(x.imm_offset, x.imm_offset + x.imm_size):
                    pat[k] = -1
        except Exception:
            pass
        return pat, insn


def fmt(pat):
    return " ".join("??" if b < 0 else "%02X" % b for b in pat)


def parse(text):
    return [-1 if t in ("?", "??") else int(t, 16) for t in text.split()]


def shortest_from(exe, rva, min_len=12, max_insns=40):
    pat = []
    cur = rva
    for _ in range(max_insns):
        p, insn = exe.insn_pattern(cur)
        pat += p
        cur += insn.size
        if len(pat) >= min_len and len(exe.count(pat)) == 1:
            return pat
    return None


def find_xrefs(exe, target, limit=50):
    """instructions `REX 8B/8D modrm(rip)` (7 bytes) whose rip target == target rva"""
    res = []
    for va, data in exe.code():
        arr = np.frombuffer(data, dtype=np.uint8)
        n = len(arr) - 7
        rex = (arr[:n] & 0xF0) == 0x40
        op = (arr[1:n + 1] == 0x8B) | (arr[1:n + 1] == 0x8D)
        modrm = (arr[2:n + 2] & 0xC7) == 0x05
        cand = np.nonzero(rex & op & modrm)[0]
        for i in cand:
            disp = struct.unpack_from("<i", data, int(i) + 3)[0]
            if va + int(i) + 7 + disp == target:
                res.append(va + int(i))
                if len(res) >= limit:
                    return res
    return res


def find_sse_xrefs(exe, target, limit=50):
    """SSE loads/ops `F3 [REX] 0F xx modrm(rip) disp32` -> list of (rva, disp_off, insn_len)"""
    res = []
    for va, data in exe.code():
        arr = np.frombuffer(data, dtype=np.uint8)
        n = len(arr) - 9
        f3 = arr[:n] == 0xF3
        for rex, off in ((False, 0), (True, 1)):
            m = f3.copy()
            if rex:
                m &= (arr[1:n + 1] & 0xF0) == 0x40
            m &= arr[1 + off:n + 1 + off] == 0x0F
            m &= (arr[3 + off:n + 3 + off] & 0xC7) == 0x05
            for i in np.nonzero(m)[0]:
                doff = 4 + off
                disp = struct.unpack_from("<i", data, int(i) + doff)[0]
                if va + int(i) + doff + 4 + disp == target:
                    res.append((va + int(i), doff, doff + 4))
                    if len(res) >= limit:
                        return res
    return res


def cmd_disas(exe, rva, n=64):
    for i in exe.md.disasm(exe.read(rva, n), exe.base + rva):
        print("%08x  %-24s %s %s" % (i.address - exe.base, i.bytes.hex(), i.mnemonic, i.op_str))


def cmd_xref(exe, target):
    for ref in find_xrefs(exe, target):
        pat = shortest_from(exe, ref)
        if pat:
            print("%s|3|7  (at %x)" % (fmt(pat), ref))
            return pat, ref
    print("no unique xref")
    return None, None


ROW = re.compile(r'HX_SIG\(\s*(\w+)\s*,\s*(FN|RIP)\s*,\s*"([^"]+)"\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(0x[0-9a-fA-F]+)\s*\)')


def cmd_check(exe, inc):
    rows = ROW.findall(open(inc).read())
    ok = 0
    for name, kind, pat, doff, ilen, exp in rows:
        m = exe.count(parse(pat), limit=3)
        exp = int(exp, 16)
        if len(m) != 1:
            print("FAIL %s: %d matches" % (name, len(m)))
            continue
        a = m[0]
        if kind == "RIP":
            disp = struct.unpack("<i", exe.read(a + int(doff), 4))[0]
            a = a + int(ilen) + disp
        if a != exp:
            print("FAIL %s: resolves to %x, expected %x" % (name, a, exp))
            continue
        ok += 1
    print("OK %d/%d" % (ok, len(rows)) if ok == len(rows) else "FAILED %d/%d" % (ok, len(rows)))
    return ok == len(rows)


if __name__ == "__main__":
    c, path = sys.argv[1], sys.argv[2]
    exe = Exe(path)
    if c == "disas":
        cmd_disas(exe, int(sys.argv[3], 16), int(sys.argv[4]) if len(sys.argv) > 4 else 64)
    elif c == "fn":
        p = shortest_from(exe, int(sys.argv[3], 16))
        print(fmt(p) if p else "no unique pattern")
    elif c == "xref":
        cmd_xref(exe, int(sys.argv[3], 16))
    elif c == "check":
        sys.exit(0 if cmd_check(exe, sys.argv[3]) else 1)
