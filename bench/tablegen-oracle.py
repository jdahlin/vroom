#!/usr/bin/env python3
"""The TableGen evaluator (src/tools/tablegen) against llvm-tblgen --dump-json.

  bench/tablegen-oracle.py [--bin DIR] [--llvm DIR] [--only REGEX] [-v] TARGET...

TARGET is X86 or AArch64 (work/testsuites/llvm-td, bench/fetch-testsuites.sh
llvm-td).  Per record present in both: each field's resolved value must be
equal after one normalisation of the two JSON shapes; mismatches are counted
per field name.  llvm-tblgen is only the oracle (build/test time, never
needed by the compiler's build)."""
import argparse, collections, json, os, re, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def theirs(v):
    """llvm-tblgen's JSON value in our shape"""
    if isinstance(v, dict):
        kind = v.get("kind")
        if kind == "var":
            return {"var": v["var"]}
        if kind == "varbit":
            return {"var": v["var"], "index": v["index"]}
        if kind == "def":
            return {"def": v["def"]}
        if kind == "dag":
            op = v["operator"]
            items = [[theirs(op), v.get("operator_name") or ""]]
            for a in v["args"]:
                items.append([theirs(a[0]), a[1] or ""])
            return {"dag": items}
        return v
    if isinstance(v, list):
        return [theirs(x) for x in v]
    return v


ANON = re.compile(r"^anonymous_\d+$")


def norm(v):
    """anonymous records are numbered differently: compare them as one name"""
    if isinstance(v, dict):
        if "def" in v and ANON.match(v["def"]):
            return {"def": "anonymous"}
        return {k: norm(x) for k, x in v.items()}
    if isinstance(v, list):
        return [norm(x) for x in v]
    return v


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("targets", nargs="+")
    ap.add_argument("--bin", default=os.path.join(ROOT, "build/tablegen-dump"))
    ap.add_argument("--llvm", default=os.path.join(ROOT, "work/testsuites/llvm-td/llvm"))
    ap.add_argument("--only", default="")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    tblgen = shutil.which("llvm-tblgen") or shutil.which("llvm-tblgen-23")
    if not tblgen:
        sys.exit("llvm-tblgen not found (oracle only)")
    bad = 0
    for target in a.targets:
        td = f"{a.llvm}/lib/Target/{target}/{target}.td"
        inc = ["-I", f"{a.llvm}/include", "-I", f"{a.llvm}/lib/Target/{target}"]
        with tempfile.TemporaryDirectory() as tmp:
            ref = os.path.join(tmp, "ref.json")
            mine = os.path.join(tmp, "mine.json")
            subprocess.run([tblgen, *inc, "--dump-json", td, "-o", ref], check=True)
            cmd = [a.bin, *inc, td]
            if a.only:
                cmd += ["--only", a.only]
            with open(mine, "w") as f:
                r = subprocess.run(cmd, stdout=f, stderr=subprocess.PIPE, text=True)
            print(target, r.stderr.strip())
            if r.returncode:
                bad += 1
                continue
            ref = json.load(open(ref))
            mine = json.load(open(mine))
        pat = re.compile(a.only or ".*")
        names = [n for n, r in ref.items()
                 if not n.startswith("!") and not r.get("!anonymous")
                 and pat.fullmatch(n)]
        missing = [n for n in names if n not in mine]
        extra = [n for n in mine if n not in ref and not n.startswith("anonymous_")]
        mismatch = collections.Counter()
        examples = {}
        errors = collections.Counter()
        err_example = {}
        compared = 0
        for n in names:
            m = mine.get(n)
            if m is None:
                continue
            r = ref[n]
            if m.get("!superclasses") is not None:
                if sorted(set(m["!superclasses"])) != sorted(set(r["!superclasses"])):
                    mismatch["!superclasses"] += 1
                    examples.setdefault("!superclasses", (n, m["!superclasses"], r["!superclasses"]))
            for e in m.get("!errors", []):
                key = e.split(": ", 1)[-1][:70]
                errors[key] += 1
                err_example.setdefault(key, (n, e[:200]))
            for f in (k for k in r if not k.startswith("!")):
                if f not in m:
                    continue
                compared += 1
                if norm(m[f]) != norm(theirs(r[f])):
                    mismatch[f] += 1
                    examples.setdefault(f, (n, m[f], theirs(r[f])))
        print(f"  records: {len(names)} reference, {len(missing)} missing, "
              f"{len(extra)} extra; {compared} fields compared, "
              f"{sum(mismatch.values())} differ, {sum(errors.values())} unresolved")
        for f, c in mismatch.most_common(12 if not a.v else 100):
            n, x, y = examples[f]
            print(f"    {f}: {c}  e.g. {n}\n      ours   {json.dumps(x)[:160]}\n      theirs {json.dumps(y)[:160]}")
        for e, c in errors.most_common(12 if not a.v else 100):
            print(f"    unresolved {c}: {e}  e.g. {err_example[e][0]}: {err_example[e][1]}")
        if missing:
            print("  missing e.g.", missing[:5])
        bad += bool(mismatch or missing)
    sys.exit(1 if bad else 0)


main()
