"""work_dir(): the work/ directory of the harnesses that read fetched suites and references.

One function, shared because a git worktree has no work/ of its own: work/ of this
checkout, else the main checkout's (found through `git rev-parse --git-common-dir`).
"""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def work_dir():
    root = ROOT
    if os.path.isdir(f'{root}/work'):
        return f'{root}/work'
    common = subprocess.run(['git', '-C', root, 'rev-parse', '--git-common-dir'], capture_output=True, text=True).stdout.strip()
    main = os.path.join(os.path.dirname(os.path.abspath(os.path.join(root, common))), 'work')
    if common and os.path.isdir(main):
        return main
    return f'{root}/work'


def build_dir():
    """where the tools of this checkout are built"""
    return os.path.join(ROOT, 'build', 'linux/src' if sys.platform == 'linux' else 'src')


def llvm_bin():
    """the directory of clang and LLVM's tools: Debian's LLVM 23, Homebrew's, else /usr/bin"""
    for directory in ('/usr/lib/llvm-23/bin', '/opt/homebrew/opt/llvm/bin'):
        if os.path.exists(f'{directory}/clang'):
            return directory
    return '/usr/bin'
