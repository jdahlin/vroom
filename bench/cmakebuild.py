"""cmake_build: a build of src/ into another OUT (another revision, other flags); by hand it is
`cmake --preset vcc` and `cmake --build --preset vcc` in src/."""
import os, subprocess


def cmake_build(targets, out, jobs=None, src=None, unity=True, defs=(), keep_going=False, **kw):
    src = src or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src')
    out = os.path.abspath(out)
    tree = os.path.join(os.path.dirname(out), 'cmake', os.path.basename(out) + ('' if unity else '-parts'))
    cfg = ['cmake', '-S', src, '-B', tree, '-G', 'Ninja', '--log-level=WARNING', '-DCMAKE_C_COMPILER=clang',
           '-DCMAKE_CXX_COMPILER=clang++', '-DCMAKE_ASM_COMPILER=clang', f'-DVCC_OUT={out}',
           f'-DVCC_UNITY={"ON" if unity else "OFF"}'] + [f'-D{d}' for d in defs]
    rc = subprocess.run(cfg, **kw).returncode
    if rc:
        return rc
    cmd = ['cmake', '--build', tree, '--target', *targets] + (['-j', str(jobs)] if jobs else []) + (['--', '-k', '0'] if keep_going else [])
    return subprocess.run(cmd, **kw).returncode
