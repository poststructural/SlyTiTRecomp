"""Find the switch targets of an SPU program: `bi $rX` with the compiler's table behind it.

The compiler puts the table right after the branch (or on the next 16 bytes): one word per case,
an address, or in position independent code the distance from the table. The bounds check before
the branch (`clgti $r, index, last`) gives the number of cases. Nothing else in the code names
these targets, so a lift that doesn't read the table has no function for them.
"""
import struct


def switch_targets(insns, code, base, end=None):
    """[(address of the bi, cases, sorted targets)]; insns is disassemble_spu(code, base)."""
    end = end or base + len(code)
    found = []
    for x, i in enumerate(insns):
        if i.mnemonic != "bi" or str(i.operands).strip().endswith("$r0"):
            continue
        n = next((int(str(j.operands).split(",")[-1], 0) + 1 for j in reversed(insns[max(0, x - 24):x])
                  if j.mnemonic in ("clgti", "clgtbi", "clgthi")), 0)
        if n < 2:
            continue
        best = None
        for table in {i.addr + 4, (i.addr + 19) & ~15}:
            if table + 4 * n > end:
                continue
            words = struct.unpack_from(f">{n}I", code, table - base)
            for rel in (table, 0):
                t = [(w + rel) & 0xFFFFFFFF for w in words]
                if any(v & 3 or not base <= v < end or table <= v < table + 4 * n for v in t):
                    continue
                far = min(abs(v - table) for v in t)      # the cases stand next to their table
                if best is None or far < best[0]:
                    best = (far, sorted(set(t)))
        if best and best[0] <= 0x2000:
            found.append((i.addr, n, best[1]))
    return found


if __name__ == "__main__":
    import json, os, sys
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    sys.path.insert(0, os.path.join(root, "ps3recomp", "tools"))
    from spu_disasm import disassemble_spu
    lost = 0
    for p in json.load(open(f"{root}/work/spu_lifted/manifest.json")):
        d = f"{root}/work/spu_lifted/{p['name']}"
        code = open(f"{d}/code.bin", "rb").read()
        starts = {s for s, _ in json.load(open(f"{d}/lift.json"))["functions"]}
        t = switch_targets(list(disassemble_spu(code, p["base"])), code, p["base"])
        miss = sorted({v for _, _, ts in t for v in ts} - starts)
        lost += len(miss)
        if t:
            print(p["name"], len(t), "tables, targets without a function:", len(miss), [hex(v) for v in miss[:12]])
    print("in all", lost)
