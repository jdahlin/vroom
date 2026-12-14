#include <algorithm>
#include <array>
#include <assert.h>
#include <stdio.h>
#include "arch/x64/codegen/asm.cpp"
namespace codegen
{

} // namespace codegen
common::Vident *common::intern_ents;
namespace codegen
{
namespace
{
struct Legacy {
    const char *name;
    int reg;
};
std::array<common::Vident, 2> names;
void setname(const char *s)
{
    size_t n = strlen(s);
    names[1] = common::Vident{.s = s, .len = static_cast<uint32_t>(n)};
    memcpy(&names[1].w0, s, std::min<size_t>(n, 8));
    if (n > 8)
        memcpy(&names[1].w1, s + 8, n - 8);
}
} // namespace
int test_main()
{
    static const std::array<Legacy, 36> legacy = {{
        {.name="rax",.reg=Rax},{.name="eax",.reg=Rax},{.name="ax",.reg=Rax},{.name="al",.reg=Rax},{.name="ah",.reg=Rax},
        {.name="rcx",.reg=Rcx},{.name="ecx",.reg=Rcx},{.name="cx",.reg=Rcx},{.name="cl",.reg=Rcx},{.name="ch",.reg=Rcx},
        {.name="rdx",.reg=Rdx},{.name="edx",.reg=Rdx},{.name="dx",.reg=Rdx},{.name="dl",.reg=Rdx},{.name="dh",.reg=Rdx},
        {.name="rbx",.reg=Rbx},{.name="ebx",.reg=Rbx},{.name="bx",.reg=Rbx},{.name="bl",.reg=Rbx},{.name="bh",.reg=Rbx},
        {.name="rsp",.reg=Rsp},{.name="esp",.reg=Rsp},{.name="sp",.reg=Rsp},{.name="spl",.reg=Rsp},
        {.name="rbp",.reg=Rbp},{.name="ebp",.reg=Rbp},{.name="bp",.reg=Rbp},{.name="bpl",.reg=Rbp},
        {.name="rsi",.reg=Rsi},{.name="esi",.reg=Rsi},{.name="si",.reg=Rsi},{.name="sil",.reg=Rsi},
        {.name="rdi",.reg=Rdi},{.name="edi",.reg=Rdi},{.name="di",.reg=Rdi},{.name="dil",.reg=Rdi},
    }};
    std::array<char, 32> spelling = {};
    for (auto i : legacy) {
        assert(x64_asm_register_find(i.name) == i.reg);
        snprintf(spelling.data(), spelling.size(), "%%%s", i.name);
        assert(x64_asm_register_find(spelling.data()) == i.reg);
    }
    for (int i = 8; i <= 15; i++) {
        const std::array<const char *, 4> suffixes = {"", "d", "w", "b"};
        for (const auto & suffixe : suffixes) {
            snprintf(spelling.data(), spelling.size(), "r%d%s", i, suffixe);
            assert(x64_asm_register_find(spelling.data()) == i);
        }
    }
    for (int i = 0; i <= 15; i++) {
        snprintf(spelling.data(), spelling.size(), "%%xmm%d", i);
        assert(x64_asm_register_find(spelling.data()) == Xmm0 + i);
    }
    const std::array<const char *, 12> invalid = {"", "a", "r", "e", "x", "rip", "r7", "r16", "xmm16", "raxz", "dp", "bil"};
    for (const auto & i : invalid)
        assert(x64_asm_register_find(i) == -1);
    /* Preserve existing atoi-based acceptance of suffixes on numbered names. */
    assert(x64_asm_register_find("r8junk") == R8 && x64_asm_register_find("xmm") == Xmm0);

    common::intern_ents = names.data();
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
} // namespace codegen

int main() { return codegen::test_main(); }
