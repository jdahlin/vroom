#!/usr/bin/env python3
"""The assembler's hand-written A64 tables against the generated ISA header.

  bench/a64-isa-check.py [--check|--bless] [--header FILE]

Every `{"name", K_..., base}` of the mns table and every vtab entry of
src/arch/a64/as/enc.cpp has a base word.  The generated header
(build/linux/src/generated/include/arch/a64/isa.h, from LLVM's AArch64 .td) lists
each mnemonic's instruction forms (fixed bits and values).  A base word the
forms do not contain is a table entry that is an alias, a family base with
modifier bits, or drift from LLVM.  --check: none beyond
bench/a64-isa-check.baseline (those known), and none of them matching now;
--bless rewrites it."""
import argparse, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--bless", action="store_true")
    ap.add_argument("--header", default=os.path.join(
        ROOT, "build/linux/src/generated/include/arch/a64/isa.h"))
    a = ap.parse_args()
    h = open(a.header).read()
    names = re.search(r"a64_op_names\[a64_op_count\] = \{(.*?)\n\};", h, re.S).group(1)
    names = re.findall(r'"([^"]+)"', names)
    first = [int(x) for x in re.search(r"a64_form_first\[a64_op_count \+ 1\] = \{(.*?)\n\};", h, re.S).group(1).replace(",", " ").split()]
    forms = re.findall(r"\{0x([0-9a-f]{8}), 0x([0-9a-f]{8}), \d+, \d+, \d+, \d+, \d\},", h)
    forms = [(int(m, 16), int(v, 16)) for m, v in forms]
    by = {n: forms[first[i]:first[i + 1]] for i, n in enumerate(names)}
    src = open(os.path.join(ROOT, "src/arch/a64/as/enc.cpp")).read()
    rev = {}
    for i, n in enumerate(names):
        key = n.replace(".", "_")
        if key in ("and", "not", "or", "xor", "asm", "register", "int", "if", "else", "for", "do", "new", "delete"):
            key += "_"
        rev[key] = n
    entries = []
    a0 = src.index("static const Mn mns[]")
    a1 = src.index("\n};", a0)
    for m in re.finditer(r'^\s*\{a64_op::([a-z0-9_]+),\s*K_[A-Z0-9_]+,\s*(0x[0-9a-fA-F]+)', src[a0:a1], re.M):
        entries.append((rev.get(m.group(1), m.group(1)), int(m.group(2), 16)))
    v0 = src.index("static const Vf vtab[]")
    v1 = src.index("\n};", v0)
    for m in re.finditer(r"\{a64_op::([a-z0-9_]+),\s*VS_[A-Z]+,\s*[A-Z_|0-9]+,\s*(0x[0-9a-fA-F]+)", src[v0:v1]):
        entries.append((rev.get(m.group(1), m.group(1)), int(m.group(2), 16)))
    unmatched = []
    for n, base in entries:
        fs = by.get(n)
        if fs is None:
            unmatched.append(f"{n} (no such mnemonic)")
        elif not any((base & mask) == value for mask, value in fs):
            unmatched.append(f"{n} {base:#010x}")
    # the other hand-written instruction words: the code generator's records
    # (obj.cpp), SVE's tables, the emitter's helpers (a64.h)
    everything = [f for fs in by.values() for f in fs]
    words = 0
    for rel in ("src/arch/a64/codegen/obj.cpp", "src/arch/a64/as/sve.inc", "src/include/arch/a64/a64.h"):
        text = open(os.path.join(ROOT, rel)).read()
        for w in sorted({int(x, 16) for x in re.findall(r"\b0x([0-9a-fA-F]{8})u?\b", text)}):
            words += 1
            # the code ORs in size, sf, Q and opc bits later: a base word may
            # leave bits 31:30 and 23:22 to it
            loose = 0xc0c00000
            if not any((w & mask & ~loose) == (value & ~loose) for mask, value in everything):
                unmatched.append(f"{os.path.basename(rel)} {w:#010x}")
    in_tables = [u for u in unmatched if u.split()[0] not in ("obj.cpp", "sve.inc", "a64.h")]
    print(f"{len(entries)} table entries, {len(entries) - len(in_tables)} match a generated form, "
          f"{len(in_tables)} do not")
    print(f"{words} words in obj.cpp, sve.inc and a64.h, {len(unmatched) - len(in_tables)} match no form")
    base = os.path.join(ROOT, "bench/a64-isa-check.baseline")
    if a.bless:
        open(base, "w").write("\n".join(sorted(unmatched)) + "\n")
        return
    if a.check:
        known = set(open(base).read().split("\n")) if os.path.exists(base) else set()
        new = [u for u in unmatched if u not in known]
        fixed = [k for k in known if k and k not in unmatched]
        for u in new:
            print("new:", u)
        for k in fixed:
            print("now matches (remove from the baseline):", k)
        sys.exit(1 if new or fixed else 0)
    for u in unmatched[:20]:
        print("  ", u)


main()
