/*
 * register-names.cpp: [ext:gnu_asm_labels] the machine registers a local
 * register variable's asm label may name, for the analysis and code
 * generation.
 */
module;

#include <array>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* [ext:gnu_asm_labels] (GCC manual 6.48.5.2, Specifying Registers for
   Local Variables) the register a local register variable names, by the
   names clang takes for the target: a general register's number (x86-64:
   rax 0, rcx 1, rdx 2, rbx 3, rsi 6, rdi 7, r8-r15, their 32-bit names
   too; arm64: x0-x30, w0-w30), gnu_register_other for another register
   of the target, gnu_register_foreign for the other target's general
   register (clang's "unknown register name"), gnu_register_unknown for
   any other name */
int gnu_register_variable_number(bool x64, const char *name,
                                       size_t length)
{
    auto is = [&](const char *spelled) {
        return strlen(spelled) == length && !memcmp(spelled, name, length);
    };
    /* the prefix and then a decimal number of at most last, no leading
       zero, and the suffix (or nothing) after it: the number, -1 if not */
    auto numbered = [&](const char *prefix, int last, char suffix) {
        size_t p = strlen(prefix);
        size_t end = length;
        if (suffix && length > p && name[length - 1] == suffix)
            end = length - 1;
        else if (suffix)
            return -1;
        if (length <= p || memcmp(name, prefix, p) || end <= p ||
            (name[p] == '0' && end > p + 1))
            return -1;
        int value = 0;
        for (size_t i = p; i < end; i++) {
            if (name[i] < '0' || name[i] > '9' || value > last)
                return -1;
            value = value * 10 + (name[i] - '0');
        }
        if (value > last)
            return -1;
        return value;
    };
    static constexpr std::array<const char *, 8> wide = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"};
    static constexpr std::array<const char *, 8> narrow = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    int x86_general = -1;
    for (size_t i = 0; i < wide.size(); i++)
        if (is(wide[i]) || is(narrow[i]))
            x86_general = static_cast<int>(i);
    for (char suffix : {'\0', 'd'}) {
        int r = numbered("r", 15, suffix);
        if (r >= 8)
            x86_general = r;
    }
    int arm_general = numbered("x", 30, '\0');
    if (arm_general < 0)
        arm_general = numbered("w", 30, '\0');
    if (!x64) {
        if (arm_general >= 0)
            return arm_general;
        static constexpr std::array<const char *, 8> others = {
            "sp", "wsp", "fp", "lr", "x31", "w31", "za", "zt0"};
        for (const char *o : others)
            if (is(o))
                return gnu_register_other;
        if (numbered("r", 30, '\0') >= 0 || numbered("v", 31, '\0') >= 0 ||
            numbered("q", 31, '\0') >= 0 || numbered("d", 31, '\0') >= 0 ||
            numbered("h", 31, '\0') >= 0 || numbered("b", 31, '\0') >= 0 ||
            numbered("s", 31, '\0') >= 0 || numbered("z", 31, '\0') >= 0 ||
            numbered("p", 15, '\0') >= 0 || numbered("pn", 15, '\0') >= 0)
            return gnu_register_other;
        if (x86_general >= 0)
            return gnu_register_foreign;
        return gnu_register_unknown;
    }
    if (x86_general >= 0) {
        if (x86_general == 4 || x86_general == 5)
            return gnu_register_other;
        return x86_general;
    }
    static constexpr std::array<const char *, 32> others = {
        "ax",    "bx",   "cx",   "dx",      "si",  "di",  "sp",  "bp",
        "al",    "bl",   "cl",   "dl",      "ah",  "bh",  "ch",  "dh",
        "flags", "fpcr", "fpsr", "dirflag", "st",  "cr0", "cr2", "cr3",
        "cr4",   "cr8",  "dr0",  "dr1",     "dr2", "dr3", "dr6", "dr7"};
    for (const char *o : others)
        if (is(o))
            return gnu_register_other;
    for (char suffix : {'\0', 'b', 'w', 'd'})
        if (numbered("r", 31, suffix) >= 8)
            return gnu_register_other;
    if (numbered("k", 7, '\0') >= 0 || numbered("mm", 7, '\0') >= 0 ||
        numbered("xmm", 31, '\0') >= 0 || numbered("ymm", 31, '\0') >= 0 ||
        numbered("zmm", 31, '\0') >= 0)
        return gnu_register_other;
    if (arm_general >= 0)
        return gnu_register_foreign;
    return gnu_register_unknown;
}

} // namespace cplusplus

} // extern "C++"
