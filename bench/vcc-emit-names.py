#!/usr/bin/env python3
"""Check interned literal comparisons and x86 inline-asm register decoding."""
import argparse
import platform
from pathlib import Path
import subprocess
import tempfile

from hostenv import BUILD, R, llvm

SOURCE = r'''
#include <assert.h>
#include <stdio.h>
#include "arch/x64/codegen/asm.cpp"

common::Vident *common::intern_ents;
static common::Vident names[2];
static void setname(const char *s)
{
    size_t n = strlen(s);
    names[1] = (common::Vident){.s=s, .len=(uint32_t)n};
    memcpy(&names[1].w0, s, n < 8 ? n : 8);
    if (n > 8) memcpy(&names[1].w1, s + 8, n - 8);
}
int main(void)
{
    static const struct { const char *name; int reg; } legacy[] = {
        {"rax",Rax},{"eax",Rax},{"ax",Rax},{"al",Rax},{"ah",Rax},
        {"rcx",Rcx},{"ecx",Rcx},{"cx",Rcx},{"cl",Rcx},{"ch",Rcx},
        {"rdx",Rdx},{"edx",Rdx},{"dx",Rdx},{"dl",Rdx},{"dh",Rdx},
        {"rbx",Rbx},{"ebx",Rbx},{"bx",Rbx},{"bl",Rbx},{"bh",Rbx},
        {"rsp",Rsp},{"esp",Rsp},{"sp",Rsp},{"spl",Rsp},
        {"rbp",Rbp},{"ebp",Rbp},{"bp",Rbp},{"bpl",Rbp},
        {"rsi",Rsi},{"esi",Rsi},{"si",Rsi},{"sil",Rsi},
        {"rdi",Rdi},{"edi",Rdi},{"di",Rdi},{"dil",Rdi},
    };
    char spelling[32];
    for (unsigned i = 0; i < sizeof legacy / sizeof *legacy; i++) {
        assert(x64_asm_register_find(legacy[i].name) == legacy[i].reg);
        snprintf(spelling, sizeof spelling, "%%%s", legacy[i].name);
        assert(x64_asm_register_find(spelling) == legacy[i].reg);
    }
    for (int i = 8; i <= 15; i++) {
        const char *suffixes[] = {"", "d", "w", "b"};
        for (unsigned j = 0; j < 4; j++) {
            snprintf(spelling, sizeof spelling, "r%d%s", i, suffixes[j]);
            assert(x64_asm_register_find(spelling) == i);
        }
    }
    for (int i = 0; i <= 15; i++) {
        snprintf(spelling, sizeof spelling, "%%xmm%d", i);
        assert(x64_asm_register_find(spelling) == Xmm0 + i);
    }
    const char *invalid[] = {"", "a", "r", "e", "x", "rip", "r7", "r16", "xmm16", "raxz", "dp", "bil"};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; i++)
        assert(x64_asm_register_find(invalid[i]) == -1);
    /* Preserve existing atoi-based acceptance of suffixes on numbered names. */
    assert(x64_asm_register_find("r8junk") == R8 && x64_asm_register_find("xmm") == Xmm0);

    common::intern_ents = names;
    assert(!CODEGEN_IDENTIFIER_IS(0, "main"));
    setname("main"); assert(CODEGEN_IDENTIFIER_IS(1, "main") && !CODEGEN_IDENTIFIER_IS(1, "mains"));
    setname("setjmp"); assert(CODEGEN_IDENTIFIER_IS(1, "setjmp") && !CODEGEN_IDENTIFIER_IS(1, "longjmp"));
    setname("12345678"); assert(CODEGEN_IDENTIFIER_IS(1, "12345678") && !CODEGEN_IDENTIFIER_IS(1, "12345679"));
    setname("123456789"); assert(CODEGEN_IDENTIFIER_IS(1, "123456789") && !CODEGEN_IDENTIFIER_IS(1, "123456780"));
    setname("123456789abcdefg"); assert(CODEGEN_IDENTIFIER_IS(1, "123456789abcdefg") && !CODEGEN_IDENTIFIER_IS(1, "123456789abcdefh"));
    assert(!CODEGEN_IDENTIFIER_IS(1, "123456789abcdefgh"));
    puts("emitter identifier and x86 register-name contracts pass");
    return 0;
}
'''

BUILTINS = r'''
#include <assert.h>
#include "frontend/c/builtins-registry.cpp"
int (*pp::builtin_known)(const char *);
bool cc::library_builtin_is_known(const char *name) { (void)name; return false; }
using namespace cc;
int main(void) {
 unsigned count = 0;
 for (int i = 0; builtin_name_get(i); i++) {
  const char *s = builtin_name_get(i);
  int want = !strcmp(s,"__builtin_memcpy") ? CcLibraryKindMemcpy :
             !strcmp(s,"__builtin_memmove") ? CcLibraryKindMemmove :
             !strcmp(s,"__builtin_memset") ? CcLibraryKindMemset :
             !strcmp(s,"__builtin_strcmp") ? CcLibraryKindStrcmp :
             !strcmp(s,"__builtin_fabsl") ? CcLibraryKindFabsl :
             !strcmp(s,"__builtin___memcpy_chk") || !strcmp(s,"__builtin___memmove_chk") ||
             !strcmp(s,"__builtin___memset_chk") || !strcmp(s,"__builtin___strcpy_chk") ||
             !strcmp(s,"__builtin___strcat_chk") || !strcmp(s,"__builtin___strncpy_chk") ||
             !strcmp(s,"__builtin___strncat_chk") ? CcLibraryKindChecked : CcLibraryKindOther;
  assert(builtin_library_kind(i) == want);
  if (want) { count++; assert((builtin_table[i].flags & 1) == (want == CcLibraryKindFabsl)); }
 }
 assert(count == 12);
 return 0;
}
'''

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--sanitize', action='store_true')
args = parser.parse_args()
from hostenv import cmake_build  # noqa: E402
if cmake_build(['builtin-registrations'], BUILD, 6):
    raise SystemExit('vcc-emit-names: building the builtin tables failed')
with tempfile.TemporaryDirectory(prefix='vcc-emit-names-') as tmp:
    source = Path(tmp) / 'test.c'
    binary = Path(tmp) / 'test'
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
    for program in (SOURCE, BUILTINS):
        source.write_text(program)
        command = [llvm('clang'), '-x', 'c++', '-std=gnu++20', '-D_GNU_SOURCE', '-O1', '-ffunction-sections',
                   '-fdata-sections', '-I' + str(Path(R) / 'src'),
                   '-I' + str(Path(R) / 'src' / 'include'),
                   '-I' + str(Path(R) / 'src' / 'include' / 'host-posix'),
                   '-I' + str(Path(BUILD) / 'generated' / 'include'), *flags, str(source),
                   ('-Wl,-dead_strip' if platform.system() == 'Darwin' else '-Wl,--gc-sections'),
                   '-o', str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([binary], check=True)
    print('builtin dispatch metadata contracts pass')
