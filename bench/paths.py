"""Where things are in a checkout (macOS or Linux), for the harnesses that read them.

  BUILD  where `cmake --build --preset vcc` puts vcc: build/linux/src on Linux, build/src on macOS; $VCC_BUILD
  WORK   work/ of this checkout, else the main checkout's (a git worktree has none); $VROOM_WORK
  SPEC   WORK/spec ($VCC_SPEC): the C++ draft and the Itanium ABI (bench/fetch-testsuites.sh spec)
  KTREE  the configured kernel build tree whose .cmd files the parity and sema harnesses read
         (work/build-linux on Linux, work/build-o0 on macOS; $VCC_KTREE); PPREF, ASREF: clang's reference
         outputs for it (work/ppref, work/asref, -linux suffix on Linux; $VCC_PPREF, $VAS_REF)
"""
import os, platform, subprocess

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINUX = platform.system() == 'Linux'
BUILD = os.environ.get('VCC_BUILD', f'{R}/build/linux/src' if LINUX else f'{R}/build/src')


def _work_dir():
    if os.path.isdir(f'{R}/work'):
        return f'{R}/work'
    common = subprocess.run(['git', '-C', R, 'rev-parse', '--git-common-dir'], capture_output=True, text=True).stdout.strip()
    main = os.path.join(os.path.dirname(os.path.abspath(os.path.join(R, common))), 'work')
    return main if common and os.path.isdir(main) else f'{R}/work'


WORK = os.environ.get('VROOM_WORK') or _work_dir()
SPEC = os.environ.get('VCC_SPEC') or f'{WORK}/spec'
KTREE = os.environ.get('VCC_KTREE', f'{WORK}/build-linux' if LINUX else f'{WORK}/build-o0')
PPREF = os.environ.get('VCC_PPREF', f'{WORK}/ppref' + ('-linux' if LINUX else ''))
ASREF = os.environ.get('VAS_REF', f'{WORK}/asref' + ('-linux' if LINUX else ''))
