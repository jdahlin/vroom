"""Windows x64 (MinGW-w64) as a target, for the harnesses that build or run Windows programs
(doc/PLAN-win64.md): the llvm-mingw sysroot, and Wine with a prefix of its own.

  MINGW_SYSROOT  $VCC_MINGW_SYSROOT, else the newest work/llvm-mingw/llvm-mingw-*-ucrt-*-x86_64
                 (bench/fetch-testsuites.sh llvm-mingw); only its sysroot and lib/clang/N/lib/windows are used
  WINE           $WINE, else wine on PATH; WINESERVER beside it
"""
import glob, os, shutil, subprocess
from work_dir import work_dir

WORK = work_dir()

def _mingw_sysroot():
    if os.environ.get('VCC_MINGW_SYSROOT'):
        return os.environ['VCC_MINGW_SYSROOT']
    c = sorted(glob.glob(f'{WORK}/llvm-mingw/llvm-mingw-*-ucrt-*-x86_64'))
    return c[-1] if c else f'{WORK}/llvm-mingw/llvm-mingw-ucrt-x86_64'


MINGW_SYSROOT = _mingw_sysroot()
WINE = os.environ.get('WINE') or shutil.which('wine') or '/usr/bin/wine'
WINESERVER = os.environ.get('WINESERVER') or os.path.join(os.path.dirname(WINE), 'wineserver')


def mingw_resource_dir():
    """llvm-mingw's clang resource directory (lib/clang/N): its lib/windows has
    the compiler-rt builtins for the target, which the host clang lacks"""
    c = sorted(glob.glob(f'{MINGW_SYSROOT}/lib/clang/*'))
    return c[-1] if c else None


def mingw_missing():
    """why the MinGW chain cannot run here, or None"""
    if not os.path.isdir(f'{MINGW_SYSROOT}/x86_64-w64-mingw32/lib'):
        return f'no MinGW sysroot at {MINGW_SYSROOT} (bench/fetch-testsuites.sh llvm-mingw, or VCC_MINGW_SYSROOT)'
    if not mingw_resource_dir():
        return f'no lib/clang/N in {MINGW_SYSROOT}'
    if not os.path.exists(WINE):
        return 'no wine (set WINE)'
    return None


def wine_env(prefix):
    """the environment for running Windows programs under Wine with the prefix
    PREFIX: no debug channels, no display, no Mono/Gecko installers, no
    menu entries"""
    e = dict(os.environ, WINEPREFIX=prefix, WINEDEBUG='-all',
             WINEDLLOVERRIDES='winemenubuilder.exe,mscoree,mshtml=d')
    e.pop('DISPLAY', None); e.pop('WAYLAND_DISPLAY', None)
    return e


def wine_start(prefix, persist=60):
    """Create the Wine prefix PREFIX once (a few seconds the first time) and
    start a wineserver for it that stays PERSIST seconds after its last
    client, so that thousands of short programs do not each start one.
    Call before forking workers: creating the prefix is not concurrent-safe."""
    env = wine_env(prefix)
    if not os.path.exists(f'{prefix}/system.reg'):
        os.makedirs(prefix, exist_ok=True)
        subprocess.run([WINE, 'wineboot', '-i'], env=env, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300)
        subprocess.run([WINESERVER, '-w'], env=env, timeout=120)
    # a no-op when a server already runs for this prefix
    subprocess.run([WINESERVER, f'-p{persist}'], env=env, stdin=subprocess.DEVNULL,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    # the first program of a new server starts Wine's services (services.exe,
    # winedevice, explorer), which inherit its stdout and stderr and live as long
    # as the server: a caller capturing them would wait for that (60 s).  Start
    # them here with no pipes to hold.
    subprocess.run([WINE, 'cmd', '/c', 'exit'], env=env, stdin=subprocess.DEVNULL,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300)
    return env
