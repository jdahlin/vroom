#!/usr/bin/env python3
"""
bench/skia/pch-use.py: how much of what a TU includes it needs, by clang
(doc/PLAN-header-units.md): per TU a PCH of its #include lines, then the TU
compiled (-c) against it with -Xclang -print-stats, whose "N/M declarations
read" counts what clang loaded lazily from the PCH.

  bench/skia/pch-use.py DIR   (DIR/skfull: one TU per line, \x1f-separated
                               args, MODE where the mode goes, the source
                               last; DIR/skh/K.cpp: TU K's #include lines)
"""
import subprocess, sys, os, re, concurrent.futures
S=sys.argv[1]
full=open(S+'/skfull').read().splitlines()
def one(i):
    p=full[i].split('\x1f')
    args=[a for a in p[1:-1] if a!='MODE']; src=p[-1]
    pch=f"{S}/pch/{i}.pch"
    r=subprocess.run(['clang++']+args+['-x','c++-header',f"{S}/skh/{i}.cpp",'-o',pch],capture_output=True,text=True)
    if r.returncode: return i, None
    r=subprocess.run(['clang++']+args+['-include-pch',pch,'-c',src,'-o','/dev/null','-Xclang','-print-stats'],capture_output=True,text=True)
    os.unlink(pch)
    out={}
    for k in ('declarations','types','identifiers','macros'):
        m=re.search(r'(\d+)/(\d+) '+k+' read',r.stderr)
        if m: out[k]=(int(m.group(1)),int(m.group(2)))
    return i, out
res=[]
with concurrent.futures.ThreadPoolExecutor(6) as ex:
    for i,o in ex.map(one, range(len(full))):
        if o and 'declarations' in o: res.append(o)
n=len(res)
def tot(k):
    a=sum(o[k][0] for o in res if k in o); b=sum(o[k][1] for o in res if k in o); return a,b
pct=sorted(100*o['declarations'][0]/o['declarations'][1] for o in res)
print(f"{n} TUs (of {len(full)}) with a PCH")
for k in ('declarations','types','identifiers','macros'):
    a,b=tot(k); print(f"  {k:12} read {a:9} of {b:9} ({100*a/b:.1f}%)")
print(f"  declarations read per TU: min {pct[0]:.1f}%  median {pct[n//2]:.1f}%  p90 {pct[int(n*0.9)]:.1f}%  max {pct[-1]:.1f}%")
