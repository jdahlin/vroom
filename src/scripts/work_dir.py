"""work_dir(): the work/ directory of the harnesses that read fetched suites and references.

One function, shared because a git worktree has no work/ of its own: $VROOM_WORK, else work/ of this
checkout, else the main checkout's (found through `git rev-parse --git-common-dir`).
"""
import os, subprocess


def work_dir():
    if os.environ.get('VROOM_WORK'):
        return os.environ['VROOM_WORK']
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    if os.path.isdir(f'{root}/work'):
        return f'{root}/work'
    common = subprocess.run(['git', '-C', root, 'rev-parse', '--git-common-dir'], capture_output=True, text=True).stdout.strip()
    main = os.path.join(os.path.dirname(os.path.abspath(os.path.join(root, common))), 'work')
    if common and os.path.isdir(main):
        return main
    return f'{root}/work'
