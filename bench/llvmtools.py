"""The reference LLVM tools (clang, llvm-objcopy, ld.lld, ...) of the harnesses that run them.

  llvm(TOOL)  path of TOOL in $LLVM/bin, else Homebrew's llvm on macOS, else the clang on PATH
              (the Linux container sets LLVM=/usr/lib/llvm-NN), else the newest /usr/lib/llvm-*/bin
"""
import glob, os, re, shutil


def _llvm_bin():
    if os.environ.get('LLVM'):
        return os.environ['LLVM'] + '/bin'
    if os.path.isdir('/opt/homebrew/opt/llvm/bin'):
        return '/opt/homebrew/opt/llvm/bin'
    clang = shutil.which('clang')
    if clang:
        return os.path.dirname(os.path.realpath(clang))
    found = sorted(glob.glob('/usr/lib/llvm-*/bin/clang'), key=lambda p: int(re.sub(r'\D', '', p.split('/')[3]) or 0))
    return os.path.dirname(found[-1]) if found else '/usr/bin'


LLVM_BIN = _llvm_bin()


def llvm(tool):
    p = f'{LLVM_BIN}/{tool}'
    return p if os.path.exists(p) else (shutil.which(tool) or p)
