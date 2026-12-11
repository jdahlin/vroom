#!/usr/bin/env python3
"""host-portability.py: what keeps vcc's own sources buildable by MSVC
(doc/PLAN-msvc-host.md), as text rules over src/ (the AST rules are the
custom-win-* checks of .clang-tidy).  Host-specific code lives in
src/include/host-posix and host-windows, port/ and platform/; everything
else is written against the neutral names.

  bench/host-portability.py            findings per rule
  bench/host-portability.py --check    fail on a rule marked ENFORCED
  bench/host-portability.py -v         every finding

A rule is ENFORCED once its count is zero; fixing the last finding of a
pending rule turns it on in the same commit.
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKIP_DIRS = ('src/include/frontend/c/keywords.h', 'src/frontend/c/token.cpp', 'src/frontend/c/declaration-specifiers.cpp', 'src/test/', 'src/headers/', 'src/runtime/', 'src/tools/', 'src/include/host-posix/', 'src/include/host-windows/')
HOSTISH = ('src/port/', 'src/include/port/', 'src/platform/', 'src/arch/')  # may name the host
POSIX_HEADERS = ('unistd|pthread|dlfcn|poll|spawn|signal|fcntl|dirent|sched|termios|fnmatch|glob|libgen|strings|syslog|netdb|'
                 'sys/(?:mman|stat|types|wait|socket|un|uio|resource|time|file|epoll|event|signalfd|syscall|sysctl|auxv|ioctl|select|param)|netinet/[a-z_]+|arpa/[a-z_]+|'
                 'linux/[a-z_/]+|elf|execinfo|ucontext|semaphore|pwd|grp|utime|mach/[a-z_]+|pthread/[a-z]+')
CODE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', re.S)

# name, regex on code (comments and literals blanked), applies outside HOSTISH too?, ENFORCED, why
RULES = [
 ('gnu-attribute', r'__attribute__\s*\(\(', True, 'use the V* macros of common/attributes.h or [[...]]'),
 ('declspec-or-ms-keyword', r'__declspec|__forceinline|__cdecl|__stdcall|\b_MSC_VER\b', False, 'the host headers own MSVC spellings'),
 ('int128', r'__(?:u?int128(?:_t)?)\b|\b__uint128_t\b', True, 'common::Int128 / UInt128 (common/int128.h)'),
 ('typeof', r'\b__typeof__\b|\b__typeof\b|\btypeof\s*\(', True, 'decltype'),
 ('thread-keyword', r'\b__thread\b|\b_Thread_local\b', True, 'thread_local'),
 ('inline-asm', r'\b__asm__\b|\basm\s+volatile\b|\b__asm\b', False, 'an intrinsic or a wrapper in port/cpu.h'),
 ('case-range', r'\bcase\s+[^:;]*\.\.\.\s*[^:;]*:', True, 'a comparison or one label per value'),
 ('array-designator', r'(?m)^\s*\[[^\]\n]+\]\s*=(?!=)', True, 'common::indexed_table'),
 ('elvis', r'\?\s*:', True, 'common::nonzero_or'),
 ('extension-keyword', r'\b__extension__\b|\b__auto_type\b|\b__label__\b', True, 'plain C++'),
 ('pragma-gnu', r'#\s*pragma\s+(?:GCC|clang)\b', False, 'Windows has no such pragma; remove it or put it in a host header'),
 ('posix-header', r'#\s*include\s*<(?:' + POSIX_HEADERS + r')\.h>', False, 'behind port:: (host-posix / host-windows)'),
 ('host-macro', r'defined\s*\(\s*__(?:linux__|APPLE__|x86_64__|aarch64__|GNUC__|clang__|ELF__|MACH__|unix__|FreeBSD__)\s*\)|#\s*if(?:def|ndef)?\s+!?\s*__(?:linux__|APPLE__|x86_64__|aarch64__|GNUC__|clang__)\b', False, 'a host header decides; code asks port:: for the answer'),
 ('long-size', r'\bsizeof\s*\(\s*(?:unsigned\s+)?long\s*\)|\b(?:unsigned\s+)?long\s+(?:int\s+)?\w+\s*[;=,)]', False, 'long is 32 bits on Windows: int32_t, int64_t, intptr_t, size_t'),
 ('printf-long', r'%[-+ #0-9.]*l[dux]\b', False, 'PRId64/PRIu64 or %zu: long is 32 bits on Windows'),
 ('hardcoded-path', r'"/(?:dev/null|tmp|proc|sys|usr|etc|bin|lib|var)[/"]', False, 'a temp-directory, null-device or search-path function of port::'),
 ('path-separator', r"'/'\s*(?:\)|;|,)", False, 'port::path separators accept both'),
 ('getenv-home', r'getenv\("(?:HOME|USER|SHELL|TMPDIR)"\)', False, 'port:: (home directory, temp directory)'),
 ('alloca', r'\balloca\s*\(', False, 'VALLOCA'),
 ('flexible-array', r'\w\s*\[\s*\]\s*;', False, 'a pointer into the same allocation'),
 ('restrict-gnu', r'\b__restrict__?\b', True, 'drop it, or a macro in common/attributes.h'),
 ('builtin-expect-etc', r'\b__builtin_(?:expect|unreachable|assume|prefetch|trap|clz|ctz|popcount|bswap|constant_p|choose_expr|types_compatible_p)\w*', False, '<bit>, std::unreachable, port/cpu.h'),
 ('vla-sizeof-flex', r'\bchar\s+\w+\s*\[\s*(?!\d)[A-Za-z_(][^\]]*[a-z_>)\]]\s*\+\s*\d+\s*\]\s*;', False, 'a variable-length array: VALLOCA'),
 ('posix-name-without-port', r'\b(?:fork|vfork|execv[pe]?|execl[p]?|waitpid|pipe2?|dup2?|posix_spawnp?|epoll_\w+|kqueue|kevent|signalfd|pthread_sigmask|sigaction|mprotect|madvise|mincore|sysconf|sched_getaffinity|dlopen|dlsym|flock|fnmatch|readlink|symlink|fsync|fdatasync|isatty|getpid|writev|readv)\s*\(', False, 'behind port:: (processes, signals and sockets are H2b)'),
]
ENFORCED = {'gnu-attribute', 'case-range', 'elvis', 'extension-keyword'}


def blank(m):
    return re.sub(r'[^\n]', '\x01', m.group(0)) if m.group(0)[0] in '/\'"' else m.group(0)


def files():
    for base, dirs, names in os.walk(os.path.join(ROOT, 'src')):
        for n in names:
            if n.endswith(('.cpp', '.h', '.inc')):
                rel = os.path.relpath(os.path.join(base, n), ROOT)
                if not rel.startswith(SKIP_DIRS):
                    yield rel


def main():
    verbose = '-v' in sys.argv
    found = {r[0]: [] for r in RULES}
    for rel in files():
        text = open(os.path.join(ROOT, rel), errors='replace').read()
        # the #include and #if lines are code; comments and literals are not
        code = CODE.sub(blank, text) if True else text
        if 'posix-header' in found:
            includes = text
        hostish = rel.startswith(HOSTISH)
        for name, rx, everywhere, why in RULES:
            if hostish and not everywhere:
                continue
            src = includes if name in ('posix-header',) else code
            if name == 'hardcoded-path':
                src = text
            for m in re.finditer(rx, src):
                line = src.count('\n', 0, m.start()) + 1
                found[name].append((rel, line, m.group(0).strip()[:50]))
    failed = False
    for name, rx, everywhere, why in RULES:
        hits = found[name]
        mark = 'ENFORCED' if name in ENFORCED else 'pending'
        print(f'{len(hits):5}  {name:26} {mark:9} {why}')
        if verbose:
            for h in hits:
                print('        %s:%d  %s' % h)
        if hits and name in ENFORCED:
            failed = True
            for h in hits[:20]:
                print('        %s:%d  %s' % h)
    if '--check' in sys.argv and failed:
        sys.exit(1)


main()
