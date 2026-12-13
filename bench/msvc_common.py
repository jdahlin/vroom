"""What bench/msvc-*.py share: the include directories of the MSVC target (the MSVC and Windows SDK headers
exported to build/msvc-win/N, vcvars' INCLUDE order; libc++ and clang's headers beside them)."""
import os


def clang_include():
    return os.environ.get('MSVC_CLANG_INCLUDE', '/usr/lib/llvm-23/lib/clang/23/include')


def system_includes(root):
    win = f'{root}/build/msvc-win'
    numbered = sorted((d for d in os.listdir(win) if d.isdigit()), key=int) if os.path.isdir(win) else []
    return [f'{root}/build/msvc-libcxx/v1', clang_include()] + [f'{win}/{d}' for d in numbered]
