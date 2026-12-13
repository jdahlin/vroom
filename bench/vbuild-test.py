#!/usr/bin/env python3
"""vbuild-test.py: vbuild against ninja on a generated C++ project: after each
change both rebuild the same outputs, agree on success and build a program with
the same output.  Needs ninja, clang++ (the link, libc++), `cmake --build --preset vcc
vbuild`.  Not in CI yet.

  bench/vbuild-test.py [--bin-dir DIR]
"""
import argparse, os, shutil, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser()
ap.add_argument('--bin-dir', default=os.path.join(ROOT, 'build/linux/src'))
B = os.path.abspath(ap.parse_args().bin_dir)
VPP = B + '/vpp'
TOOLS = {'ninja': shutil.which('ninja'), 'vbuild': B + '/vbuild'}
CXX = shutil.which('clang++-23') or shutil.which('clang++')
N = 30
S = tempfile.mkdtemp(prefix='vbuild-test-')
# known differences
XFAIL = set()

def w(d,name,text):
    p=os.path.join(d,name); os.makedirs(os.path.dirname(p) or '.',exist_ok=True)
    open(p,'w').write(text)
def gen(d,flags='',extra=''):
    w(d,'inc/common.h','#pragma once\n#include <cstdio>\ntemplate<class T> T twice(T v){return v*2;}\nstruct Base{ int n=1; };\n')
    w(d,'inc/other.h','#pragma once\ninline int other(){return 7;}\n')
    nin=f'''cxx = {VPP}
flags = -std=c++17 -stdlib=libc++ -Iinc -Igen {flags}
rule cxx
  command = $cxx -x c++ $flags -MD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule link
  command = {CXX} -stdlib=libc++ $in -o $out
rule gen
  command = cp $in $out
build gen/gen.h: gen gen.in
'''
    w(d,'gen.in','#define GEN 5\n')
    objs=[]
    for i in range(N):
        body=f'#include "common.h"\n#include "other.h"\nint f{i}(){{ return twice({i})+other(); }}\n'
        if i==3: body='#include "gen.h"\n'+body+'int g(){return GEN;}\n'
        w(d,f'src/f{i}.cpp',body)
        order=' || gen/gen.h' if i==3 else ''
        nin+=f'build obj/f{i}.o: cxx src/f{i}.cpp{order}\n'; objs.append(f'obj/f{i}.o')
    main='#include "common.h"\n'+''.join(f'int f{i}();\n' for i in range(N))+'int g();\nint main(){int s=g();'+''.join(f's+=f{i}();' for i in range(N))+'std::printf("%d\\n",s);}\n'
    w(d,'src/main.cpp',main); nin+='build obj/main.o: cxx src/main.cpp\n'; objs.append('obj/main.o')
    nin+=f'build app: link {" ".join(objs)}\ndefault app\n'+extra
    w(d,'build.ninja',nin)
def snap(d):
    r={}
    for root,_,fs in os.walk(d):
        for f in fs:
            p=os.path.relpath(os.path.join(root,f),d)
            if p=='app' or p.endswith('.o') and p.startswith('obj') or p=='gen/gen.h': r[p]=os.stat(os.path.join(d,p)).st_mtime_ns
    return r
def build(tool,d,*args):
    before=snap(d); t=time.time()
    p=subprocess.run([TOOLS[tool],*args],cwd=d,capture_output=True,text=True,timeout=200)
    after=snap(d)
    changed=sorted(k for k in after if after[k]!=before.get(k))
    app=None
    if os.path.exists(d+'/app'):
        app=subprocess.run([d+'/app'],capture_output=True,text=True).stdout.strip()
    return dict(rc=p.returncode,changed=changed,app=app,out=p.stdout+p.stderr,t=time.time()-t)
def touch(d,f,text=None):
    time.sleep(0.02)
    p=os.path.join(d,f)
    if text is None: os.utime(p)
    else: w(d,f,text)
def sub(d,f,a,b):
    s=open(os.path.join(d,f)).read(); assert a in s; touch(d,f,s.replace(a,b))
fails=[]
def scenario(name,steps,prefix=False,**genkw):
    dirs={t:tempfile.mkdtemp(prefix=f'qa-{t}-',dir=S) for t in TOOLS}
    for t,d in dirs.items(): gen(d,**genkw)
    for label,act,args in steps:
        res={}
        for t,d in dirs.items():
            if act: act(d)
            own=['--shared-prefix'] if prefix and t=='vbuild' else []
            res[t]=build(t,d,*own,*args)
        a,b=res['ninja'],res['vbuild']
        same=all((a[k]!=0)==(b[k]!=0) if k=='rc' else a[k]==b[k] for k in ('rc','changed','app'))
        tag=' [prefix]' if os.path.exists(dirs['vbuild']) and any(x.startswith('.vbuild-prefix') for x in os.listdir(dirs['vbuild'])) else ''
        retried=[l for l in b['out'].splitlines() if 'shared prefix' in l]
        key = f'{name}/{label}'
        verdict = 'ok' if same else 'XFAIL' if key in XFAIL else 'FAIL'
        if same and key in XFAIL:
            verdict = 'XPASS'
        print(f"{verdict:5} {key}: ninja rc={a['rc']} built={len(a['changed'])} app={a['app']} | vbuild rc={b['rc']} built={len(b['changed'])} app={b['app']}")
        if verdict in ('FAIL', 'XPASS'):
            fails.append(key)
            print('      only ninja:', sorted(set(a['changed']) - set(b['changed']))[:5], 'only vbuild:', sorted(set(b['changed']) - set(a['changed']))[:5])
            print('      ' + '\n      '.join(b['out'].splitlines()[-6:]))
def clean_objs(d):
    for f in os.listdir(d+'/obj'):
        if f.endswith('.o'): os.remove(d+'/obj/'+f)

scenario('basic',[('clean',None,[]),('no-op',None,[]),
  ('one source',lambda d:touch(d,'src/f1.cpp'),[]),
  ('shared header, prefix',lambda d:sub(d,'inc/other.h','return 7','return 8'),[]),
  ('no-op after',None,[]),
  ('header again',lambda d:sub(d,'inc/other.h','return 8','return 9'),[]),
  ('template header',lambda d:sub(d,'inc/common.h','v*2','v*3'),[]),
  ('all objects removed',clean_objs,[]),
  ('generated input',lambda d:touch(d,'gen.in','#define GEN 6\n'),[]),
  ('flags changed',lambda d:sub(d,'build.ninja','-Iinc','-DX=1 -Iinc'),[])],prefix=True)
scenario('errors',[('clean',None,[]),
  ('syntax error',lambda d:touch(d,'src/f2.cpp','int f2( { return 0; }\n'),[]),
  ('keep going',lambda d:(touch(d,'src/f5.cpp','int f5(){ return nope; }\n'),sub(d,'inc/other.h','return 7','return 8')),['-k','0']),
  ('fixed',lambda d:(touch(d,'src/f2.cpp','int f2(){return 2;}\n'),touch(d,'src/f5.cpp','int f5(){return 5;}\n')),[])])
scenario('header-changes',[('clean',None,[]),
  ('prime prefix',lambda d:touch(d,'inc/common.h'),[]),
  ('new static table in header',lambda d:sub(d,'inc/other.h','inline int other(){return 7;}','static int table[]={7}; inline int other(){return table[0];}'),[]),
  ('header broken',lambda d:sub(d,'inc/other.h','table[0];','table[0]'),[]),
  ('header fixed',lambda d:sub(d,'inc/other.h','table[0]','table[0];'),[]),
  ('header deleted',lambda d:(os.remove(d+'/inc/other.h'),[sub(d,f'src/f{i}.cpp','#include "other.h"\n','inline int other(){return 1;}\n') for i in range(N)]),[]),
  ('objects removed after',clean_objs,[])],prefix=True)
scenario('missing-include',[('clean',None,[]),
  ('drop include',lambda d:(sub(d,'src/f7.cpp','#include "other.h"\n',''),clean_objs(d)),['-k','0'])])
scenario('debug-flags',[('clean',None,[]),('rebuild',clean_objs,[])],flags='-g')
scenario('warnings',[('clean',None,[]),('rebuild',clean_objs,[])],flags='-Wall')
scenario('modes',[('dry run',None,['-n']),('clean',None,[]),('-t clean',None,['-t','clean']),('after clean',None,[]),('target',lambda d:touch(d,'src/f1.cpp'),['obj/f1.o']),('bad target',None,['nosuch'])])

def macro_before_include(d):
    sub(d,'inc/other.h','inline int other(){return 7;}','#ifndef MODE\n#define MODE 0\n#endif\ntemplate<int M=MODE> int other(){return 7+M;}')
    for i in range(N): sub(d,f'src/f{i}.cpp','other()','other<>()')
    sub(d,'src/f7.cpp','#include "common.h"\n#include "other.h"\n','#define MODE 1000\n#include "common.h"\n#include "other.h"\n')


def one_header(d):
    # a header only one file includes: editing it rebuilds that file alone
    w(d, 'inc/mine.h', '#pragma once\n')
    sub(d, 'src/f1.cpp', '#include "other.h"\n', '#include "other.h"\n#include "mine.h"\n')


scenario('macro', [('clean', None, []),
                   ('defined before an include',
                    lambda d: (macro_before_include(d), clean_objs(d)), [])], prefix=True)
scenario('narrow', [('clean', None, []), ('add an include', one_header, []),
                    ('prime', clean_objs, []),
                    ('edit it', lambda d: touch(d, 'inc/mine.h'), []),
                    ('no-op', None, [])], prefix=True)
def missing(kind):
    def change(d):
        text = {
            'class': ('struct Widget{int v=1;};', 'Widget w; (void)w;'),
            'macro': ('#define LIMIT 4', 'int w=LIMIT; (void)w;'),
            'function': ('inline int helper(){return 1;}', 'helper();'),
            'alias': ('using Count = int;', 'Count c=0; (void)c;'),
        }[kind]
        sub(d, 'inc/other.h', 'inline int other()', text[0] + '\ninline int other()')
        for i in range(N):
            sub(d, f'src/f{i}.cpp', 'int f' + str(i) + '(){ ', 'int f' + str(i) + '(){ other(); ')
        sub(d, 'src/f7.cpp', '#include "other.h"\n', '')
        sub(d, 'src/f7.cpp', 'other(); ', text[1] + ' ')
        clean_objs(d)
    return change


for kind in ('class', 'macro', 'function', 'alias'):
    scenario(f'missing-{kind}', [('clean', None, []),
                                 ('prime', clean_objs, []),
                                 ('drop include', missing(kind), ['-k', '0'])], prefix=True)


def forward(d):
    sub(d, 'inc/common.h', 'struct Base', 'struct Widget;\nstruct Base')
    sub(d, 'inc/other.h', 'inline int other()', 'struct Widget{int v=1;};\ninline int other()')
    sub(d, 'src/f7.cpp', '#include "other.h"\n', 'inline int other(){return 7;}\n')
    sub(d, 'src/f7.cpp', 'int f7(){ ', 'int f7(){ Widget w; (void)w; ')
    clean_objs(d)


scenario('forward-declared', [('clean', None, []), ('prime', clean_objs, []),
                              ('drop include', forward, ['-k', '0'])], prefix=True)
def macro_reaching(define, header_text):
    def change(d):
        sub(d, 'inc/other.h', 'inline int other()', header_text + '\ninline int other()')
        sub(d, 'src/f7.cpp', '#include "common.h"\n', define + '\n#include "common.h"\n')
        clean_objs(d)
    return change


# a function-like macro reaches a header that calls the name, an object-like
# one a header that names it at all
for name, define, text in (
        ('function-like', '#define PICK(x) ((x) + 1000)', '#ifndef PICK\n#define PICK(x) (x)\n#endif\ntemplate<int N = PICK(0)> int more(){return N;}'),
        ('object-like', '#define STEP 1000', 'template<int N = 0> int more(){ int STEP0 = 0; return N + STEP0; }\n#ifndef STEP\n#define STEP 0\n#endif')):
    def call(d, define=define, text=text):
        macro_reaching(define, text)(d)
        for i in range(N):
            sub(d, f'src/f{i}.cpp', 'return twice', 'return more<>() + twice')
    scenario('macro-' + name, [('clean', None, []), ('prime', clean_objs, []),
                               ('define first', call, [])], prefix=True)
def header_macro(shared_text, use):
    """A header only f7 includes leaves SCALE defined before other.h."""
    def change(d):
        w(d, 'inc/mine.h', '#pragma once\n#define SCALE(x) ((x) * 100)\n')
        sub(d, 'inc/other.h', 'inline int other()', shared_text + '\ninline int other()')
        for i in range(N):
            sub(d, f'src/f{i}.cpp', 'return twice', f'return {use} + twice')
        sub(d, 'src/f7.cpp', '#include "common.h"\n', '#include "mine.h"\n#include "common.h"\n')
        clean_objs(d)
    return change


for name, text, use in (
        ('tested', '#ifdef SCALE\n#define MORE 1000\n#else\n#define MORE 0\n#endif', 'MORE'),
        ('expanded', 'inline int SCALE(int x){return x;}\ninline int scaled(){return SCALE(1);}', 'scaled()'),
        ('in-a-body', '#define LATER(x) SCALE(x)', '0')):
    scenario('header-macro-' + name, [('clean', None, []), ('prime', clean_objs, []),
                                      ('defined by a header', header_macro(text, use), ['-k', '0'])], prefix=True)
def system_macro(d):
    # a macro of a header's own that a system header reacts to
    w(d, 'inc/mine.h', '#pragma once\n#define NDEBUG 1\n')
    sub(d, 'src/f7.cpp', '#include "common.h"\n', '#include "mine.h"\n#include <cassert>\n#include "common.h"\n')
    sub(d, 'src/f7.cpp', 'return twice', 'assert(false); return twice')
    clean_objs(d)


scenario('header-macro-system', [('clean', None, []), ('prime', clean_objs, []),
                                 ('defined by a header', system_macro, ['-k', '0'])], prefix=True)

def own_compiler():
    # vbuild never runs another compiler: with a driver that does not exist in
    # every compile and link command, the build still works
    d = tempfile.mkdtemp(prefix='qa-own-', dir=S)
    gen(d)
    s = open(d + '/build.ninja').read()
    s = s.replace(VPP, '/nonexistent/clang++').replace(CXX, '/nonexistent/clang++')
    w(d, 'build.ninja', s)
    r = build('vbuild', d)
    again = build('vbuild', d)
    ok = r['rc'] == 0 and r['app'] and again['rc'] == 0 and not again['changed']
    print(f"{'ok' if ok else 'FAIL':5} own-compiler: rc={r['rc']} app={r['app']}")
    if not ok:
        fails.append('own-compiler')
        print('      ' + '\n      '.join(r['out'].splitlines()[-6:]))


own_compiler()


def command_forms():
    # response files, two `cd`s, -fsyntax-only, and a user library that
    # shadows none but must be found before the system's and be a dependency
    d = tempfile.mkdtemp(prefix='qa-forms-', dir=S)
    w(d, 'a/b/x.cpp', '#ifndef VALUE\n#define VALUE 1\n#endif\nint value(){return VALUE;}\n')
    w(d, 'a/b/flags.rsp', '-DVALUE=7 "-DUNUSED=a$b"\n')
    w(d, 'main.cpp', '#include <cstdio>\nint value(); int lib(); int main(){std::printf("%d %d\\n",value(),lib());}\n')
    w(d, 'lib.cpp', 'int lib(){return 3;}\n')
    w(d, 'build.ninja', f'''rule x
  command = cd a && cd b && {CXX} -stdlib=libc++ @flags.rsp -c x.cpp -o ../../x.o
rule check
  command = /nonexistent/clang++ -stdlib=libc++ -fsyntax-only $in
rule cxx
  command = {CXX} -stdlib=libc++ -c $in -o $out
rule ar
  command = ar rcs $out $in
rule link
  command = {CXX} -stdlib=libc++ main.o x.o -o $out -Llib -lm -Wl,--dependency-file=$out.d
  depfile = $out.d
  deps = gcc
build x.o: x a/b/x.cpp
build main.o: cxx main.cpp
build checked: check main.cpp
build lib.o: cxx lib.cpp
build lib/libm.a: ar lib.o
build app: link main.o x.o || lib/libm.a
default app checked
''')
    os.makedirs(d + '/lib')
    first = build('vbuild', d)
    touch(d, 'lib.cpp', 'int lib(){return 4;}\n')
    second = build('vbuild', d)
    ok = first['rc'] == 0 and first['app'] == '7 3' and second['rc'] == 0 and second['app'] == '7 4'
    print(f"{'ok' if ok else 'FAIL':5} command-forms: {first['app']} then {second['app']}")
    if not ok:
        fails.append('command-forms')
        print('      ' + '\n      '.join((first['out'] + second['out']).splitlines()[-8:]))


command_forms()


def refusals():
    # a mode only a response file names; a response file naming itself; a
    # depfile that cannot be written
    d = tempfile.mkdtemp(prefix='qa-refuse-', dir=S)
    w(d, 'x.cpp', 'int main(){}\n')
    w(d, 'mode.rsp', '-c x.cpp -o x.o\n')
    w(d, 'loop.rsp', '@loop.rsp\n')
    w(d, 'y.S', '#ifndef __ASSEMBLER__\n#error compiled as C++\n#endif\n.text\n')
    w(d, 'asm.rsp', '-c y.S -o y.o\n')
    w(d, 'build.ninja', '''rule mode
  command = /nonexistent/clang++ -stdlib=libc++ @mode.rsp
rule loop
  command = /nonexistent/clang++ -stdlib=libc++ x.o -o $out @loop.rsp
rule asm
  command = /nonexistent/clang++ @asm.rsp
rule gone
  command = cd missing/.. && /nonexistent/clang++ -stdlib=libc++ -c x.cpp -o $out
rule dep
  command = /nonexistent/clang++ -stdlib=libc++ x.o -o $out -Wl,--dependency-file=$out.d
rule nodep
  command = /nonexistent/clang++ -stdlib=libc++ x.o -o $out -Wl,--dependency-file=missing/x.d
build x.o: mode x.cpp
build looped: loop x.o
build nodep: nodep x.o
build y.o: asm y.S
build gone.o: gone x.cpp
build linked: dep x.o
''')
    mode = build('vbuild', d, 'x.o')
    loop = build('vbuild', d, 'looped')
    nodep = build('vbuild', d, 'nodep')
    # the link that the two failing ones differ from in one thing
    linked = build('vbuild', d, 'linked')
    asm = build('vbuild', d, 'y.o')
    gone = build('vbuild', d, 'gone.o')
    ok = (mode['rc'] == 0 and linked['rc'] == 0 and asm['rc'] == 0
          and gone['rc'] != 0 and not os.path.exists(d + '/gone.o')
          and loop['rc'] != 0 and 'response file' in loop['out']
          and nodep['rc'] != 0 and 'cannot write missing/x.d' in nodep['out'])
    print(f"{'ok' if ok else 'FAIL':5} refusals: mode rc={mode['rc']} loop rc={loop['rc']} depfile rc={nodep['rc']} control rc={linked['rc']} asm rc={asm['rc']} cd rc={gone['rc']}")
    if not ok:
        fails.append('refusals')
        print('      ' + '\n      '.join((mode['out'] + loop['out'] + nodep['out'] + linked['out'] + asm['out']).splitlines()[-8:]))


refusals()
shutil.rmtree(S, ignore_errors=True)
print(f'vbuild-test: {len(fails)} failed')
sys.exit(1 if fails else 0)
