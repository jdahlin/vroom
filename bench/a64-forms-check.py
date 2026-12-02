#!/usr/bin/env python3
"""The generated simple forms (arch/a64/isa.h: registers and plain immediates)
against llvm-mc: for every such form a few instructions (low, middle and high
register numbers, sp/zr where the slot allows, the ends of an immediate range)
are assembled by vasm and by llvm-mc, and the words must be equal.

  bench/a64-forms-check.py [-v] [MNEMONIC...]"""
import argparse, os, re, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("VCC_BIN", os.path.join(ROOT, "build/linux/src"))
MC = next((p for p in ("/usr/lib/llvm-23/bin/llvm-mc", "llvm-mc-23", "llvm-mc") if os.path.exists(p) or subprocess.run(["which", p], capture_output=True).returncode == 0), "llvm-mc")

def load(header):
    h = open(header).read()
    names = re.findall(r'"([^"]+)"', re.search(r"a64_op_names\[a64_op_count\] = \{(.*?)\n\};", h, re.S).group(1))
    operands = re.findall(r'"([^"]+)"', re.search(r"a64_operand_names\[\] = \{(.*?)\n\};", h, re.S).group(1))
    first = [int(x) for x in re.search(r"a64_form_first\[a64_op_count \+ 1\] = \{(.*?)\n\};", h, re.S).group(1).replace(",", " ").split()]
    forms = re.findall(r"\{0x([0-9a-f]{8}), 0x([0-9a-f]{8}), (\d+), (\d+), (\d+), (\d+), (\d)\},", h)
    args = re.findall(r"\{static_cast<a64_operand>\((\d+)\), a64_slot::(\w+), (-?\d+), (-?\d+), static_cast<a64_operand>\((\d+)\), (\d+)\},", h)
    return names, operands, first, forms, args

def spell(slot, lo, hi, variant, scale=1, k=0):
    # a different register for each operand of the instruction
    r = ([1, 17, 28, 9][variant % 4] + 5 * k) % 29
    if slot == "gpr32": return "wzr" if variant == 3 and k == 0 else f"w{r}"
    if slot == "gpr32sp": return "wsp" if variant == 3 and k == 0 else f"w{r}"
    if slot == "gpr64": return "xzr" if variant == 3 and k == 0 else f"x{r}"
    if slot == "gpr64sp": return "sp" if variant == 3 and k == 0 else f"x{r}"
    if slot == "addsub_imm":
        return ["#5", "#4095", "#7, lsl #12", "#4096"][variant % 4]
    if slot == "logical_imm32":
        return ["#0xff", "#0x55555555", "#0xf0f0f0f0", "#0x7ffffffe"][variant % 4]
    if slot == "logical_imm64":
        return ["#0xff", "#0x5555555555555555", "#0xff00ff00ff00ff00", "#0x7ffffffffffffffe"][variant % 4]
    if slot.startswith("shreg_"):
        wide = slot.endswith("64")
        reg = ("x" if wide else "w") + str(r)
        ops = ["lsl", "lsr", "asr"] + (["ror"] if "logic" in slot else [])
        return [reg, f"{reg}, {ops[0]} #3", f"{reg}, {ops[-1]} #{31 if not wide else 63}", f"{reg}, {ops[1]} #0"][variant % 4]
    if slot in ("ext_w", "ext_x_w"):
        return [f"w{r}", f"w{r}, uxtb #2", f"w{r}, sxtw", f"w{r}, uxth #4"][variant % 4]
    if slot == "ext_x_x":
        return [f"x{r}", f"x{r}, lsl #3", f"x{r}, sxtx #1", f"x{r}, uxtx"][variant % 4]
    if slot.startswith("mov_wide"):
        top = 48 if slot.endswith("64") else 16
        return ["#5", "#65535", f"#9, lsl #{top}", "#1, lsl #16"][variant % 4]
    if slot == "cond":
        return ["eq", "ne", "hs", "le"][variant % 4]
    if slot.startswith("mem_"):
        base = "sp" if variant == 3 and k == 0 else f"x{r}"
        off = "#" + str(scale * [lo, hi, (lo + hi) // 2, hi][variant % 4])
        return {"mem_base": f"[{base}]", "mem_off": f"[{base}, {off}]", "mem_pre": f"[{base}, {off}]!",
                "mem_post": f"[{base}], {off}"}[slot]
    if slot.startswith("vec_"):
        return f"v{r}.{slot[4:]}"
    if slot.startswith("fpr"):
        return {"fpr8": "b", "fpr16": "h", "fpr32": "s", "fpr64": "d", "fpr128": "q"}[slot] + str(r)
    return "#" + str(scale * [lo, hi, (lo + hi) // 2, hi][variant % 4])

BASELINE = os.path.join(ROOT, "bench/a64-forms-check.baseline")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-v", action="store_true")
    ap.add_argument("--check", action="store_true", help="fail on a DIFF, or a LENIENT line beyond the baseline")
    ap.add_argument("--bless", action="store_true", help="rewrite the LENIENT baseline")
    ap.add_argument("mnemonic", nargs="*")
    a = ap.parse_args()
    names, operands, first, forms, args = load(os.path.join(BIN, "generated/include/arch/a64/isa.h"))
    lines = []
    for i, name in enumerate(names):
        if a.mnemonic and name not in a.mnemonic: continue
        for f in forms[first[i]:first[i + 1]]:
            if f[6] != "1": continue
            fa, n = int(f[4]), int(f[5])
            for v in range(4):
                ops = [spell(args[fa + k][1], int(args[fa + k][2]), int(args[fa + k][3]), v, int(args[fa + k][5]), k) for k in range(n)]
                lines.append(f"{name} {', '.join(ops)}" if ops else name)
    lines = sorted(set(lines))
    same = diff = gap = lenient = both_reject = 0
    lenient_lines, gap_by_mnemonic = [], {}
    with tempfile.TemporaryDirectory() as t:
        open(f"{t}/a.s", "w").write("\n".join(lines) + "\n")
        # llvm-mc keeps going after an error: the lines it rejects are named
        # by number on stderr, the others encode in order
        mc = subprocess.run([MC, "--triple=aarch64", "-mattr=+all", "-show-encoding", f"{t}/a.s"], capture_output=True, text=True)
        rejected = {int(m) for m in re.findall(r"a\.s:(\d+):\d+: error", mc.stderr)}
        enc = re.findall(r"encoding: \[(.*?)\]", mc.stdout)
        accepted = [i for i in range(1, len(lines) + 1) if i not in rejected]
        if len(enc) != len(accepted):
            print(f"a64-forms-check: llvm-mc gave {len(enc)} encodings for {len(accepted)} accepted lines")
            return 1
        want = {accepted[k]: [int(x, 16) for x in e.split(",") if x.strip().startswith("0x")] for k, e in enumerate(enc)}
        for number, l in enumerate(lines, 1):
            open(f"{t}/l.s", "w").write(l + "\n")
            r = subprocess.run([f"{BIN}/vasm", f"{t}/l.s", "-o", f"{t}/l.o"], capture_output=True, text=True)
            got = None
            if r.returncode == 0:
                subprocess.run(["/usr/lib/llvm-23/bin/llvm-objcopy", "-O", "binary", "-j", ".text", f"{t}/l.o", f"{t}/l.bin"])
                got = list(open(f"{t}/l.bin", "rb").read())
            w = want.get(number)
            if w is None and got is None:
                both_reject += 1
            elif w is None:
                lenient += 1; lenient_lines.append(l)       # vasm accepts what llvm-mc rejects
            elif got is None:
                gap += 1; gap_by_mnemonic[l.split()[0]] = gap_by_mnemonic.get(l.split()[0], 0) + 1   # vasm lacks it
            elif got != w:
                diff += 1
                print("DIFF", l, "llvm-mc", [hex(x) for x in w], "vasm", [hex(x) for x in got])
            else:
                same += 1
    known = set(open(BASELINE).read().split("\n")) if os.path.exists(BASELINE) else set()
    new = [l for l in lenient_lines if l not in known]
    if a.bless:
        open(BASELINE, "w").write("\n".join(sorted(lenient_lines)) + "\n")
    if a.v:
        for l in lenient_lines: print("LENIENT", l)
        for m, c in sorted(gap_by_mnemonic.items()): print("GAP", m, c)
    for l in new[:15]: print("NEW LENIENT", l)
    print(f"a64-forms-check: {same} identical, {diff} differ, {gap} not assembled by vasm ({len(gap_by_mnemonic)} mnemonics), "
          f"{lenient} accepted by vasm but rejected by llvm-mc ({len(new)} beyond the baseline), {both_reject} rejected by both")
    return 1 if a.check and (diff or new) else 0

sys.exit(main())
