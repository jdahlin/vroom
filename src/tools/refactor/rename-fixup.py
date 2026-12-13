#!/usr/bin/env python3
"""after rename-symbol: rename at each line:column clang says still has the old name"""
import re,subprocess,sys
def camel(s): return ''.join(w[:1].upper()+w[1:].lower() for w in s.split('_') if w)
out=subprocess.run(['cmake','--build','--preset','vcc','-j','16']+sys.argv[1:]+['--','-k','0'],cwd='src',capture_output=True,text=True)
text=out.stdout+out.stderr
fix=set()
for m in re.finditer(r"^(/\S+?):(\d+):(\d+): error: (?:no member named '(\w+)'|use of undeclared identifier '(\w+)'|missing return type for function '(\w+)'|unknown type name '(entity|type|constness)'|no type named '(entity|type|constness)')",text,re.M):
    f,l,c=m.group(1),int(m.group(2)),int(m.group(3)); n=next(g for g in m.groups()[3:] if g)
    fix.add((f,l,c,n))
done=0
for f,l,c,n in sorted(fix,key=lambda x:(x[0],x[1],-x[2])):
    L=open(f,'rb').read().split(b'\n'); s=L[l-1]; new=camel(n).encode(); o=n.encode()
    i=s.find(o,max(c-1,0))
    if i<0 or new==o or '/build/' in f or not (n.islower() or n.isupper()): continue
    L[l-1]=s[:i]+new+s[i+len(o):]; open(f,'wb').write(b'\n'.join(L)); done+=1
errs=sorted(set(l for l in text.splitlines() if ': error:' in l))
print('fixed',done,'errors',len(errs))
for e in errs[:30]: print(re.sub(r'^.*?/src/','',e)[:190])
if not done and out.returncode:
    print(text[-4000:])
    sys.exit(1)
