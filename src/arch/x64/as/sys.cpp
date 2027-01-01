/* sys.c: x86-64 assembler, the system and control families: x64_i_crdr (mov to and from control,
 * debug and segment registers), x64_i_zero (instructions without operands, from one table: ret,
 * leave, the fences, ...) and x64_i_sys (system and cache instructions on one memory or register
 * operand, the kernel's).
 *
 * Each returns X64_NEXT for a mnemonic that is not theirs; the order in which asm.c tries the
 * families is in x64.cppm.  Segment registers are carried as their prefix bytes (0x26 ... 0x65), not
 * as architectural indices.  The bytes equal LLVM MC's (src/scripts/vas-enc.py); a bad operand shape
 * fails the assembly through as_error_report. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

int x64_i_crdr(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;

    /* mov to/from a segment register: 8e /r (to; MC: movw has no 0x66, movq REX.W), 8c /r (from) */
    if (nops == 2 &&
        (!strcmp(mn, "mov") || !strcmp(mn, "movl") || !strcmp(mn, "movw") ||
         !strcmp(mn, "movq")) &&
        ((o[0].kind == as::XkReg && o[0].cls == as::XrSeg) ||
         (o[1].kind == as::XkReg && o[1].cls == as::XrSeg))) {
        static std::array<const uint8_t, 6> pfx = {
            0x26, 0x2e, 0x36, 0x3e, 0x64, 0x65}; /* es cs ss ds fs gs */
        bool to = o[1].kind == as::XkReg && o[1].cls == as::XrSeg;
        as::XOp *sr = to ? &o[1] : &o[0], *g = to ? &o[0] : &o[1];
        int sn = -1;

        for (int k = 0; k < 6; k++)
            if (pfx[static_cast<size_t>(k)] == sr->reg)
                sn = k;
        if (sn < 0)
            return as::error_report(a, "invalid segment register");
        /* memory is 2 bytes; a register is of the suffix's size, or of 2, 4 or 8 */
        int size = g->size, suffix = as::sfxsize(mn[3]);
        if (g->kind != as::XkReg)
            size = 2;
        /* (the selector written is 2 bytes for w and l) */
        if (to && suffix && suffix <= 4 && size <= 4 && g->kind == as::XkReg)
            suffix = size;
        if (size == 1 || (suffix && suffix != size) ||
            !as::x64_general_or_memory(g, size))
            return as::x64_operands_refused(a);
        if (to)
            return as::x64_emit_form(
                a, as::XForm{.w = g->kind == as::XkReg && g->size == 8,
                             .op = common::text_bytes("\x8e"),
                             .nop = 1,
                             .reg = sn,
                             .rm = g});
        return as::x64_emit_form(
            a, as::XForm{.w = g->kind == as::XkReg && g->size == 8,
                         .opsz16 = g->kind == as::XkReg && g->size == 2,
                         .op = common::text_bytes("\x8c"),
                         .nop = 1,
                         .reg = sn,
                         .rm = g});
    }
    /* ---- mov to and from control and debug registers (always 64-bit) ---- */
    if (nops == 2 && (!strcmp(mn, "mov") || !strcmp(mn, "movq")) &&
        ((o[0].kind == as::XkReg &&
          (o[0].cls == as::XrCr || o[0].cls == as::XrDr)) ||
         (o[1].kind == as::XkReg &&
          (o[1].cls == as::XrCr || o[1].cls == as::XrDr)))) {
        bool to = o[1].cls == as::XrCr || o[1].cls == as::XrDr;
        as::XOp *sr = to ? &o[1] : &o[0], *g = to ? &o[0] : &o[1];
        std::array<uint8_t, 2> ops = {
            0x0f, static_cast<uint8_t>((sr->cls == as::XrCr ? 0x20 : 0x21) |
                                       (to ? 2 : 0))};

        if (g->kind != as::XkReg || g->cls != as::XrGpr || g->size != 8)
            return as::error_report(a, "invalid operand for instruction");
        return as::x64_emit_form(
            a, as::XForm{.op = ops.data(), .nop = 2, .reg = sr->reg, .rm = g});
    }
    return as::X64Next;
}

int x64_i_zero(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- no operands ---- */
    {
        struct Row {
            const char *n;
            std::array<uint8_t, 4> b;
            int k;
        };
        static const auto zero = std::to_array<Row>({
            {.n = "retq", .b = {0xc3}, .k = 1},
            {.n = "ret", .b = {0xc3}, .k = 1},
            {.n = "leave", .b = {0xc9}, .k = 1},
            {.n = "leaveq", .b = {0xc9}, .k = 1},
            {.n = "cdq", .b = {0x99}, .k = 1},
            {.n = "cltd", .b = {0x99}, .k = 1},
            {.n = "cqto", .b = {0x48, 0x99}, .k = 2},
            {.n = "cqo", .b = {0x48, 0x99}, .k = 2},
            {.n = "cltq", .b = {0x48, 0x98}, .k = 2},
            {.n = "cdqe", .b = {0x48, 0x98}, .k = 2},
            {.n = "cwtl", .b = {0x98}, .k = 1},
            {.n = "cwde", .b = {0x98}, .k = 1},
            {.n = "cwtd", .b = {0x66, 0x99}, .k = 2},
            {.n = "cwd", .b = {0x66, 0x99}, .k = 2},
            {.n = "cbtw", .b = {0x66, 0x98}, .k = 2},
            {.n = "cbw", .b = {0x66, 0x98}, .k = 2},
            {.n = "nop", .b = {0x90}, .k = 1},
            {.n = "ud2", .b = {0x0f, 0x0b}, .k = 2},
            {.n = "hlt", .b = {0xf4}, .k = 1},
            {.n = "mfence", .b = {0x0f, 0xae, 0xf0}, .k = 3},
            {.n = "lfence", .b = {0x0f, 0xae, 0xe8}, .k = 3},
            {.n = "sfence", .b = {0x0f, 0xae, 0xf8}, .k = 3},
            {.n = "pause", .b = {0xf3, 0x90}, .k = 2},
            {.n = "int3", .b = {0xcc}, .k = 1},
            {.n = "cpuid", .b = {0x0f, 0xa2}, .k = 2},
            {.n = "rdtsc", .b = {0x0f, 0x31}, .k = 2},
            {.n = "movsb", .b = {0xa4}, .k = 1},
            {.n = "stosb", .b = {0xaa}, .k = 1},
            {.n = "movsq", .b = {0x48, 0xa5}, .k = 2},
            {.n = "stosq", .b = {0x48, 0xab}, .k = 2},
            {.n = "movsl", .b = {0xa5}, .k = 1},
            {.n = "stosl", .b = {0xab}, .k = 1},
            {.n = "cld", .b = {0xfc}, .k = 1},
            {.n = "std", .b = {0xfd}, .k = 1},
            {.n = "fchs", .b = {0xd9, 0xe0}, .k = 2},
            {.n = "fabs", .b = {0xd9, 0xe1}, .k = 2},
            {.n = "fldz", .b = {0xd9, 0xee}, .k = 2},
            {.n = "fld1", .b = {0xd9, 0xe8}, .k = 2},
            {.n = "fsqrt", .b = {0xd9, 0xfa}, .k = 2},
            {.n = "fpatan", .b = {0xd9, 0xf3}, .k = 2},
            {.n = "fxch", .b = {0xd9, 0xc9}, .k = 2},
            {.n = "fucompp", .b = {0xda, 0xe9}, .k = 2},
            {.n = "faddp", .b = {0xde, 0xc1}, .k = 2},
            {.n = "fmulp", .b = {0xde, 0xc9}, .k = 2},
            {.n = "fsubrp", .b = {0xde, 0xe9}, .k = 2},
            {.n = "fsubp", .b = {0xde, 0xe1}, .k = 2},
            {.n = "fdivrp", .b = {0xde, 0xf9}, .k = 2},
            {.n = "fdivp", .b = {0xde, 0xf1}, .k = 2},
            {.n = "fwait", .b = {0x9b}, .k = 1},
            {.n = "wait", .b = {0x9b}, .k = 1},
            {.n = "endbr64", .b = {0xf3, 0x0f, 0x1e, 0xfa}, .k = 4},
            {.n = "syscall", .b = {0x0f, 0x05}, .k = 2},
            {.n = "sahf", .b = {0x9e}, .k = 1},
            {.n = "lahf", .b = {0x9f}, .k = 1},
            {.n = "fninit", .b = {0xdb, 0xe3}, .k = 2},
            {.n = "frndint", .b = {0xd9, 0xfc}, .k = 2},
            {.n = "fprem", .b = {0xd9, 0xf8}, .k = 2},
            {.n = "fscale", .b = {0xd9, 0xfd}, .k = 2},
            /* system (the kernel) */
            {.n = "fsincos", .b = {0xd9, 0xfb}, .k = 2},
            {.n = "fsin", .b = {0xd9, 0xfe}, .k = 2},
            {.n = "fcos", .b = {0xd9, 0xff}, .k = 2},
            {.n = "fptan", .b = {0xd9, 0xf2}, .k = 2},
            {.n = "f2xm1", .b = {0xd9, 0xf0}, .k = 2},
            {.n = "fyl2x", .b = {0xd9, 0xf1}, .k = 2},
            {.n = "fyl2xp1", .b = {0xd9, 0xf9}, .k = 2},
            {.n = "fxtract", .b = {0xd9, 0xf4}, .k = 2},
            {.n = "fprem1", .b = {0xd9, 0xf5}, .k = 2},
            {.n = "fdecstp", .b = {0xd9, 0xf6}, .k = 2},
            {.n = "fincstp", .b = {0xd9, 0xf7}, .k = 2},
            {.n = "ftst", .b = {0xd9, 0xe4}, .k = 2},
            {.n = "fxam", .b = {0xd9, 0xe5}, .k = 2},
            {.n = "fldl2t", .b = {0xd9, 0xe9}, .k = 2},
            {.n = "fldl2e", .b = {0xd9, 0xea}, .k = 2},
            {.n = "fldpi", .b = {0xd9, 0xeb}, .k = 2},
            {.n = "fldlg2", .b = {0xd9, 0xec}, .k = 2},
            {.n = "fldln2", .b = {0xd9, 0xed}, .k = 2},
            {.n = "fnop", .b = {0xd9, 0xd0}, .k = 2},
            {.n = "fclex", .b = {0x9b, 0xdb, 0xe2}, .k = 3},
            {.n = "finit", .b = {0x9b, 0xdb, 0xe3}, .k = 3},
            {.n = "cli", .b = {0xfa}, .k = 1},
            {.n = "sti", .b = {0xfb}, .k = 1},
            {.n = "clc", .b = {0xf8}, .k = 1},
            {.n = "stc", .b = {0xf9}, .k = 1},
            {.n = "cmc", .b = {0xf5}, .k = 1},
            {.n = "clac", .b = {0x0f, 0x01, 0xca}, .k = 3},
            {.n = "stac", .b = {0x0f, 0x01, 0xcb}, .k = 3},
            {.n = "swapgs", .b = {0x0f, 0x01, 0xf8}, .k = 3},
            {.n = "pushf", .b = {0x9c}, .k = 1},
            {.n = "pushfq", .b = {0x9c}, .k = 1},
            {.n = "popf", .b = {0x9d}, .k = 1},
            {.n = "popfq", .b = {0x9d}, .k = 1},
            {.n = "rdmsr", .b = {0x0f, 0x32}, .k = 2},
            {.n = "wrmsr", .b = {0x0f, 0x30}, .k = 2},
            {.n = "rdpmc", .b = {0x0f, 0x33}, .k = 2},
            {.n = "rdtscp", .b = {0x0f, 0x01, 0xf9}, .k = 3},
            {.n = "wbinvd", .b = {0x0f, 0x09}, .k = 2},
            {.n = "invd", .b = {0x0f, 0x08}, .k = 2},
            {.n = "sysenter", .b = {0x0f, 0x34}, .k = 2},
            {.n = "sysexit", .b = {0x0f, 0x35}, .k = 2},
            {.n = "sysretq", .b = {0x48, 0x0f, 0x07}, .k = 3},
            {.n = "sysretl", .b = {0x0f, 0x07}, .k = 2},
            {.n = "iretq", .b = {0x48, 0xcf}, .k = 2},
            {.n = "iretl", .b = {0xcf}, .k = 1},
            {.n = "iret", .b = {0xcf}, .k = 1},
            {.n = "lretq", .b = {0x48, 0xcb}, .k = 2},
            {.n = "lret", .b = {0xcb}, .k = 1},
            {.n = "lretl", .b = {0xcb}, .k = 1},
            {.n = "ud2a", .b = {0x0f, 0x0b}, .k = 2},
            {.n = "ud1", .b = {0x0f, 0xb9}, .k = 2},
            {.n = "vmcall", .b = {0x0f, 0x01, 0xc1}, .k = 3},
            {.n = "vmmcall", .b = {0x0f, 0x01, 0xd9}, .k = 3},
            {.n = "vmlaunch", .b = {0x0f, 0x01, 0xc2}, .k = 3},
            {.n = "vmresume", .b = {0x0f, 0x01, 0xc3}, .k = 3},
            {.n = "vmxoff", .b = {0x0f, 0x01, 0xc4}, .k = 3},
            {.n = "vmrun", .b = {0x0f, 0x01, 0xd8}, .k = 3},
            {.n = "rdpkru", .b = {0x0f, 0x01, 0xee}, .k = 3},
            {.n = "wrpkru", .b = {0x0f, 0x01, 0xef}, .k = 3},
            {.n = "xgetbv", .b = {0x0f, 0x01, 0xd0}, .k = 3},
            {.n = "xsetbv", .b = {0x0f, 0x01, 0xd1}, .k = 3},
            {.n = "xend", .b = {0x0f, 0x01, 0xd5}, .k = 3},
            {.n = "xtest", .b = {0x0f, 0x01, 0xd6}, .k = 3},
            {.n = "monitor", .b = {0x0f, 0x01, 0xc8}, .k = 3},
            {.n = "mwait", .b = {0x0f, 0x01, 0xc9}, .k = 3},
            {.n = "serialize", .b = {0x0f, 0x01, 0xe8}, .k = 3},
            {.n = "encls", .b = {0x0f, 0x01, 0xcf}, .k = 3},
            {.n = "enclv", .b = {0x0f, 0x01, 0xc0}, .k = 3},
            {.n = "enclu", .b = {0x0f, 0x01, 0xd7}, .k = 3},
            {.n = "vzeroupper", .b = {0xc5, 0xf8, 0x77}, .k = 3},
            {.n = "vzeroall", .b = {0xc5, 0xfc, 0x77}, .k = 3},
            {.n = "int1", .b = {0xf1}, .k = 1},
            {.n = "insb", .b = {0x6c}, .k = 1},
            {.n = "insw", .b = {0x66, 0x6d}, .k = 2},
            {.n = "insl", .b = {0x6d}, .k = 1},
            {.n = "outsb", .b = {0x6e}, .k = 1},
            {.n = "outsw", .b = {0x66, 0x6f}, .k = 2},
            {.n = "outsl", .b = {0x6f}, .k = 1},
            {.n = "movsw", .b = {0x66, 0xa5}, .k = 2},
            {.n = "stosw", .b = {0x66, 0xab}, .k = 2},
            {.n = "lodsb", .b = {0xac}, .k = 1},
            {.n = "lodsq", .b = {0x48, 0xad}, .k = 2},
            {.n = "scasb", .b = {0xae}, .k = 1},
            {.n = "cmpsb", .b = {0xa6}, .k = 1},
            {.n = "xlat", .b = {0xd7}, .k = 1},
            {.n = "pconfig", .b = {0x0f, 0x01, 0xc5}, .k = 3},
            {.n = "stui", .b = {0xf3, 0x0f, 0x01, 0xef}, .k = 4},
            {.n = "clui", .b = {0xf3, 0x0f, 0x01, 0xee}, .k = 4},
            {.n = "uiret", .b = {0xf3, 0x0f, 0x01, 0xec}, .k = 4},
            {.n = "endbr32", .b = {0xf3, 0x0f, 0x1e, 0xfb}, .k = 4},
            {.n = "saveprevssp", .b = {0xf3, 0x0f, 0x01, 0xea}, .k = 4},
            {.n = "setssbsy", .b = {0xf3, 0x0f, 0x01, 0xe8}, .k = 4},
            {.n = "eretu", .b = {0xf3, 0x0f, 0x01, 0xca}, .k = 4},
            {.n = "erets", .b = {0xf2, 0x0f, 0x01, 0xca}, .k = 4},
            {.n = "tdcall", .b = {0x66, 0x0f, 0x01, 0xcc}, .k = 4},
            {.n = "seamcall", .b = {0x66, 0x0f, 0x01, 0xcf}, .k = 4},
            {.n = "hreset", .b = {0xf3, 0x0f, 0x3a, 0xf0}, .k = 4},
        });

        if (!nops)
            for (auto entry : zero)
                if (!strcmp(mn, entry.n))
                    return as::x64_raw(a, entry.b.data(), entry.k);
    }
    return as::X64Next;
}

/* whether o is a general register of the size a suffix names: dword (l or d) 4
 * bytes, q 8; without one it is 8, or for l also 4 */
static bool x64_is_sized(const char *suffix, char dword, const as::XOp *o)
{
    if (!*suffix)
        return as::x64_is_general(o, 8) ||
               (dword == 'l' && as::x64_is_general(o, 4));
    if (suffix[1])
        return false;
    if (*suffix == dword)
        return as::x64_is_general(o, 4);
    return *suffix == 'q' && as::x64_is_general(o, 8);
}

/* ... and o[1] memory, where o[0] is stored */
static bool x64_sized_store(const char *suffix, char dword, as::XOp *o)
{
    return x64_is_sized(suffix, dword, &o[0]) && o[1].kind != as::XkReg &&
           as::x64_general_or_memory(&o[1], 0);
}

int x64_i_sys(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- system and cache instructions on one memory or register operand (the kernel) ---- */
    {
        struct Row {
            const char *n;
            uint8_t pre, op1, op2, d, w, reg;
        };
        static const auto sm = std::to_array<Row>({
            /* reg: 1 takes a 16-bit register too, 2 stores to one of any size but a byte */
            {.n = "clflush",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 7,
             .w = 0,
             .reg = 0},
            {.n = "clflushopt",
             .pre = 0x66,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 7,
             .w = 0,
             .reg = 0},
            {.n = "clwb",
             .pre = 0x66,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 6,
             .w = 0,
             .reg = 0},
            {.n = "fxsave",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 0,
             .w = 0,
             .reg = 0},
            {.n = "fxrstor",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 1,
             .w = 0,
             .reg = 0},
            {.n = "fxsaveq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 0,
             .w = 1,
             .reg = 0},
            {.n = "fxrstorq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 1,
             .w = 1,
             .reg = 0},
            {.n = "fxsave64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 0,
             .w = 1,
             .reg = 0},
            {.n = "fxrstor64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 1,
             .w = 1,
             .reg = 0},
            {.n = "ldmxcsr",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 2,
             .w = 0,
             .reg = 0},
            {.n = "stmxcsr",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 3,
             .w = 0,
             .reg = 0},
            {.n = "xsave",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 4,
             .w = 0,
             .reg = 0},
            {.n = "xrstor",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 5,
             .w = 0,
             .reg = 0},
            {.n = "xsaveopt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 6,
             .w = 0,
             .reg = 0},
            {.n = "xsave64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 4,
             .w = 1,
             .reg = 0},
            {.n = "xrstor64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 5,
             .w = 1,
             .reg = 0},
            {.n = "xsaveopt64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 6,
             .w = 1,
             .reg = 0},
            {.n = "xsaves",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 5,
             .w = 0,
             .reg = 0},
            {.n = "xrstors",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 3,
             .w = 0,
             .reg = 0},
            {.n = "xsavec",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 4,
             .w = 0,
             .reg = 0},
            {.n = "xsaves64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 5,
             .w = 1,
             .reg = 0},
            {.n = "xrstors64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 3,
             .w = 1,
             .reg = 0},
            {.n = "xsavec64",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 4,
             .w = 1,
             .reg = 0},
            {.n = "lgdt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 2,
             .w = 0,
             .reg = 0},
            {.n = "lidt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 3,
             .w = 0,
             .reg = 0},
            {.n = "sgdt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 0,
             .w = 0,
             .reg = 0},
            {.n = "sidt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 1,
             .w = 0,
             .reg = 0},
            {.n = "lgdtq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 2,
             .w = 0,
             .reg = 0},
            {.n = "lidtq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 3,
             .w = 0,
             .reg = 0},
            {.n = "sgdtq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 0,
             .w = 0,
             .reg = 0},
            {.n = "sidtq",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 1,
             .w = 0,
             .reg = 0},
            {.n = "invlpg",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 7,
             .w = 0,
             .reg = 0},
            {.n = "lmsw",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 6,
             .w = 0,
             .reg = 1},
            {.n = "smsw",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x01,
             .d = 4,
             .w = 0,
             .reg = 2},
            {.n = "lldt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 2,
             .w = 0,
             .reg = 1},
            {.n = "ltr",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 3,
             .w = 0,
             .reg = 1},
            {.n = "sldt",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 0,
             .w = 0,
             .reg = 2},
            {.n = "str",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 1,
             .w = 0,
             .reg = 2},
            {.n = "verw",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 5,
             .w = 0,
             .reg = 1},
            {.n = "verr",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0x00,
             .d = 4,
             .w = 0,
             .reg = 1},
            {.n = "cmpxchg16b",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 1,
             .w = 1,
             .reg = 0},
            {.n = "cmpxchg8b",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 1,
             .w = 0,
             .reg = 0},
            {.n = "vmptrld",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 6,
             .w = 0,
             .reg = 0},
            {.n = "vmptrst",
             .pre = 0,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 7,
             .w = 0,
             .reg = 0},
            {.n = "vmclear",
             .pre = 0x66,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 6,
             .w = 0,
             .reg = 0},
            {.n = "vmxon",
             .pre = 0xf3,
             .op1 = 0x0f,
             .op2 = 0xc7,
             .d = 6,
             .w = 0,
             .reg = 0},
            {.n = "clrssbsy",
             .pre = 0xf3,
             .op1 = 0x0f,
             .op2 = 0xae,
             .d = 6,
             .w = 0,
             .reg = 0},
        });

        if (nops == 1)
            for (auto entry : sm)
                if (!strcmp(mn, entry.n)) {
                    std::array<uint8_t, 2> ops = {entry.op1, entry.op2};

                    int size = 2;
                    if (entry.reg == 2 && o[0].kind == as::XkReg)
                        size = o[0].size;
                    if (size == 1 || !as::x64_general_or_memory(&o[0], size) ||
                        (o[0].kind == as::XkReg && !entry.reg))
                        return as::x64_operands_refused(a);
                    bool stores = entry.reg == 2 && o[0].kind == as::XkReg;
                    return as::x64_emit_form(
                        a, as::XForm{.w = entry.w || (stores && size == 8),
                                     .opsz16 = entry.pre == 0x66 ||
                                               (stores && size == 2),
                                     .rep = entry.pre == 0xf3 ? 0xf3 : 0,
                                     .op = ops.data(),
                                     .nop = 2,
                                     .reg = entry.d,
                                     .rm = &o[0]});
                }
        /* the nop with an operand, which takes room */
        int width = as::sfxsize(mn[3]);
        static constexpr std::array<uint8_t, 2> nop = {0x0f, 0x1f};
        if (!strncmp(mn, "nop", 3) && nops == 1 && width > 1 && !mn[4] &&
            as::x64_general_or_memory(&o[0], width))
            return as::x64_emit_form(a, as::XForm{.w = width == 8,
                                                  .opsz16 = width == 2,
                                                  .op = nop.data(),
                                                  .nop = 2,
                                                  .rm = &o[0]});
        /* rdrand/rdseed/rdpid reg */
        if (nops == 1 && o[0].kind == as::XkReg &&
            (!strncmp(mn, "rdrand", 6) || !strncmp(mn, "rdseed", 6) ||
             !strcmp(mn, "rdpid"))) {
            std::array<uint8_t, 2> ops = {0x0f, 0xc7};
            bool pid = mn[2] == 'p';
            int z = o[0].size;

            if (z == 1 || (pid && z != 8) || !as::x64_is_general(&o[0], z) ||
                (!pid && mn[6] && (as::sfxsize(mn[6]) != z || mn[7])))
                return as::x64_operands_refused(a);

            return as::x64_emit_form(
                a, as::XForm{.w = !pid && z == 8,
                             .opsz16 = z == 2,
                             .rep = pid ? 0xf3 : 0,
                             .op = ops.data(),
                             .nop = 2,
                             .reg = mn[2] == 's' || pid ? 7 : 6,
                             .rm = &o[0]});
        }
        /* WAITPKG: umonitor r64, umwait r32, tpause r32 (0F AE /6) */
        if (nops == 1 && o[0].kind == as::XkReg &&
            (!strcmp(mn, "umonitor") || !strcmp(mn, "umwait") ||
             !strcmp(mn, "tpause"))) {
            std::array<uint8_t, 2> ops = {0x0f, 0xae};
            int rep = 0xf3;

            /* umonitor's register is an address, the others' a 32-bit value
             * (whose 64-bit register MC takes for it) */
            if (!as::x64_is_general(&o[0], 4) && !as::x64_is_general(&o[0], 8))
                return as::x64_operands_refused(a);
            const uint8_t address_size = 0x67;
            if (mn[2] == 'o' && o[0].size == 4 &&
                as::x64_raw(a, &address_size, 1))
                return -1;
            if (mn[1] == 'm' && mn[2] == 'w')
                rep = 0xf2;
            if (mn[0] == 't')
                rep = 0;
            return as::x64_emit_form(a, as::XForm{.opsz16 = mn[0] == 't',
                                                  .rep = rep,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = 6,
                                                  .rm = &o[0]});
        }
        /* movnti reg, mem */
        if (nops == 2 && !strncmp(mn, "movnti", 6)) {
            std::array<uint8_t, 2> ops = {0x0f, 0xc3};

            if (!x64_sized_store(mn + 6, 'l', o))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(a, as::XForm{.w = o[0].size == 8,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = o[0].reg,
                                                  .rm = &o[1]});
        }
        /* lsl/lar rm, reg */
        if (nops == 2 && (!strncmp(mn, "lsl", 3) || !strncmp(mn, "lar", 3)) &&
            strlen(mn) <= 4) {
            uint8_t selected = 0;
            if (mn[1] == 's') {
                selected = 0x03;
            } else {
                selected = 0x02;
            }
            std::array<uint8_t, 2> ops = {0x0f, selected};

            /* (the source is a selector, whatever the register's size) */
            int source = o[0].size;
            if (o[0].kind != as::XkReg)
                source = 2;
            if (source == 1 || !as::x64_general_or_memory(&o[0], source) ||
                o[1].size == 1 || !as::x64_is_general(&o[1], o[1].size) ||
                (mn[3] && as::sfxsize(mn[3]) != o[1].size))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(a, as::XForm{.w = o[1].size == 8,
                                                  .opsz16 = o[1].size == 2,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = o[1].reg,
                                                  .rm = &o[0]});
        }
        /* in/out with %dx or an imm8 port */
        if ((!strncmp(mn, "in", 2) || !strncmp(mn, "out", 3)) && nops == 2) {
            bool out = mn[0] == 'o';
            as::XOp *port = out ? &o[1] : &o[0], *acc = out ? &o[0] : &o[1];
            size_t l = 0;
            if (out) {
                l = 3;
            } else {
                l = 2;
            }
            char sf = mn[l];

            if (acc->kind == as::XkReg && acc->cls == as::XrGpr &&
                acc->reg == 0 && acc->size != 8 &&
                (!sf || (sf == 'b' && acc->size == 1) ||
                 (sf == 'w' && acc->size == 2) ||
                 (sf == 'l' && acc->size == 4)) &&
                (!sf || !mn[l + 1])) {
                std::array<uint8_t, 3> b;
                int n = 0;

                if (acc->size == 2)
                    b[static_cast<size_t>(n++)] = 0x66;
                if (port->kind == as::XkReg && port->cls == as::XrGpr &&
                    port->reg == 2 && port->size == 2) {
                    b[static_cast<size_t>(n++)] = static_cast<uint8_t>(
                        (out ? 0xee : 0xec) | (acc->size != 1));
                    return as::x64_raw(a, b.data(), n);
                }
                if (port->kind == as::XkImm && port->hasv && !port->v.add &&
                    !port->v.sub && port->v.c >= -128 && port->v.c <= 255) {
                    b[static_cast<size_t>(n++)] = static_cast<uint8_t>(
                        (out ? 0xe6 : 0xe4) | (acc->size != 1));
                    b[static_cast<size_t>(n++)] =
                        static_cast<uint8_t>(port->v.c);
                    return as::x64_raw(a, b.data(), n);
                }
            }
        }
        /* CET shadow stack: wrss[dq]/wruss[dq] reg, mem; incssp/rdssp[dq] reg */
        if (nops == 2 &&
            (!strncmp(mn, "wrss", 4) || !strncmp(mn, "wruss", 5))) {
            bool u = mn[2] == 'u';
            const char *suffix = mn + 4 + u;
            uint8_t selected_2 = 0;
            if (u) {
                selected_2 = 0xf5;
            } else {
                selected_2 = 0xf6;
            }
            std::array<uint8_t, 3> ops = {0x0f, 0x38, selected_2};

            if (!x64_sized_store(suffix, 'd', o))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(a, as::XForm{.w = o[0].size == 8,
                                                  .opsz16 = u,
                                                  .op = ops.data(),
                                                  .nop = 3,
                                                  .reg = o[0].reg,
                                                  .rm = &o[1]});
        }
        if (nops == 1 &&
            (!strncmp(mn, "incssp", 6) || !strncmp(mn, "rdssp", 5))) {
            bool inc = mn[0] == 'i';
            const char *suffix = mn + 5 + inc;
            uint8_t selected_3 = 0;
            if (inc) {
                selected_3 = 0xae;
            } else {
                selected_3 = 0x1e;
            }
            std::array<uint8_t, 2> ops = {0x0f, selected_3};

            if (!x64_is_sized(suffix, 'd', &o[0]))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(a, as::XForm{.w = o[0].size == 8,
                                                  .rep = 0xf3,
                                                  .op = ops.data(),
                                                  .nop = 2,
                                                  .reg = inc ? 5 : 1,
                                                  .rm = &o[0]});
        }
        /* invpcid m128, r64: 66 0f 38 82 /r */
        if (nops == 2 && !strcmp(mn, "invpcid")) {
            std::array<uint8_t, 3> ops = {0x0f, 0x38, 0x82};

            if (o[0].kind == as::XkReg ||
                !as::x64_general_or_memory(&o[0], 16) ||
                !as::x64_is_general(&o[1], 8))
                return as::x64_operands_refused(a);
            return as::x64_emit_form(a, as::XForm{.opsz16 = 1,
                                                  .op = ops.data(),
                                                  .nop = 3,
                                                  .reg = o[1].reg,
                                                  .rm = &o[0]});
        }
        /* ret/lret $imm16 */
        if (nops == 1 && o[0].kind == as::XkImm && !o[0].v.add && !o[0].v.sub &&
            (!strcmp(mn, "ret") || !strcmp(mn, "retq") || !strcmp(mn, "lret") ||
             !strcmp(mn, "lretl") || !strcmp(mn, "lretq"))) {
            std::array<uint8_t, 4> b;
            uint8_t n = 0;

            if (!strcmp(mn, "lretq"))
                b[n++] = 0x48;
            if (mn[0] == 'l') {
                b[n++] = 0xca;
            } else {
                b[n++] = 0xc2;
            }
            b[n++] = static_cast<uint8_t>(o[0].v.c),
            b[n++] = static_cast<uint8_t>(o[0].v.c >> 8);
            return as::x64_raw(a, b.data(), n);
        }
        /* xabort $n */
        if (!strcmp(mn, "xabort") && nops == 1 && o[0].kind == as::XkImm &&
            !o[0].v.add && !o[0].v.sub && o[0].v.c >= -128 && o[0].v.c <= 255) {
            const std::array<uint8_t, 3> b = {0xc6, 0xf8,
                                              static_cast<uint8_t>(o[0].v.c)};
            return as::x64_raw(a, b.data(), b.size());
        }
        /* int $n */
        if (!strcmp(mn, "int") && nops == 1 && o[0].kind == as::XkImm &&
            !o[0].v.add && !o[0].v.sub && o[0].v.c >= -128 && o[0].v.c <= 255) {
            std::array<uint8_t, 2> b = {0xcd, static_cast<uint8_t>(o[0].v.c)};

            if (o[0].v.c == 3) /* (MC: int $3 is int3) */
                return as::x64_raw(a, common::text_bytes("\xcc"), 1);
            return as::x64_raw(a, b.data(), 2);
        }
    }
    return as::X64Next;
}

} // namespace as

} // extern "C++"
