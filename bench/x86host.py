"""What the clang-versus-vcc harnesses (vcc-abi.py, vcc-bitint.py, vcc-bitint-abi.py) need to build
and run one native x86-64 Linux program with clang: the flags, the test runtime's assert.c, the
link and the run.  The C suites themselves are `vtest suite` (src/bin/vtest); nothing here is a suite."""
import importlib.util, os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
LINUX = sys.platform == 'linux'
BUILD = os.environ.get('VCC_BUILD') or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'linux/src' if LINUX else 'src')

_spec = importlib.util.spec_from_file_location('ctests', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ctests_lib.py'))
ct = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ct)

CL = ct.CL
OUT = f'{BUILD}/x86tests'
TGT = '--target=x86_64-linux-gnu'
BASE = [TGT, '-nostdinc', '-I', f'{ct.RT}/include', '-isystem', ct.RES, '-fno-PIE', '-O2']
BASE += os.environ.get('VCC_CFLAGS', '').split()
LINK = [CL, TGT, '-no-pie']
RTO = f'{OUT}/rt.o'


def rt_obj():
    """rt/assert.c (__rt_assert), built by clang once per change"""
    src = f'{ct.RT}/assert.c'
    if not os.path.exists(RTO) or os.path.getmtime(RTO) < os.path.getmtime(src):
        os.makedirs(OUT, exist_ok=True)
        subprocess.run([CL, TGT, '-O2', '-c', src, '-o', RTO + '.tmp'], check=True)
        os.replace(RTO + '.tmp', RTO)


def link(objs, exe, pie=False):
    rc, _, err = ct.sh((LINK[:-1] + ['-pie'] if pie else LINK) + objs + [RTO, '-lm', '-o', exe], timeout=60)
    return rc, err.decode(errors='replace')


def run(exe, diagnostics=False):
    rc, out, err = ct.sh([exe], timeout=20, stdin=subprocess.DEVNULL)
    if not diagnostics and isinstance(rc, int) and rc < 0:
        rc = 128 - rc	# a signal as the shell reports it (abort: 134)
    result = (rc, out.decode('latin-1'))
    return (*result, err) if diagnostics else result
