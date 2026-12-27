#!/usr/bin/env python3
"""Translate the x86 portions of pinned LLVM Host.cpp into a standalone header,
src/include/port/x86native-data.h, in vcc's style (lower_case names, no
conditional operator).
Usage: gen-x86native.py /path/to/llvm/lib/TargetParser/Host.cpp
Source revision c47d7823685a, LLVM23.1.6; see x86native-LICENSE.txt.
"""
import hashlib,pathlib,re,sys
root=pathlib.Path(__file__).resolve().parents[2]
s=pathlib.Path(sys.argv[1]).read_text()
def func(start):
 p=s.index(start);b=s.index('{',p);depth=1;e=b+1
 while depth:
  if s[e]=='{':depth+=1
  if s[e]=='}':depth-=1
  e+=1
 return s[p:e]
def calls(t):
 t=t.replace('getX86CpuIDAndInfoEx(', 'port::x86_native_cpuid(io, ').replace('getX86CpuIDAndInfo(', 'port::x86_native_cpuid0(io, ').replace('getX86XCR0(', 'port::x86_native_xcr0(io, ')
 return t
def lower_case(t):
 """LLVM's CamelCase variables as lower_case (HasAVX -> has_avx), outside strings and // comments"""
 def name(m):
  w=m[0]
  if w.startswith(('X86','UINT64_C')):return w
  return re.sub(r'(?<=[a-z0-9])(?=[A-Z])','_',w).lower()
 lines=[]
 for line in t.split('\n'):
  if line.lstrip().startswith('#'):lines.append(line);continue
  code,sep,comment=line.partition('//')
  parts=re.split(r'("[^"]*")',code)
  lines.append(''.join(p if p.startswith('"') else re.sub(r'\b[A-Za-z_][A-Za-z0-9_]*\b',name,p) for p in parts)+sep+comment)
 return '\n'.join(lines)
def replace_once(t,old,new):
 """a rewrite of one statement of LLVM's: a new LLVM that words it differently stops here"""
 if t.count(old)!=1:raise SystemExit('gen-x86native.py: Host.cpp no longer has: '+old)
 return t.replace(old,new)
header='''/* -march=native's policy: the host CPU's name and its features from CPUID, read through
 * port::X86NativeIo (x86native-io.h); x86native.h calls these.
 * Generated from LLVM llvm/lib/TargetParser/Host.cpp c47d7823685a.
 * Copyright LLVM contributors. Apache-2.0 WITH LLVM-exception.
 * See x86native-LICENSE.txt. Adapted to vcc's feature masks and style by
 * src/tools/gen-x86native.py; no runtime LLVM dependency.
'''+f' * Source SHA256 {hashlib.sha256(s.encode()).hexdigest()}\n */\n'
out='''#pragma once
#include <array>
#include <cstdint>
#include "arch/x64/x86features.h"
#include "port/x86native-io.h"

namespace port
{
'''
for vendor,typ in [('Intel','StringRef'),('AMD','const char *'),('Hygon','StringRef')]:
 t=func('static '+typ+(' ' if typ=='StringRef' else '')+'get'+vendor+'ProcessorTypeAndSubtype')
 b=t.index('{');t=f'static inline const char *x86_native_{vendor.lower()}(unsigned Family, unsigned Model, X86Features features) '+t[b:]
 t=t.replace('{', '{\n  (void)features;', 1)
 t=t.replace('StringRef CPU;', 'const char *CPU = nullptr;')
 t=re.sub(r'^[ \t]*\*(?:Type|Subtype) = [^;]+;[^\n]*\n','',t,flags=re.M)
 t=re.sub(r'^[ \t]*switch \(\w+\) \{\n(?:[ \t]*case \w+:[^\n]*\n[ \t]*break;[^\n]*\n)+[ \t]*\}\n','',t,flags=re.M)  # a switch that only chose a subtype
 t=re.sub(r'testFeature\(X86::FEATURE_(\w+)\)',r'x86_feature_has(features, X86_FEATURE_\1)',t)
 t=t.replace('X86_FEATURE_SSE4_A','X86_FEATURE_SSE4A')
 out+=lower_case(t)+'\n'
t=func('static void getAvailableFeatures')
t=t[t.index('{'):];t=re.sub(r'auto setFeature = \[&\]\(unsigned F\) \{.*?\};','',t,flags=re.S)
t=re.sub(r'setFeature\(X86::FEATURE_(\w+)\);',r'features.bits[X86_FEATURE_\1 / 64] |= UINT64_C(1) << (X86_FEATURE_\1 % 64);',t)
t=t.replace('X86_FEATURE_SSE4_A','X86_FEATURE_SSE4A')
t=replace_once(t,'{\n  unsigned EAX, EBX;','{\n  X86Features features = {};\n  unsigned EAX = 0, EBX = 0;')
t=t[:-1]+'  return features;\n}'
out+=lower_case('static inline X86Features x86_native_name_features(const port::X86NativeIo *io, unsigned ECX, unsigned EDX, unsigned MaxLeaf) '+calls(t))+'\n'
t=func('StringMap<bool> sys::getHostCPUFeatures()')
t=t[t.index('{'):].replace('  StringMap<bool> Features;\n','').replace('return Features;', 'return false;',1)
known=sorted(set(re.findall(r'Features\["([^"]+)"\]',t)))
t=re.sub(r'Features\["([^"]+)"\]',lambda m:'values[X86_FEATURE_'+re.sub('[^A-Z0-9]','_',m[1].upper())+']',t)
t=t.replace('return Features;','return true;')
t=replace_once(t,'  int AVX10Ver = HasLeaf24 ? (EBX & 0xff) : 0;\n','  int AVX10Ver = 0;\n  if (HasLeaf24)\n    AVX10Ver = static_cast<int>(EBX & 0xff);\n')
out+=lower_case('static inline bool x86_native_values(const port::X86NativeIo *io, std::array<bool, X86_FEATURE_COUNT> &values) '+calls(t))+'\n'
out+='/* the features x86_native_values decides, by id */\ninline constexpr auto x86_native_known = std::to_array<unsigned>({\n'+','.join('X86_FEATURE_'+re.sub('[^A-Z0-9]','_',f.upper()) for f in known)+'\n});\n'
out+='\n} // namespace port\n'
out=re.sub(r'^(\s+(?:unsigned|int) \w+);$',r'\1{};',out,flags=re.M)  # LLVM leaves these unset: value-initialised
if re.search(r' \? .* : ',re.sub(r'//.*|"[^"]*"','',out)):raise SystemExit('gen-x86native.py: a conditional operator is left in the output')
out=header+out
(root/'src/include/port/x86native-data.h').write_text('\n'.join(line.rstrip() for line in out.splitlines())+'\n')
print(len(known),'CPUID feature values generated')
