/* x87.c: x86-64 assembler, the x87 floating-point families: x64_i_x87 (the main x87 instruction
 * set) and x64_i_x87ar (x87 arithmetic with %st registers and integer memory operands, fcmov).
 *
 * Each returns X64_NEXT for a mnemonic that is not theirs; the order in which asm.c tries the
 * families is in x64.cppm (x64_i_x87ar is tried late, after the SSE, system and bit families).
 * Memory forms go through x64_x87m, register forms through x64_x87r.  The bytes equal LLVM MC's
 * (src/scripts/vas-enc.py). */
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

static bool x64_is_stack(const as::XOp *o)
{
    return o->kind == as::XkReg && o->cls == as::XrSt;
}

int x64_i_x87(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- x87 ---- */
    static constexpr auto waiting = std::to_array<const char *>(
        {"fstcw", "fstcww", "fstsw", "fstsww", "fsave", "finit", "fclex"});
    for (const char *name : waiting)
        if (!strcmp(mn, name)) {
            /* wait, then the instruction of the name with fn- */
            static constexpr uint8_t wait = 0x9b;
            if (as::x64_raw(a, &wait, 1))
                return -1;
            std::array<char, 8> suffix{};
            strcpy(suffix.data(), mn + 1);
            mn[1] = 'n';
            strcpy(mn + 2, suffix.data());
            break;
        }
    if (mn[0] == 'f') {
        struct Row {
            const char *n;
            uint8_t op, d;
        };
        static const auto fm = std::to_array<Row>({
            {.n = "fldt", .op = 0xdb, .d = 5},
            {.n = "fstpt", .op = 0xdb, .d = 7},
            {.n = "fldl", .op = 0xdd, .d = 0},
            {.n = "flds", .op = 0xd9, .d = 0},
            {.n = "fstpl", .op = 0xdd, .d = 3},
            {.n = "fstps", .op = 0xd9, .d = 3},
            {.n = "fstl", .op = 0xdd, .d = 2},
            {.n = "fsts", .op = 0xd9, .d = 2},
            {.n = "fildll", .op = 0xdf, .d = 5},
            {.n = "fildq", .op = 0xdf, .d = 5},
            {.n = "fildl", .op = 0xdb, .d = 0},
            {.n = "filds", .op = 0xdf, .d = 0},
            {.n = "fistpll", .op = 0xdf, .d = 7},
            {.n = "fistpq", .op = 0xdf, .d = 7},
            {.n = "fistpl", .op = 0xdb, .d = 3},
            {.n = "fistps", .op = 0xdf, .d = 3},
            {.n = "fnstcw", .op = 0xd9, .d = 7},
            {.n = "fnstcww", .op = 0xd9, .d = 7},
            {.n = "fldcw", .op = 0xd9, .d = 5},
            {.n = "fldcww", .op = 0xd9, .d = 5},
            {.n = "fisttpll", .op = 0xdd, .d = 1},
            {.n = "fadds", .op = 0xd8, .d = 0},
            {.n = "faddl", .op = 0xdc, .d = 0},
            {.n = "fmuls", .op = 0xd8, .d = 1},
            {.n = "fmull", .op = 0xdc, .d = 1},
            {.n = "fsubs", .op = 0xd8, .d = 4},
            {.n = "fsubl", .op = 0xdc, .d = 4},
            {.n = "fdivs", .op = 0xd8, .d = 6},
            {.n = "fdivl", .op = 0xdc, .d = 6},
            {.n = "fnstsw", .op = 0xdd, .d = 7},
            {.n = "fnstsww", .op = 0xdd, .d = 7},
        });

        if (nops == 1 && as::x64_is_general(&o[0], 2) && o[0].reg == 0 &&
            (!strcmp(mn, "fnstsw") || !strcmp(mn, "fnstsww")))
            return as::x64_x87r(a, 0xdf, 0xe0, 0); /* %ax */
        if (nops == 1 && o[0].kind != as::XkReg) {
            if (o[0].kind == as::XkExpr)
                o[0].kind = as::XkMem;
            if (!strcmp(mn, "fstenv")) {
                if (as::x64_raw(a, common::text_bytes("\x9b"), 1))
                    return -1;
                return as::x64_x87m(a, 0xd9, 6, &o[0]);
            }
            for (auto entry : fm)
                if (!strcmp(mn, entry.n))
                    return as::x64_x87m(a, entry.op, entry.d, &o[0]);
        }
        struct OneRegister {
            const char *n;
            uint8_t op, base;
        };
        static constexpr auto one = std::to_array<OneRegister>({
            {.n = "fcom", .op = 0xd8, .base = 0xd0},
            {.n = "fcomp", .op = 0xd8, .base = 0xd8},
            {.n = "fucom", .op = 0xdd, .base = 0xe0},
            {.n = "fucomp", .op = 0xdd, .base = 0xe8},
            {.n = "ffree", .op = 0xdd, .base = 0xc0},
        });
        /* an instruction on two registers has %st as one of them */
        if (nops == 2 && (!x64_is_stack(&o[0]) || !x64_is_stack(&o[1]) ||
                          (o[0].reg && o[1].reg)))
            return as::x64_operands_refused(a);
        if (nops && x64_is_stack(&o[0])) {
            int i = o[0].reg, both = i;

            if (nops == 2)
                both |= o[1].reg;
            if (!strcmp(mn, "fstp") && nops == 1)
                return as::x64_x87r(a, 0xdd, 0xd8, i);
            if (!strcmp(mn, "fst") && nops == 1)
                return as::x64_x87r(a, 0xdd, 0xd0, i);
            if (!strcmp(mn, "fld") && nops == 1)
                return as::x64_x87r(a, 0xd9, 0xc0, i);
            if (!strcmp(mn, "fxch") && nops == 1)
                return as::x64_x87r(a, 0xd9, 0xc8, i);
            if (nops == 1)
                for (auto entry : one)
                    if (!strcmp(mn, entry.n))
                        return as::x64_x87r(a, entry.op, entry.base, i);
            if (!strcmp(mn, "fucomip") || !strcmp(mn, "fucomi") ||
                !strcmp(mn, "fcomip") || !strcmp(mn, "fcomi") ||
                !strcmp(mn, "fucompi") || !strcmp(mn, "fcompi")) {
                if (nops == 2 && o[1].reg)
                    return as::x64_operands_refused(a);
                int u = mn[1] == 'u', pop = strchr(mn + 4, 'p') != nullptr;

                int selected = 0;
                if (pop) {
                    selected = 0xdf;
                } else {
                    selected = 0xdb;
                }
                int base_2 = 0;
                if (u) {
                    base_2 = 0xe8;
                } else {
                    base_2 = 0xf0;
                }
                return as::x64_x87r(a, selected, base_2, i);
            }
            {
                /* faddp %st, %st(i) ... (AT&T keeps the swapped fsub/fdiv names) */
                struct Row {
                    const char *n;
                    uint8_t op, base;
                };
                static const auto fp2 = std::to_array<Row>({
                    {.n = "faddp", .op = 0xde, .base = 0xc0},
                    {.n = "fmulp", .op = 0xde, .base = 0xc8},
                    {.n = "fsubp", .op = 0xde, .base = 0xe0},
                    {.n = "fsubrp", .op = 0xde, .base = 0xe8},
                    {.n = "fdivp", .op = 0xde, .base = 0xf0},
                    {.n = "fdivrp", .op = 0xde, .base = 0xf8},
                });

                for (auto entry : fp2)
                    if (!strcmp(mn, entry.n))
                        return as::x64_x87r(a, entry.op, entry.base, both);
            }
        }
    }
    return as::X64Next;
}

int x64_i_x87ar(as::Context *a, char *mn, as::XOp *o, int nops)
{
    std::array<char, 32> stem;
    int sz = 0, cc = 0;

    (void)a, (void)mn, (void)o, (void)nops, (void)stem, (void)sz, (void)cc;
    /* ---- x87 arithmetic with st registers and integer memory, fcmov ---- */
    if (mn[0] == 'f') {
        static std::array<const char *const, 4> ar = {"fadd", "fmul", "fsub",
                                                      "fdiv"};
        static std::array<const uint8_t, 4> base0 = {0xc0, 0xc8, 0xe0,
                                                     0xf0}; /* op %st(i), %st */

        for (int k = 0; k < 4; k++) {
            size_t l = strlen(ar[static_cast<size_t>(k)]);

            if (!strncmp(mn, ar[static_cast<size_t>(k)], l) && mn[l] == 'r' &&
                !mn[l + 1] && nops && x64_is_stack(&o[0])) {
                /* fsubr/fdivr %st(i), %st and %st, %st(i) */
                if (nops == 1 || o[1].reg == 0)
                    return as::x64_x87r(
                        a, 0xd8, base0[static_cast<size_t>(k)] + 8, o[0].reg);
                return as::x64_x87r(a, 0xdc, base0[static_cast<size_t>(k)] + 8,
                                    o[1].reg);
            }
            if (!strcmp(mn, ar[static_cast<size_t>(k)]) && nops == 2 &&
                o[0].kind == as::XkReg && o[0].cls == as::XrSt &&
                o[1].cls == as::XrSt) {
                if (o[1].reg == 0)
                    return as::x64_x87r(a, 0xd8, base0[static_cast<size_t>(k)],
                                        o[0].reg);
                return as::x64_x87r(a, 0xdc, base0[static_cast<size_t>(k)],
                                    o[1].reg);
            }
            if (!strcmp(mn, ar[static_cast<size_t>(k)]) && nops == 1 &&
                o[0].kind == as::XkReg && o[0].cls == as::XrSt)
                return as::x64_x87r(a, 0xd8, base0[static_cast<size_t>(k)],
                                    o[0].reg);
        }
        {
            struct Row {
                const char *n;
                uint8_t op, d;
            };
            static const auto im = std::to_array<Row>({
                {.n = "fiaddl", .op = 0xda, .d = 0},
                {.n = "fimull", .op = 0xda, .d = 1},
                {.n = "fisubl", .op = 0xda, .d = 4},
                {.n = "fisubrl", .op = 0xda, .d = 5},
                {.n = "fidivl", .op = 0xda, .d = 6},
                {.n = "fidivrl", .op = 0xda, .d = 7},
                {.n = "fiadds", .op = 0xde, .d = 0},
                {.n = "fimuls", .op = 0xde, .d = 1},
                {.n = "fisubs", .op = 0xde, .d = 4},
                {.n = "fidivs", .op = 0xde, .d = 6},
                {.n = "fisubrs", .op = 0xde, .d = 5},
                {.n = "fidivrs", .op = 0xde, .d = 7},
                {.n = "ficoms", .op = 0xde, .d = 2},
                {.n = "ficoml", .op = 0xda, .d = 2},
                {.n = "ficomps", .op = 0xde, .d = 3},
                {.n = "ficompl", .op = 0xda, .d = 3},
                {.n = "fists", .op = 0xdf, .d = 2},
                {.n = "fistl", .op = 0xdb, .d = 2},
                {.n = "fbld", .op = 0xdf, .d = 4},
                {.n = "fbstp", .op = 0xdf, .d = 6},
                {.n = "fsubrs", .op = 0xd8, .d = 5},
                {.n = "fsubrl", .op = 0xdc, .d = 5},
                {.n = "fdivrs", .op = 0xd8, .d = 7},
                {.n = "fdivrl", .op = 0xdc, .d = 7},
                {.n = "fcoms", .op = 0xd8, .d = 2},
                {.n = "fcoml", .op = 0xdc, .d = 2},
                {.n = "fcomps", .op = 0xd8, .d = 3},
                {.n = "fcompl", .op = 0xdc, .d = 3},
                {.n = "fisttpl", .op = 0xdb, .d = 1},
                {.n = "fisttps", .op = 0xdf, .d = 1},
                {.n = "fnstenv", .op = 0xd9, .d = 6},
                {.n = "fldenv", .op = 0xd9, .d = 4},
            });

            if (nops == 1 && o[0].kind != as::XkReg) {
                if (o[0].kind == as::XkExpr)
                    o[0].kind = as::XkMem;
                for (auto entry : im)
                    if (!strcmp(mn, entry.n))
                        return as::x64_x87m(a, entry.op, entry.d, &o[0]);
            }
        }
        if (!strncmp(mn, "fcmov", 5) && nops == 2 && !o[1].reg) {
            struct Row {
                const char *n;
                uint8_t op, base;
            };
            static const auto cm = std::to_array<Row>({
                {.n = "b", .op = 0xda, .base = 0xc0},
                {.n = "e", .op = 0xda, .base = 0xc8},
                {.n = "be", .op = 0xda, .base = 0xd0},
                {.n = "u", .op = 0xda, .base = 0xd8},
                {.n = "nb", .op = 0xdb, .base = 0xc0},
                {.n = "ne", .op = 0xdb, .base = 0xc8},
                {.n = "nbe", .op = 0xdb, .base = 0xd0},
                {.n = "nu", .op = 0xdb, .base = 0xd8},
            });

            for (auto entry : cm)
                if (!strcmp(mn + 5, entry.n))
                    return as::x64_x87r(a, entry.op, entry.base, o[0].reg);
        }
    }
    return as::X64Next;
}

} // namespace as

} // extern "C++"
