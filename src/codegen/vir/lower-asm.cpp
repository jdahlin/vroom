/* The walker's lowering interface for inline assembly with operands (arm64
   and x86-64): an asm instruction whose operands the builder fixes to
   registers (SPEC-vir.md 8.6, 15.10; the descriptors in builder.cppm) */
module;

#include <array>
#include <bit>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"
#include "port/stack-guard.h"

module codegen;

import :internal;
import :walk;
import :x64;
import :builder;

extern "C++" {

namespace codegen
{

/* the operands as VIR holds them (SPEC-vir.md 8.6): the counts, the outputs' descriptors,
   each input's descriptor and value, the clobbers.  words has the descriptors, values the
   inputs' count and values */
uint32_t virbuild_asm_operands_append(CodegenContext *e, const uint32_t *words,
                                      const uint32_t *values)
{
    uint32_t outputs = words[0], inputs = words[1];
    uint32_t o = virbuild_extra_append(e, words, 2 + outputs);

    for (uint32_t k = 0; k < inputs; k++) {
        std::array<uint32_t, 2> pair = {words[2 + outputs + k], values[1 + k]};

        virbuild_extra_append(e, pair.data(), 2);
    }
    virbuild_extra_append(e, words + 2 + outputs + inputs, 2);
    return o;
}

namespace
{

/* the function falls back: inline assembly, and what of it (-fvir-stats) */
[[noreturn]] void asm_fail(CodegenContext *e, const char *why)
{
    snprintf(e->vir_builder->failure_detail,
             sizeof e->vir_builder->failure_detail, "%s", why);
    virbuild_fail(e, virbuild_failure(VirbuildFailureInlineAssembly));
}

/* an operand as the builder plans it */
struct AsmPlan {
    uint32_t kind;   /* A64_ASM_OPERAND_* */
    uint8_t reg;     /* the VIR register byte, VIR_REGISTER_NONE none */
    uint8_t first;   /* arm64's "Uci" and "Ucj": the first of the four registers
                      it may be in, 0 any */
    uint32_t value;  /* inputs: the value */
    vir::Type type;  /* register outputs: the VIR type */
    bool inout;      /* an output also read ("+") */
    bool early;      /* an early-clobber output ("&") */
    bool has_lvalue; /* register outputs: lvalue holds where it goes */
    CodegenLvalue lvalue;
    cc::AstQualifiedType ast_type;
    int64_t slot;          /* asm goto: the slot the register goes through */
    uint32_t slot_address; /* ... its address, in register slot_reg */
    uint8_t slot_reg;
    int lane; /* vector outputs and inputs: the lane's bytes (0: a scalar) */
    bool low; /* ... v0-v7 only ("x", "y") */
    bool raw; /* a register operand of a float or record type: its bytes */
    int tied; /* a pair input: the output whose registers it is in, -1 none */
    uint32_t bits; /* more descriptor bits (an SVE operand's) */
};

/* the target's constraint letters: a general register, memory, a vector
   register, an immediate */
struct AsmLetters {
    const char *reg, *mem, *vector, *immediate;
};

AsmLetters asm_letters(bool x64)
{
    if (x64)
        return {
            .reg = "rqRQgabcdSDAp",
            .mem = "mogV",
            .vector =
                "xvy", /* ("y": an MMX register; an 8-byte vector lives in an xmm register here) */
            .immediate = "inIJKLMNOeZsg"};
    return {.reg = "rpg",
            .mem = "mQog",
            .vector = "wxy",
            .immediate = "iInJKLMNsgS"};
}

/* x86-64: the register a constraint letter fixes (a b c d S D), -1 none */
int asm_fixed_letter(bool x64, const char *cs)
{
    static const struct {
        char letter;
        uint8_t reg;
    } fixed[] = {
        {.letter = 'a', .reg = Rax}, {.letter = 'b', .reg = Rbx},
        {.letter = 'c', .reg = Rcx}, {.letter = 'd', .reg = Rdx},
        {.letter = 'S', .reg = Rsi}, {.letter = 'D', .reg = Rdi},
        {.letter = 'A', .reg = Rax}}; /* ("A": rax for 8 bytes or less, as clang) */

    if (!x64)
        return -1;
    for (const char *p = cs; *p; p++)
        for (const auto &f : fixed)
            if (*p == f.letter)
                return f.reg;
    return -1;
}

/* an SVE operand (arm64): the address of the value of type t, in a z or p
   register the lowering loads (read) and stores (written) */
void asm_sve_plan(CodegenContext *e, AsmPlan *o, uint32_t address, bool read,
                  bool written)
{
    o->kind = A64AsmOperandSve;
    o->value = address;
    o->reg = vir::VirRegisterNone;
    if (codegen_type_is_sve_predicate(e->compile_context, o->ast_type))
        o->bits |= VIR_ASM_SVE_PREDICATE;
    if (read)
        o->bits |= VIR_ASM_SVE_READ;
    if (written)
        o->bits |= VIR_ASM_INOUT;
}

/* x86-64: an x87 operand ("t", "u") at address, in st(1) when st1 */
void asm_x87_plan(CodegenContext *e, AsmPlan *o, uint32_t address, bool st1,
                  bool read, bool written)
{
    uint64_t size = codegen_type_size(e->compile_context, o->ast_type);

    o->kind = A64AsmOperandX87;
    o->value = address;
    o->reg = vir::VirRegisterNone;
    if (size > 8)
        size = 10;
    o->bits |= static_cast<uint32_t>(size) << 27;
    if (st1)
        o->bits |= VIR_ASM_X87_ST1;
    if (read)
        o->bits |= VIR_ASM_SVE_READ;
    if (written)
        o->bits |= VIR_ASM_INOUT;
}

/* an "f" input (any x87 register, clang's): st(0) when no other input takes
   it, else st(1) (*st1); true for st(0), where it stays below an output.
   Inputs after i that name "t" or "u" are seen too; an output in st(1) is
   not taken with one */
bool asm_x87_free_place(CodegenContext *e, const AstAsmStatement *a,
                        const AsmPlan *plan, uint32_t i, bool *st1)
{
    cc::Unit *c = e->compile_context;
    std::array<bool, 2> used = {false, false};

    for (uint32_t k = 0; k < a->nout + a->nin; k++) {
        if (k == i)
            continue;
        if (k < i && plan[k].kind == A64AsmOperandX87) {
            bool upper = (plan[k].bits & VIR_ASM_X87_ST1) != 0;
            if (k < a->nout && upper)
                asm_fail(e, "an \"f\" input with an output in st(1)");
            if (k >= a->nout)
                used[upper] = true;
            continue;
        }
        const char *cs = c->strs[a->ops[k].constraint - 1].s;
        if (k >= a->nout && strchr(cs, 't'))
            used[0] = true;
        if (k >= a->nout && strchr(cs, 'u'))
            used[1] = true;
    }
    if (!used[0]) {
        *st1 = false;
        return true;
    }
    if (used[1])
        asm_fail(e, "a third x87 input");
    *st1 = true;
    return false;
}

/* a 16-byte operand in two general registers, through its address: on
   x86-64 an "A" one in rdx:rax (clang's), on arm64 an __int128 "r" one in
   two consecutive registers, %H the second (GCC's, as the direct emitter) */
bool asm_is_pair(CodegenContext *e, const char *cs, uint32_t en)
{
    cc::Unit *c = e->compile_context;

    if (target_is_x64(c))
        return strchr(cs, 'A') && codegen_type_size(c, ast_node(c, en)->ty) > 8;
    return strpbrk(cs, "rg") && codegen_type_is_wide(c, ast_node(c, en)->ty);
}

/* arm64: two consecutive free general registers for a pair, the first */
uint8_t asm_register_pair_take(CodegenContext *e, uint32_t *used)
{
    for (int r = 0; r < 28; r += 2)
        if ((r < 16 || r > 18) && !(*used >> r & 3)) {
            *used |= 3u << r;
            return static_cast<uint8_t>(r);
        }
    asm_fail(e, "out of general register pairs");
}

/* an expression the builder can take the address of */
bool asm_is_lvalue(cc::Unit *c, uint32_t en)
{
    return ast_node(c, en)->op == cc::AstNodeKind::Variable ||
           ast_node(c, en)->op == cc::AstNodeKind::Index ||
           ast_node(c, en)->op == cc::AstNodeKind::Member ||
           ast_node(c, en)->op == cc::AstNodeKind::Dereference;
}

/* x86-64: the address of an x87 input's value: an lvalue's own, else a
   float's or double's stored to a slot */
uint32_t asm_x87_address(CodegenContext *e, uint32_t en)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType t = ast_node(c, en)->ty;
    CodegenLvalue l{};

    if (codegen_type_size(c, t) > 8 &&
        ast_node(c, en)->op == cc::AstNodeKind::FloatNumber) {
        /* a long double constant: its x87 bytes in a slot */
        U128 q = 0;
        std::array<uint8_t, 10> bytes;
        std::array<uint64_t, 2> image = {0, 0};

        memcpy(&q, &c->fpool[ast_node(c, en)->a + 1], sizeof q);
        common::softfloat_to_x87(q, bytes.data());
        memcpy(image.data(), bytes.data(), sizeof bytes);
        l = {.kind = CodegenLvalueFrame,
             .align = 16,
             .offset = virbuild_walk_slot_permanent(e, 16, 16)};
        for (int k = 0; k < 2; k++) {
            CodegenLvalue half = l;
            int r = virbuild_treg(e);

            codegen_lvalue_advance(&half, static_cast<uint64_t>(8 * k));
            virbuild_register_write(
                e, r,
                virbuild_constant_integer(
                    e, vir::Type::I64,
                    static_cast<int64_t>(image[static_cast<size_t>(k)])));
            virbuild_store(e, r, &half, 8);
            virbuild_tfree(e, r);
        }
    } else if (codegen_type_size(c, t) > 8) {
        if (!asm_is_lvalue(c, en))
            asm_fail(e, "an x87 input of a long double value");
        l = virbuild_walk_lvalue_emit(e, en);
    } else {
        CodegenValue v = virbuild_walk_value_emit(e, en);
        int r = virbuild_walk_value_to_register(e, &v);
        l = {.kind = CodegenLvalueFrame,
             .align = 8,
             .offset = virbuild_walk_slot_permanent(e, 8, 8)};
        virbuild_walk_lvalue_store_register(e, &l, t, r);
        virbuild_tfree(e, r);
    }
    int r = virbuild_laddr(e, &l);
    uint32_t x = virbuild_register_read(e, r, vir::Type::Ptr);
    virbuild_tfree(e, r);
    return x;
}

/* an output whose value is the instruction's result (or a proj's) */
bool asm_is_result(const AsmPlan *o)
{
    return o->kind == A64AsmOperandRegister ||
           o->kind == A64AsmOperandVectorRegister;
}

/* result value v stored into output o's lvalue */
void asm_output_store(CodegenContext *e, const AsmPlan *o, uint32_t v)
{
    if (o->lane) {
        virbuild_vector_store(e, v, o->type, &o->lvalue);
        return;
    }
    int name = 0;
    /* (a char's, a short's or a half's bits are an i32 to the walker) */
    const bool narrow = o->type == vir::Type::F32 &&
                        codegen_type_size(e->compile_context, o->ast_type) < 4;
    if (narrow)
        v = virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::I32, 0, v, 0,
                                 0);
    if (o->kind == A64AsmOperandVectorRegister && !narrow)
        name = virbuild_ftreg(e);
    else
        name = virbuild_treg(e);
    virbuild_register_write(e, name, v);
    if (o->raw)
        virbuild_store(e, name, &o->lvalue,
                       static_cast<int>(
                           codegen_type_size(e->compile_context, o->ast_type)));
    else
        virbuild_walk_lvalue_store_register(e, &o->lvalue, o->ast_type, name);
    virbuild_tfree(e, name);
}

/* the number of the register `name` (with or without %) of the file
   `prefix`, of `count` registers */
std::optional<uint32_t>
asm_numbered_register(const char *name, const char *prefix, uint32_t count)
{
    if (*name == '%')
        name++;
    const size_t length = strlen(prefix);
    if (strncmp(name, prefix, length) != 0)
        return std::nullopt;
    const char *digits = name + length;
    uint32_t number = 0;
    if (!*digits || (*digits == '0' && digits[1]))
        return std::nullopt;
    for (const char *digit = digits; *digit; digit++) {
        if (*digit < '0' || *digit > '9')
            return std::nullopt;
        number = number * 10 + static_cast<uint32_t>(*digit - '0');
        if (number >= count)
            return std::nullopt;
    }
    return number;
}

/* the general register a clobber names (x0-x30, w0-w30, fp, lr), -1 none;
   *bad when it names sp.  x18 is left as clang leaves it; lr makes the frame
   save it (the record of the asm writes it); fp as clang: a function that
   needs no frame record saves it as a callee-saved register
   (a64_vir_function_lower) */
int asm_clobber_integer(const char *s, bool *bad)
{
    if ((s[0] == 'x' || s[0] == 'w') && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r > 30) {
            /* (no index: the callers shift by it) */
            *bad = true;
            return -1;
        }
        return r;
    }
    if (!strcmp(s, "fp"))
        return 29;
    if (!strcmp(s, "lr"))
        return 30;
    if (!strcmp(s, "sp"))
        *bad = true;
    return -1;
}

/* whether a clobber names a register no value of VIR's is in: SVE's
   predicates, SME's arrays */
bool asm_clobber_is_unused(const char *s)
{
    for (const char *file : {"p", "pn"})
        if (asm_numbered_register(s, file, 16))
            return true;
    return !strcmp(s, "za") || !strcmp(s, "zt0") || !strcmp(s, "ffr");
}

/* the vector register a clobber names (v0-v31 and its other names), -1
   none (d8-d15: the lowering saves them, a64_vir_function_lower) */
int asm_clobber_float(const char *s, bool *bad)
{
    if (s[0] && strchr("vqdshbz", s[0]) && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r > 31) {
            /* (no index: the callers shift by it) */
            *bad = true;
            return -1;
        }
        return r;
    }
    return -1;
}

/* the letters "X" (any operand) stands for with operand k of the statement:
   the place clang gives a value of its type */
const char *asm_any_letters(CodegenContext *e, const AstAsmStatement *a,
                            uint32_t k)
{
    cc::Unit *c = e->compile_context;
    uint32_t en = a->ops[k].expr;
    cc::AstQualifiedType t = ast_node(c, en)->ty;
    uint64_t size = codegen_type_size(c, t);

    if (codegen_type_is_vector(c, t) || codegen_type_is_float(c, t)) {
        const bool vector = codegen_type_is_vector(c, t);
        if (!target_is_x64(c))
            return "w";
        if ((vector && size == 16) || (!vector && size <= 8))
            return "x";
        return "m"; /* (an x87 value, a vector of another size) */
    }
    if (codegen_type_is_pointer(c, t)) {
        /* (a function's name, an object's address in a register) */
        if (k >= a->nout && codegen_type_is_function(c, ast_type(c, t)->base))
            return "ri";
        return "r";
    }
    if (!codegen_type_is_integer(c, t) || size > 8)
        return "m";
    if (k >= a->nout)
        return "ri";
    return "r";
}

/* arm64: the first of the four registers "Uci" (w8-w11) and "Ucj" (w12-w15)
   stand for, 0 for another constraint */
uint8_t asm_register_group(const char *constraint)
{
    if (strstr(constraint, "Uci"))
        return 8;
    if (strstr(constraint, "Ucj"))
        return 12;
    return 0;
}

/* the vector register a local register variable (register double x asm("d9"))
   is bound to, -1 none */
int asm_vector_register_variable(CodegenContext *e, uint32_t en)
{
    cc::Unit *c = e->compile_context;

    if (ast_node(c, en)->op != cc::AstNodeKind::Variable ||
        !codegen_symbol_is_local_variable(c, ast_node(c, en)->a))
        return -1;
    const Attrs *at = codegen_symbol_attributes(c, ast_node(c, en)->a);
    if (SymbolInfo::of(c, ast_node(c, en)->a, false).storage !=
            cc::AstStorageClass::Register ||
        !at->asmname)
        return -1;
    vir::Target target = vir::Target::A64Linux;
    if (target_is_x64(c))
        target = vir::Target::X8664linux;
    if (auto number =
            gen::asm_vector_register(target, c->strs[at->asmname - 1].s))
        return static_cast<int>(*number);
    return -1;
}

/* whether the constraint has one of `letters` as a letter: not in the name of
   a matching constraint, a flag's condition or a comment */
bool asm_constraint_has(const char *written, const char *letters)
{
    for (const char *p = written; *p; p++) {
        if (*p == '[')
            p += strcspn(p, "]");
        else if (*p == '#' || *p == '@')
            p += strcspn(p, ",");
        else if (strchr(letters, *p))
            return true;
        if (!*p)
            break;
    }
    return false;
}

/* the letter of the file of registers the variable of operand k is bound to,
   where a register satisfies its constraint: the variable's register is the
   operand's whatever file the constraint asks for ([impl.clang]:
   addVariableConstraints); 0 none, or the constraint's own file */
char asm_bound_letter(CodegenContext *e, const AstAsmStatement *a, uint32_t k)
{
    cc::Unit *c = e->compile_context;
    const char *written = c->strs[a->ops[k].constraint - 1].s;
    const uint32_t en = a->ops[k].expr;
    const bool x64 = target_is_x64(c);

    if (asm_vector_register_variable(e, en) >= 0) {
        if (!asm_constraint_has(written, "rgqRXabcdSDA"))
            return 0;
        if (x64)
            return 'x';
        return 'w';
    }
    if (ast_node(c, en)->op != cc::AstNodeKind::Variable ||
        !codegen_symbol_is_local_variable(c, ast_node(c, en)->a) ||
        SymbolInfo::of(c, ast_node(c, en)->a, false).storage !=
            cc::AstStorageClass::Register ||
        !codegen_symbol_attributes(c, ast_node(c, en)->a)->asmname ||
        !asm_constraint_has(written, "wxyv"))
        return 0;
    return 'r';
}

/* the statement's constraints with one spelling per meaning: a matching
   constraint "[name]" is its output's number, a flag output ("=@cc<cond>",
   which the lowering sets from the condition) a register, "X" the letters of
   its operand's type, x86-64's "Yz" and the like a letter of the same class.  Those that change are written to buffer, which has
   three characters for each one of theirs and one more per constraint */
void asm_constraints_normalize(CodegenContext *e, const AstAsmStatement *a,
                               const char **cons, char *buffer)
{
    cc::Unit *c = e->compile_context;

    for (uint32_t i = 0; i < a->nout + a->nin; i++) {
        const char *written = c->strs[a->ops[i].constraint - 1].s;

        cons[i] = written;
        if (!target_is_x64(c) && strstr(written, "Up") &&
            !codegen_type_is_sve(c, ast_node(c, a->ops[i].expr)->ty))
            asm_fail(e, "a predicate register operand of this type");
        const char bound = asm_bound_letter(e, a, i);
        /* (WebAssembly's "r" is a local of the operand's own type) */
        if (target_is_wasm(c) && strchr(written, 'r') &&
            codegen_type_is_float(c, ast_node(c, a->ops[i].expr)->ty)) {
            char *at = buffer;
            for (const char *p = written; *p; p++) {
                char letter = *p;
                if (letter == 'r')
                    letter = 'w';
                *at++ = letter;
            }
            *at = 0;
            cons[i] = buffer;
            buffer = at + 1;
            continue;
        }
        if (!bound && !strpbrk(written, "[@XY#"))
            continue;
        char *made = buffer;
        size_t n = 0;
        if (bound) {
            for (const char *p = written; *p; p++)
                if (strchr("=+&", *p))
                    made[n++] = *p;
            made[n++] = bound;
            made[n] = 0;
            cons[i] = made;
            buffer += n + 1;
            continue;
        }
        buffer += 3 * strlen(written) + 1;
        for (const char *p = written; *p; p++) {
            if (*p == 'Y' && target_is_x64(c)) {
                /* ("Yz" is xmm0: asm_vector_register_fixed; Ym is an MMX
                   register, Yk a mask, the others any xmm) */
                p++;
                if (*p == 'm')
                    made[n++] = 'y';
                else if (*p != 'k')
                    made[n++] = 'x';
            } else if (*p == '#') {
                /* (a comment, up to the next alternative) */
                p += strcspn(p, ",") - 1;
            } else if (*p == '@') {
                made[n++] = 'r';
                p += strcspn(p, ",") - 1;
            } else if (*p == 'X') {
                for (const char *l = asm_any_letters(e, a, i); *l; l++)
                    made[n++] = *l;
            } else if (*p == '[') {
                size_t length = strcspn(p + 1, "]");
                for (uint32_t k = 0; k < a->nout; k++) {
                    const port::Vident &name =
                        port::intern_ents[a->ops[k].name];
                    if (a->ops[k].name && name.len == length &&
                        !memcmp(name.s, p + 1, length))
                        n +=
                            static_cast<size_t>(snprintf(made + n, 4, "%u", k));
                }
                p += length + 1;
            } else {
                made[n++] = *p;
            }
        }
        made[n] = 0;
        cons[i] = made;
    }
}

/* x86-64: each operand's constraint (cons[i]) in the first of the
   statement's alternatives whose fixed registers (a b c d S D) do not
   collide, as x64_asm picks it; written: them with all alternatives */
void asm_alternative_choose(CodegenContext *e, const AstAsmStatement *a,
                            const char *const *written, const char **cons,
                            char *buffer)
{
    cc::Unit *c = e->compile_context;
    uint32_t nops = a->nout + a->nin;
    unsigned alternatives = 1;

    for (uint32_t i = 0; i < nops; i++) {
        unsigned count = 1;
        for (const char *p = written[i]; *p; p++)
            count += *p == ',';
        common::keep_max(alternatives, count);
    }
    for (unsigned alt = 0; alt < alternatives; alt++) {
        bool valid = true;
        char *start = buffer;
        uint32_t occupied = 0, early = 0;

        for (uint32_t clobber : a->clobbers_range()) {
            int r = x64_asm_register_lookup(c->strs[clobber - 1].s);
            if (r >= 0 && r < 32)
                occupied |= 1u << r;
        }
        for (uint32_t i = 0; i < nops && valid; i++) {
            const char *original = written[i];
            const char *cs = original;

            for (unsigned k = 0; k < alt && cs; k++) {
                cs = strchr(cs, ',');
                if (cs)
                    cs++;
            }
            if (!cs) {
                valid = false;
                break;
            }
            size_t len = strcspn(cs, ",");
            char *copy = buffer;
            buffer += len + 2;
            copy[0] = ' ';
            if (i < a->nout)
                copy[0] = original[0];
            memcpy(copy + 1, cs, len);
            copy[len + 1] = 0;
            cons[i] = copy;
            /* (an input in memory only that is no lvalue, a constant: the
               next alternative, if there is one) */
            if (i >= a->nout && alt + 1 < alternatives &&
                strpbrk(copy + 1, "mo") && !strpbrk(copy + 1, "rgqQxXinI") &&
                !asm_is_lvalue(c, a->ops[i].expr)) {
                valid = false;
                break;
            }
            int r = asm_fixed_letter(true, copy);
            if (r >= 0) {
                if ((occupied | early) >> r & 1)
                    valid = false;
                if (i < a->nout && strchr(copy, '&'))
                    early |= 1u << r;
                if (i >= a->nout)
                    occupied |= 1u << r;
            }
        }
        if (valid)
            return;
        buffer = start;
    }
    asm_fail(e, "no x86-64 constraint alternative");
}

/* an x86-64 clobber: into *integer or *vector, *bad when it names one the
   function cannot give up (rsp, rbp) or no register the builder knows */
void asm_clobber_x64(const char *s, uint32_t *integer, uint32_t *vector,
                     bool *bad)
{
    static const auto ignored = std::to_array<const char *const>(
        {"memory", "cc", "flags", "dirflag", "fpsr", "unwind"});
    int r = x64_asm_register_lookup(s);

    if (r >= Xmm0) {
        *vector |= 1u << (r - Xmm0);
        return;
    }
    if (r == Rsp || r == Rbp) {
        *bad = true;
        return;
    }
    if (r >= 0) {
        *integer |= 1u << r;
        return;
    }
    for (const char *name : ignored)
        if (!strcmp(s, name))
            return;
    if (!strncmp(s, "st", 2)) /* (the x87 stack: x64_vir_asm_lower reads it) */
        return;
    for (const char *width : {"xmm", "ymm", "zmm"})
        if (auto number = asm_numbered_register(s, width, 32)) {
            *vector |= 1u << *number;
            return;
        }
    /* nothing here keeps a value in an MMX register ("y" operands are in xmm
       registers), a mask register or a tile */
    for (const char *file : {"mm", "k", "tmm"})
        if (asm_numbered_register(s, file, 8))
            return;
    *bad = true;
}

/* the VIR type of an integer or pointer operand of type t, Type::Void if
   the builder does not take it in a general register */
vir::Type asm_integer_type(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);

    if (codegen_type_is_pointer(c, t))
        return vir::Type::Ptr;
    if (!codegen_type_is_integer(c, t) || codegen_type_is_bitint(c, t) ||
        size == 0 || size > 8)
        return vir::Type::Void;
    if (size == 8)
        return vir::Type::I64;
    return vir::Type::I32;
}

/* the scalar that an integer or pointer of type t is */
gen::Scalar asm_scalar(CodegenContext *e, cc::AstQualifiedType t)
{
    using gen::Scalar;
    cc::Unit *c = e->compile_context;
    if (codegen_type_is_pointer(c, t))
        return Scalar::Ptr;
    if (ast_type_kind(c, t) == cc::AstTypeKind::Bool)
        return Scalar::Bool;
    switch (codegen_type_size(c, t)) {
    case 1:
        return Scalar::I8;
    case 2:
        return Scalar::I16;
    case 4:
        return Scalar::I32;
    default:
        return Scalar::I64;
    }
}

/* a float or a record of 1, 2, 4 or 8 bytes in a general register ("r":
   its bytes, as clang): the integer type of its register, else
   Type::Void */
vir::Type asm_raw_type(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);

    if (!codegen_type_is_float(c, t) && !codegen_type_is_record_like(c, t))
        return vir::Type::Void;
    if (size != 1 && size != 2 && size != 4 && size != 8)
        return vir::Type::Void;
    if (size == 8)
        return vir::Type::I64;
    return vir::Type::I32;
}

/* the VIR type of a floating-point or 16-byte vector operand of type t in a
   vector register ("w", "x", "y"), Type::Void if the builder does not
   take it; *lane its lane's bytes, 0 for a scalar (a vector is in memory) */
vir::Type asm_vector_type(CodegenContext *e, cc::AstQualifiedType t, int *lane)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);

    *lane = 0;
    if (codegen_type_is_sve(c, t))
        return vir::Type::Void;
    if (codegen_type_is_vector(c, t)) {
        if (size ==
            8) { /* (its 64 bits as an f64: VIR has no 64-bit vectors) */
            *lane = 8;
            return vir::Type::F64;
        }
        if (size != 16)
            return vir::Type::Void;
        return virbuild_vector_type(e, t, lane);
    }
    /* an integer's or a pointer's bits: on x86-64 of 4 or 8 bytes, as clang */
    vir::Type integer = asm_integer_type(e, t);
    if (integer != vir::Type::Void) {
        if (size < 4 && target_is_x64(c))
            return vir::Type::Void;
        if (integer == vir::Type::I32)
            return vir::Type::F32;
        return vir::Type::F64;
    }
    if (size == 16 && !target_is_x64(c) &&
        (codegen_type_is_wide(c, t) || codegen_type_is_float(c, t))) {
        *lane = 8; /* (an __int128's or a long double's 16 bytes) */
        return vir::Type::I64x2;
    }
    if (!codegen_type_is_float(c, t))
        return vir::Type::Void;
    /* (a half: its bits in the low 16; on x86-64 none, as clang) */
    if (size == 4 || (size == 2 && !target_is_x64(c)))
        return vir::Type::F32;
    if (size == 8)
        return vir::Type::F64;
    return vir::Type::Void;
}

/* the scalar v of type t as the vt of a vector register */
uint32_t asm_vector_scalar(CodegenContext *e, CodegenValue *v,
                           cc::AstQualifiedType t, vir::Type vt)
{
    cc::Unit *c = e->compile_context;
    if (!codegen_type_is_float(c, t) || codegen_type_size(c, t) != 2)
        return virbuild_walker_value_get(e, v, vt);
    /* (the walker's half is an i32) */
    const uint32_t bits = virbuild_walker_value_get(e, v, vir::Type::I32);
    return virbuild_insn_append(e, vir::Op::Bitcast, vt, 0, bits, 0, 0);
}

/* the value of operand expression en of vector type vt (a vector's from
   the address the walker gives) */
uint32_t asm_vector_value(CodegenContext *e, uint32_t en, vir::Type vt,
                          int lane)
{
    cc::Unit *c = e->compile_context;
    uint32_t x = 0;

    if (lane && !codegen_type_is_vector(c, ast_node(c, en)->ty)) {
        /* (an __int128 or a long double) */
        if (!asm_is_lvalue(c, en))
            asm_fail(e, "a 16-byte vector register input not an lvalue");
        CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
        int r = virbuild_laddr(e, &l);

        x = virbuild_vector_load(e, vt, lane, r, 0);
        virbuild_tfree(e, r);
        return x;
    }
    CodegenValue v = virbuild_walk_value_emit(e, en);
    if (v.kind == CodegenValueConstant)
        virbuild_walk_value_to_register(e, &v);
    if (lane) {
        int r = virbuild_walk_value_to_register(e, &v);

        x = virbuild_vector_load(e, vt, lane, r, 0);
        virbuild_tfree(e, r);
        return x;
    }
    x = asm_vector_scalar(e, &v, ast_node(c, en)->ty, vt);
    if (v.kind == CodegenValueRegister)
        virbuild_tfree(e, v.register_number);
    return x;
}

/* v, a value of type t (a record's or an __int128's is its address), as the
   integer type ty of a general register: the bytes of a record or a float,
   the low 4 or 8 of an __int128 */
uint32_t asm_register_value(CodegenContext *e, CodegenValue *v,
                            cc::AstQualifiedType t, vir::Type ty)
{
    cc::Unit *c = e->compile_context;
    const uint64_t size = codegen_type_size(c, t);
    const bool wide = size == 16 && codegen_type_is_integer(c, t);

    if (codegen_type_is_float(c, t)) {
        vir::Type ft = vir::Type::F64;
        if (size == 4)
            ft = vir::Type::F32;
        vir::Type raw = asm_raw_type(e, t);
        if (raw != ty)
            asm_fail(e, "a tied input of another size");
        if (size == 2) /* (the walker's half is an i32) */
            return virbuild_walker_value_get(e, v, ty);
        return virbuild_insn_append(e, vir::Op::Bitcast, raw, 0,
                                    virbuild_walker_value_get(e, v, ft), 0, 0);
    }
    if (!codegen_type_is_record_like(c, t) &&
        (!wide || v->kind == CodegenValueConstant))
        return virbuild_walker_value_get(e, v, ty);
    if (!wide && asm_raw_type(e, t) != ty)
        asm_fail(e, "a register input of this type");
    int address = virbuild_walk_value_to_register(e, v);
    CodegenLvalue at = {.kind = CodegenLvalueRegister,
                        .register_number = static_cast<uint8_t>(address)};
    int q = virbuild_treg(e);
    int bytes = 8;
    if (!wide)
        bytes = static_cast<int>(size);
    else if (ty == vir::Type::I32)
        bytes = 4; /* (an output of up to 4 bytes) */
    virbuild_load(e, q, &at, bytes, false);
    uint32_t x = virbuild_register_read(e, q, ty);
    virbuild_tfree(e, q);
    *v = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                     .register_number = static_cast<uint8_t>(address));
    return x;
}

/* the address of the 16 bytes of integer expression en in a slot of their
   own: an __int128 that is no lvalue, or a narrower integer tied to one (its
   high half is 0: clang and GCC leave it unspecified) */
uint32_t asm_wide_value_address(CodegenContext *e, uint32_t en)
{
    cc::Unit *c = e->compile_context;
    std::array<uint32_t, 2> words = {};

    if (!codegen_type_is_integer(c, ast_node(c, en)->ty))
        asm_fail(e, "a 16-byte register input not an lvalue");
    CodegenValue v = virbuild_walk_value_emit(e, en);
    if (codegen_type_size(c, ast_node(c, en)->ty) == 16) {
        virbuild_wide_unpack(e, v, words.data());
    } else {
        words[0] = virbuild_walker_value_get(e, &v, vir::Type::I64);
        words[1] = virbuild_constant_integer(e, vir::Type::I64, 0);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
    }
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_permanent(e, 16, 16)};
    CodegenLvalue half = at;
    for (uint32_t word : words) {
        int r = virbuild_treg(e);
        virbuild_register_write(e, r, word);
        virbuild_store(e, r, &half, 8);
        virbuild_tfree(e, r);
        half.offset += 8;
    }
    int r = virbuild_laddr(e, &at);
    uint32_t address = virbuild_register_read(e, r, vir::Type::Ptr);
    virbuild_tfree(e, r);
    return address;
}

/* the next free vector register for an operand: v16-v30, then v0-v7 (low:
   v0-v7 only, for "x" and "y"); a VIR register byte */
uint8_t asm_vector_register_take(CodegenContext *e, uint32_t *used, bool low)
{
    if (target_is_x64(e->compile_context)) { /* xmm0-xmm13 */
        for (uint8_t r = 0; r < 14; r++)
            if (!(*used >> r & 1)) {
                *used |= 1u << r;
                return vir::register_make(1, r);
            }
        asm_fail(e, "out of vector registers");
    }
    static const auto order = std::to_array<const uint8_t>(
        {16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
         28, 29, 30, 0,  1,  2,  3,  4,  5,  6,  7});
    for (uint8_t r : order)
        if ((!low || r < 8) && !(*used >> r & 1)) {
            *used |= 1u << r;
            return vir::register_make(1, r);
        }
    asm_fail(e, "out of vector registers");
}

/* the vector register operand k of the statement is in whatever the others
   take: a register variable's, or x86-64's "Yz", xmm0; -1 none */
int asm_vector_register_fixed(CodegenContext *e, const AstAsmStatement *a,
                              uint32_t k)
{
    cc::Unit *c = e->compile_context;

    if (target_is_x64(c) && strstr(c->strs[a->ops[k].constraint - 1].s, "Yz"))
        return 0;
    return asm_vector_register_variable(e, a->ops[k].expr);
}

/* the general register a local register variable (register int x asm("x0"))
   is bound to, -1 none */
int asm_register_variable(CodegenContext *e, uint32_t en)
{
    cc::Unit *c = e->compile_context;

    if (asm_vector_register_variable(e, en) >= 0 ||
        ast_node(c, en)->op != cc::AstNodeKind::Variable ||
        !codegen_symbol_is_local_variable(c, ast_node(c, en)->a))
        return -1;
    if (target_is_x64(c)) {
        const Attrs *at = codegen_symbol_attributes(c, ast_node(c, en)->a);

        if (SymbolInfo::of(c, ast_node(c, en)->a, false).storage !=
                cc::AstStorageClass::Register ||
            !at->asmname)
            return -1;
        int r = x64_asm_register_lookup(c->strs[at->asmname - 1].s);
        if (r < 0 || r == Rsp || r == Rbp || r >= Xmm0)
            asm_fail(e, "a register variable not in a general register");
        return r;
    }
    int r = regvar_reg(c, ast_node(c, en)->a);
    if (r > 30)
        asm_fail(e, "a register variable not in x0-x30");
    return r;
}

static const auto x64_asm_order = std::to_array<const uint8_t>(
    {Rax, Rcx, Rdx, Rsi, Rdi, R8, R9, Rbx, R13, R14, R15, R12});

/* the next free general register for an operand: x0-x15, then x19-x28
   (callee-saved: the asm clobbers it); on x86-64 the
   caller-saved ones but r10 and r11 (the lowering's), then rbx, r13-r15 and,
   last, r12 (a realigned frame's base: the function cannot then be lowered) */
uint8_t asm_register_take(CodegenContext *e, uint32_t *used, uint8_t first = 0)
{
    if (first) {
        for (uint8_t r = first; r < first + 4; r++)
            if (!(*used >> r & 1)) {
                *used |= 1u << r;
                return r;
            }
        asm_fail(e, "out of general registers");
    }
    if (target_is_x64(e->compile_context)) {
        for (uint8_t r : x64_asm_order)
            if (!(*used >> r & 1) &&
                (r != R12 || e->walk_state->frame_alignment <= 16)) {
                *used |= 1u << r;
                return r;
            }
        asm_fail(e, "out of general registers");
    }
    for (int r = 0; r < 29; r++)
        if ((r < 16 || r > 18) && !(*used >> r & 1)) {
            *used |= 1u << r;
            return static_cast<uint8_t>(r);
        }
    asm_fail(e, "out of general registers");
}

/* an address in an immediate constraint cs */
bool asm_address_fits(bool x64, const char *cs)
{
    for (const char *p = cs; *p; p++)
        if (strchr("isgS", *p) && strchr(asm_letters(x64).immediate, *p))
            return true;
    return false;
}

/*
 * asm goto: the block ends in an asmgoto whose targets are a block per label
 * that only jumps to it (8.6: a target has the asmgoto's block as its only
 * predecessor), then the fallthrough block; values has room for the
 * successors after the input values (builder.cppm)
 */
/* the register outputs of an asm goto, from their slots into their lvalues
   (in the block being built) */
void asm_goto_outputs_store(CodegenContext *e, const AstAsmStatement *a,
                            const AsmPlan *plan)
{
    for (uint32_t i = 0; i < a->nout; i++) {
        const AsmPlan *o = &plan[i];

        if (!asm_is_result(o))
            continue;
        CodegenLvalue at = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = o->slot};
        if (o->lane) {
            int r = virbuild_laddr(e, &at);
            uint32_t x = virbuild_vector_load(e, o->type, o->lane, r, 0);

            virbuild_tfree(e, r);
            virbuild_vector_store(e, x, o->type, &o->lvalue);
            continue;
        }
        if (o->raw) { /* (a record's bytes, not its address) */
            int q = virbuild_treg(e);
            int bytes = 4;
            if (o->type == vir::Type::I64)
                bytes = 8;
            virbuild_load(e, q, &at, bytes, false);
            uint32_t x = virbuild_register_read(e, q, o->type);
            virbuild_tfree(e, q);
            asm_output_store(e, o, x);
            continue;
        }
        CodegenValue v = virbuild_walk_lvalue_reload(e, &at, o->ast_type);
        int r = virbuild_walk_value_to_register(e, &v);
        virbuild_walk_lvalue_store_register(e, &o->lvalue, o->ast_type, r);
        virbuild_tfree(e, r);
    }
}

/* the input in the register of output o, once the registers are given: one tied to it
   ("0"(x)), or one a letter or a register variable puts there ("=a"(y) : "a"(x)); null: none */
const AsmPlan *asm_input_in_output(const AstAsmStatement *a,
                                   const AsmPlan *plan, const AsmPlan *o)
{
    for (uint32_t i = a->nout; i < a->nout + a->nin; i++)
        if (asm_is_result(&plan[i]) && plan[i].reg == o->reg)
            return &plan[i];
    return nullptr;
}

/* x86-64: a memory operand's address needs no register of its own (the
   lowering prints the operand as the loads and stores do), as clang does: a
   statement with a dozen of them (FFmpeg's CABAC) would run out.  A local's
   slot is addressed from the frame, `disp(%rsp)`, unless the statement names
   r12, a realigned frame's base; a symbol of this module, `name(%rip)` */
bool asm_address_is_direct(cc::Unit *c, const vir::Function &f, uint32_t value,
                           bool names_r12)
{
    const vir::Insn &address = f.insns[value];

    if (address.op == vir::Op::Slotaddr)
        return !names_r12 && !address.c && address.b < f.slot[address.a].size;
    const auto offset =
        static_cast<int64_t>(uint64_t{address.c} << 32 | address.b);
    return address.op == vir::Op::Symaddr && offset >= INT32_MIN / 2 &&
           offset <= INT32_MAX / 2 &&
           reference_kind(address.a) == CodegenReferenceSymbol &&
           !codegen_symbol_needs_got(c, address.a);
}

void asm_goto_terminate(CodegenContext *e, uint32_t index,
                        const uint32_t *words, uint32_t *values, uint32_t nv,
                        const AsmPlan *plan)
{
    VirbuildContext *context = e->vir_builder;
    const AstAsmStatement *a = &e->compile_context->asms[index];
    uint32_t from = context->current_block, fall = virbuild_block_new(e);

    values[nv++] = 1 + a->nlabel;
    values[nv++] = fall;
    for (uint32_t k = 0; k < a->nlabel; k++)
        values[nv++] = virbuild_block_new(e);
    uint32_t b = virbuild_asm_operands_append(e, words, values);
    /* the labels' count, the fallthrough, the labels */
    uint32_t targets = virbuild_extra_append(e, &a->nlabel, 1);

    virbuild_extra_append(e, values + nv - a->nlabel - 1, 1 + a->nlabel);
    virbuild_block_insn_append(e, from, vir::Op::Asmgoto, vir::Type::Void, 0,
                               index, b, targets);
    for (uint32_t k = 0; k < a->nlabel; k++) {
        context->current_block = context->f.extra[targets + 2 + k];
        asm_goto_outputs_store(e, a, plan);
        virbuild_branch_emit(
            e, virbuild_label_block(
                   e, virbuild_walk_user_label_find(e, a->labels[k])));
    }
    context->current_block = fall;
    asm_goto_outputs_store(e, a, plan);
}

} // namespace

namespace gen
{

bool FunctionBuilder::asm_address_is_direct(cc::Unit *c, Value address,
                                            bool names_r12) const
{
    return codegen::asm_address_is_direct(c, *f, address.id, names_r12);
}

bool FunctionBuilder::asm_address_is_symbol(cc::Unit *c, Value address) const
{
    const vir::Insn &at = f->insns[address.id];
    return at.op == vir::Op::Symaddr &&
           reference_kind(at.a) == CodegenReferenceSymbol &&
           (at.b || at.c || !codegen_symbol_needs_got(c, at.a));
}

bool FunctionBuilder::realigns_frame() const
{
    for (uint32_t i = 0; i < f->slot_count; i++)
        if (f->slot[i].align > 16)
            return true;
    return false;
}

std::optional<uint32_t> asm_general_register(vir::Target target,
                                             const char *name)
{
    int number = -1;
    bool bad = false;
    if (target == vir::Target::X8664linux) {
        number = x64_asm_register_lookup(name);
        bad = number == Rsp || number == Rbp || number >= Xmm0;
    } else if (!vir::target_is_wasm(target)) {
        number = asm_clobber_integer(name, &bad);
    }
    if (number < 0 || bad)
        return std::nullopt;
    return static_cast<uint32_t>(number);
}

bool asm_clobber(vir::Target target, const char *name, uint32_t &integer,
                 uint32_t &vector)
{
    bool bad = false;

    if (target == vir::Target::X8664linux) {
        asm_clobber_x64(name, &integer, &vector, &bad);
        return !bad;
    }
    int r = asm_clobber_integer(name, &bad);
    if (r >= 0) {
        integer |= 1u << r;
        return !bad;
    }
    r = asm_clobber_float(name, &bad);
    if (r >= 0) {
        vector |= 1u << r;
        return !bad;
    }
    return !bad && (!strcmp(name, "memory") || !strcmp(name, "cc") ||
                    !strcmp(name, "unwind") || asm_clobber_is_unused(name));
}

uint32_t asm_stand_in_bits(vir::Target target, uint32_t reg)
{
    /* arm64: the lowering's x16 and x17, the platform's x18, fp and lr */
    uint32_t reserved = 7u << 16 | 3u << 29;

    /* (r10 is the lowering's scratch in some functions, r12 the base of a
       realigned frame) */
    if (target == vir::Target::X8664linux)
        reserved = 1u << R10 | 1u << R11 | 1u << R12;
    if (!(reserved >> reg & 1))
        return 0;
    return VIR_ASM_STAND_IN | reg << 27;
}

uint32_t asm_vector_stand_in_bits(vir::Target target, uint32_t reg)
{
    /* arm64: v8-v15, which are callee-saved, and the lowering's v31; x86-64:
       the lowering's xmm14 and xmm15 */
    uint32_t reserved = 0xffu << 8 | 1u << 31;

    if (target == vir::Target::X8664linux)
        reserved = 3u << 14;
    if (!(reserved >> reg & 1))
        return 0;
    return VIR_ASM_STAND_IN | reg << 27;
}

std::optional<uint32_t> asm_vector_register(vir::Target target,
                                            const char *name)
{
    if (target == vir::Target::X8664linux)
        return asm_numbered_register(name, "xmm", 16);
    for (const char *file : {"v", "q", "d", "s", "h", "b"})
        if (auto number = asm_numbered_register(name, file, 32))
            return number;
    return std::nullopt;
}

bool asm_immediate(vir::Target target, const char *constraint, int64_t value,
                   uint64_t bits, int64_t &printed)
{
    const bool x64 = target == vir::Target::X8664linux;
    const char *letters = asm_letters(x64).immediate;
    int64_t extended = value, zero_extended = value;

    if (bits < 64) {
        const uint64_t top = static_cast<uint64_t>(value) << (64 - bits);
        extended = static_cast<int64_t>(top) >> (64 - bits);
        zero_extended = static_cast<int64_t>(top >> (64 - bits));
    }
    for (const char *p = constraint; *p; p++) {
        if (!strchr(letters, *p) || *p == 's' || *p == 'S')
            continue;
        printed = extended;
        if (strchr("ing", *p)) {
            if (bits == 1)
                printed = zero_extended;
            return true;
        }
        if (x64) {
            /* (only K and e are ranges of signed values) */
            int64_t tested = zero_extended;
            if (*p == 'K' || *p == 'e')
                tested = extended;
            if (!x64_asm_immediate_check(*p, tested))
                continue;
            /* (true is -1 in clang, which refuses it where it can be no
               register or memory; there it is GCC's 1) */
            if (bits == 1 && strchr("IJMNO", *p) &&
                !strpbrk(constraint, asm_letters(x64).reg) &&
                !strpbrk(constraint, asm_letters(x64).mem))
                printed = zero_extended;
            return true;
        }
        if (*p != 'J')
            printed = zero_extended;
        if (codegen_constraint_immediate_fits(*p, printed))
            return true;
    }
    return false;
}

uint32_t asm_open_bits(Scalar s)
{
    uint32_t code = 0;
    if (s != Scalar::Bool)
        code = static_cast<uint32_t>(std::bit_width(scalar_size(s)));
    return VIR_ASM_OPEN | code << 26;
}

Scalar asm_open_scalar(vir::Target target, const char *constraint, Scalar s)
{
    if (s == Scalar::Bool || s == Scalar::Ptr)
        return s;
    /* (arm64's ranges but J's are of the bits without a sign) */
    const bool is_unsigned = target != vir::Target::X8664linux &&
                             !strpbrk(constraint, "inJ") &&
                             strpbrk(constraint, "IKLMN");
    switch (scalar_size(s)) {
    case 1:
        return is_unsigned ? Scalar::U8 : Scalar::I8;
    case 2:
        return is_unsigned ? Scalar::U16 : Scalar::I16;
    case 4:
        return is_unsigned ? Scalar::U32 : Scalar::I32;
    default:
        return is_unsigned ? Scalar::U64 : Scalar::I64;
    }
}

uint64_t asm_constant_bits(Scalar s)
{
    if (s == Scalar::Bool)
        return 1;
    return uint64_t{8} * scalar_size(s);
}

} // namespace gen

/* input o of an integer or pointer value v that must be a constant and is none yet: late-errors.cpp asks again */
static void asm_open_operand(CodegenContext *e, AsmPlan *o, CodegenValue *v,
                             const char *constraint, vir::Target target)
{
    const vir::Type ty = asm_integer_type(e, o->ast_type);
    const gen::Scalar scalar = asm_scalar(e, o->ast_type);
    uint32_t value = virbuild_walker_value_get(e, v, ty);

    if (v->kind == CodegenValueRegister)
        virbuild_tfree(e, v->register_number);
    if (scalar != gen::Scalar::Ptr) {
        const gen::Scalar open =
            gen::asm_open_scalar(target, constraint, scalar);
        auto flags =
            static_cast<uint16_t>(std::countr_zero(gen::scalar_size(scalar)));
        if (gen::scalar_is_signed(open))
            flags |= vir::VirInsnFlagMs;
        if (ty == vir::Type::I32 && gen::scalar_size(scalar) < 4)
            value =
                virbuild_insn_append(e, vir::Op::Ext, ty, flags, value, 0, 0);
        if (ty == vir::Type::I32)
            value = virbuild_insn_append(e, vir::Op::Ext, vir::Type::I64,
                                         2 | (flags & vir::VirInsnFlagMs),
                                         value, 0, 0);
    }
    o->kind = A64AsmOperandImmediate;
    o->value = value;
    o->bits = gen::asm_open_bits(scalar);
    o->reg = vir::VirRegisterNone;
}

/* arm64: leaves the vector operands that may be in any register to the allocator, so a value stays
   where it is: an intrinsic of <arm_neon.h> is such a statement.  The others keep a register of
   their own, as every one of a statement whose output is written before its inputs are read: a
   register variable's, v0-v7 or v0-v15 ("x", "y"), an input an output shares, one of several
   outputs (the results of `proj`) */
static void asm_registers_leave(CodegenContext *e, const AstAsmStatement *a,
                                AsmPlan *plan)
{
    const uint32_t nops = a->nout + a->nin;
    uint32_t results = 0;

    for (uint32_t i = 0; i < nops; i++) {
        if (plan[i].kind == A64AsmOperandSve)
            return; /* (their registers are the lowering's to load) */
        if (i < a->nout && asm_is_result(&plan[i])) {
            results++;
            if (plan[i].kind == A64AsmOperandVectorRegister && plan[i].early)
                return;
        }
    }
    for (uint32_t i = 0; i < nops; i++) {
        AsmPlan *o = &plan[i];

        if (o->kind != A64AsmOperandVectorRegister || o->low ||
            asm_vector_register_fixed(e, a, i) >= 0)
            continue;
        if (i >= a->nout) {
            if (!o->inout)
                o->bits = VIR_ASM_ANY_REGISTER;
            continue;
        }
        bool shared = results > 1 || (o->inout && i);
        for (uint32_t j = a->nout; j < nops; j++)
            shared |=
                asm_is_result(&plan[j]) && plan[j].inout && plan[j].reg == i;
        if (!shared)
            o->bits = VIR_ASM_ANY_REGISTER;
    }
}

/* asm statement a with operands as a VIR asm (arm64, x86-64), true; false
   when it is not one this handles (the function then falls back) */
bool virbuild_asm_operands(CodegenContext *e, uint32_t index)
{
    cc::Unit *c = e->compile_context;
    const AstAsmStatement *a = &c->asms[index];
    uint32_t nops = a->nout + a->nin, used = 0, fixed_used = 0;
    uint32_t clobbered_integer = 0, clobbered_float = 0;
    bool bad = false, x64 = target_is_x64(c);
    AsmLetters letters = asm_letters(x64);

    if (!a->tmpl)
        return false;
    if (nops + a->nlabel > 255) /* (a descriptor's index is a byte) */
        asm_fail(e, "more than 255 operands and labels");
    const char **written = VALLOCA(const char *, nops + 1);
    const char **cons = VALLOCA(const char *, nops + 1);
    size_t normalized = 0;
    for (uint32_t i = 0; i < nops; i++)
        normalized += 3 * strlen(c->strs[a->ops[i].constraint - 1].s) + 1;
    asm_constraints_normalize(e, a, written, VALLOCA(char, normalized + 1));
    for (uint32_t i = 0; i < nops; i++)
        cons[i] = written[i];
    if (x64) {
        size_t room = 0;
        for (uint32_t i = 0; i < nops; i++)
            room += strlen(cons[i]) + 2;
        asm_alternative_choose(e, a, written, cons, VALLOCA(char, room + 1));
        /* (the x87 stack, rdx:rax: the direct emitter's) */
        for (uint32_t i = 0; i < nops; i++)
            if ((i < a->nout && strchr(cons[i], 'f')) ||
                (strchr(cons[i], 'A') &&
                 codegen_type_size(c, ast_node(c, a->ops[i].expr)->ty) > 16))
                asm_fail(e, "an x86-64 constraint VIR does not take");
    }
    for (uint32_t clobber : a->clobbers_range()) {
        const char *s = c->strs[clobber - 1].s;
        if (x64) {
            asm_clobber_x64(s, &clobbered_integer, &clobbered_float, &bad);
            continue;
        }
        int r = asm_clobber_integer(s, &bad);

        if (r >= 0) {
            clobbered_integer |= 1u << r;
            continue;
        }
        r = asm_clobber_float(s, &bad);
        if (r >= 0) {
            clobbered_float |= 1u << r;
            continue;
        }
        if (strcmp(s, "memory") && strcmp(s, "cc") && strcmp(s, "unwind") &&
            !asm_clobber_is_unused(s))
            bad = true; /* ("unwind": C has no exception to unwind) */
    }
    if (bad)
        asm_fail(e,
                 "a clobber of x18, fp, lr, sp, d8-d15 or an unknown register");
    used = clobbered_integer;
    uint32_t used_float =
        clobbered_float | 0xff00u; /* (v8-v15: callee-saved) */
    if (x64) {
        /* (the stack and frame pointers, r10 and r11 the lowering's; r12, the
           base of a realigned frame, is the last an operand is given;
           xmm14 and xmm15 the lowering's) */
        used |= (1u << Rsp) | (1u << Rbp) | (1u << R10) | (1u << R11);
        used_float = clobbered_float | 0xc000u;
    }
    /* inputs that are inlined parameters still holding their constant
       argument, read before an output's lvalue ends that (the direct
       emitter's rule; rip_rel_ptr: "=r"(p) : "i"(p)) */
    std::array<CodegenValue, 64> bound;
    uint64_t bound_mask = 0;
    for (uint32_t i = a->nout; i < nops && i < 64; i++)
        if (ast_node(c, a->ops[i].expr)->op == cc::AstNodeKind::Variable &&
            strpbrk(written[i], "in") &&
            virbuild_walk_parameter_constant_get(
                e, ast_node(c, a->ops[i].expr)->a, &bound[i]))
            bound_mask |= 1ull << i;
    auto *plan = VALLOCA(AsmPlan, nops + 1);
    memset(plan, 0, (nops + 1) * sizeof(AsmPlan));
    /* the register variables' and fixed letters' registers first, so no
       other operand takes one */
    uint32_t fixed_outputs = 0, fixed_inputs = 0;
    std::array<uint32_t, 2> fixed_vectors = {0, 0}; /* outputs', inputs' */
    for (uint32_t i = 0; i < nops; i++) {
        int bound_vector = asm_vector_register_fixed(e, a, i);
        if (bound_vector >= 0 && strpbrk(cons[i], letters.vector)) {
            uint32_t bit = 1u << bound_vector;
            uint32_t &mine = fixed_vectors[i >= a->nout];
            if ((clobbered_float | mine) & bit)
                asm_fail(e, "a register two operands or a clobber fix");
            mine |= bit;
            used_float |= bit;
        }
        int r = asm_register_variable(e, a->ops[i].expr);

        if (r < 0)
            r = asm_fixed_letter(x64, cons[i]);
        if (r >= 0) {
            uint32_t *mine = &fixed_inputs;
            if (i < a->nout)
                mine = &fixed_outputs;
            uint32_t bits = 1u << r;
            if (x64 && asm_is_pair(e, cons[i], a->ops[i].expr))
                bits |= 1u << Rdx;
            else if (asm_is_pair(e, cons[i], a->ops[i].expr))
                bits |= 2u << r;
            if (!x64 && std::popcount(bits) > 1 &&
                (r > 27 || (r >= 15 && r <= 18)))
                asm_fail(e, "a register variable of 16 bytes in a register "
                            "the lowering uses");
            if ((clobbered_integer & bits) || (*mine & bits))
                asm_fail(e, "a register two operands or a clobber fix");
            *mine |= bits;
            fixed_used |= bits;
        }
    }
    used |= fixed_used;
    /* outputs: where each goes */
    for (uint32_t i = 0; i < a->nout; i++) {
        const char *cs = cons[i];
        uint32_t en = a->ops[i].expr;
        AsmPlan *o = &plan[i];
        if (!x64)
            o->first = asm_register_group(cs);
        bool mem_ok = strpbrk(cs, letters.mem) != nullptr,
             reg_ok = o->first || strpbrk(cs, letters.reg) != nullptr;

        if (!x64 && strstr(cs, "Um")) { /* Ump, Umq: memory (for ldp, stp) */
            reg_ok = false;
            mem_ok = true;
        }
        o->ast_type = ast_node(c, en)->ty;
        o->inout = strchr(cs, '+') != nullptr;
        o->early = strchr(cs, '&') != nullptr;
        if (asm_is_pair(e, cs, en)) {
            if (a->nlabel)
                asm_fail(e, "a 16-byte register output of asm goto");
            CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
            int r = virbuild_laddr(e, &l);

            o->kind = A64AsmOperandPair;
            o->value = virbuild_register_read(e, r, vir::Type::Ptr);
            o->reg = vir::VirRegisterNone;
            o->bits |= VIR_ASM_INOUT;
            o->tied = -1;
            if (o->inout)
                o->bits |= VIR_ASM_SVE_READ;
            virbuild_tfree(e, r);
            continue;
        }
        if (x64 && strpbrk(cs, "tu")) {
            /* (a float or double through a slot, stored to its lvalue after) */
            CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
            if (codegen_type_size(c, o->ast_type) <= 8) {
                o->lvalue = l;
                o->has_lvalue = true;
                o->slot = virbuild_walk_slot_permanent(e, 8, 8);
                l = {.kind = CodegenLvalueFrame, .align = 8, .offset = o->slot};
                if (o->inout) {
                    CodegenLvalue l2 = o->lvalue;
                    CodegenValue v =
                        virbuild_walk_lvalue_reload(e, &l2, o->ast_type);
                    int vr = virbuild_walk_value_to_register(e, &v);
                    virbuild_walk_lvalue_store_register(e, &l, o->ast_type, vr);
                    virbuild_tfree(e, vr);
                }
            }
            int r = virbuild_laddr(e, &l);

            asm_x87_plan(e, o, virbuild_register_read(e, r, vir::Type::Ptr),
                         strchr(cs, 'u') != nullptr, o->inout, true);
            virbuild_tfree(e, r);
            continue;
        }
        if (!x64 && codegen_type_is_sve(c, o->ast_type)) {
            CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
            int r = virbuild_laddr(e, &l);

            asm_sve_plan(e, o, virbuild_register_read(e, r, vir::Type::Ptr),
                         o->inout, true);
            virbuild_tfree(e, r);
            continue;
        }
        if (mem_ok && !reg_ok) {
            CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
            int r = virbuild_laddr(e, &l);

            o->kind = A64AsmOperandMemory;
            o->value = virbuild_register_read(e, r, vir::Type::Ptr);
            virbuild_tfree(e, r);
            continue;
        }
        if (strpbrk(cs, letters.vector) && !reg_ok) {
            o->type = asm_vector_type(e, o->ast_type, &o->lane);
            if (x64 && !strchr(cs, 'y') &&
                codegen_type_is_vector(e->compile_context, o->ast_type) &&
                codegen_type_size(e->compile_context, o->ast_type) == 8)
                o->type =
                    vir::Type::Void; /* (an mmx-sized vector, but for "y") */
            if (o->type == vir::Type::Void || (a->nlabel && x64))
                asm_fail(e, "a vector output of this type, or of asm goto");
            o->kind = A64AsmOperandVectorRegister;
            o->low = !x64 && strpbrk(cs, "xy") != nullptr;
            o->reg = vir::VirRegisterNone;
            o->lvalue = virbuild_walk_lvalue_emit(e, en);
            o->has_lvalue = true;
            if (o->inout) {
                CodegenLvalue l2 = o->lvalue;

                if (o->lane) {
                    int r = virbuild_laddr(e, &l2);

                    o->value = virbuild_vector_load(e, o->type, o->lane, r, 0);
                    virbuild_tfree(e, r);
                } else {
                    CodegenValue v =
                        virbuild_walk_lvalue_reload(e, &l2, o->ast_type);

                    o->value = asm_vector_scalar(e, &v, o->ast_type, o->type);
                    if (v.kind == CodegenValueRegister)
                        virbuild_tfree(e, v.register_number);
                }
            }
            continue;
        }
        if (!reg_ok)
            asm_fail(e, "an output in no register or memory");
        o->type = asm_integer_type(e, o->ast_type);
        if (o->type == vir::Type::Void) {
            o->type = asm_raw_type(e, o->ast_type);
            o->raw = true;
        }
        if (o->type == vir::Type::Void)
            asm_fail(e, "a register output of this type");
        o->kind = A64AsmOperandRegister;
        o->lvalue = virbuild_walk_lvalue_emit(e, en);
        o->has_lvalue = true;
        int r = asm_register_variable(e, en);
        if (r < 0)
            r = asm_fixed_letter(x64, cs);
        if (r >= 0)
            o->reg = static_cast<uint8_t>(r);
        else
            o->reg = vir::VirRegisterNone;
        if (o->inout && o->raw) {
            int q = virbuild_treg(e);
            virbuild_load(e, q, &o->lvalue,
                          static_cast<int>(codegen_type_size(c, o->ast_type)),
                          false);
            o->value = virbuild_register_read(e, q, o->type);
            virbuild_tfree(e, q);
        } else if (o->inout) {
            CodegenLvalue l2 = o->lvalue;
            CodegenValue v = virbuild_walk_lvalue_reload(e, &l2, o->ast_type);

            o->value = virbuild_walker_value_get(e, &v, o->type);
            if (v.kind == CodegenValueRegister)
                virbuild_tfree(e, v.register_number);
        }
    }
    /* x86-64: the xmm registers left for inputs; past them an input that
       may be memory ("xm") is (clang under the same pressure) */
    int vector_budget = 14 - std::popcount(clobbered_float & 0x3fffu);
    for (uint32_t i = 0; i < a->nout; i++)
        vector_budget -= plan[i].kind == A64AsmOperandVectorRegister;
    for (uint32_t i = a->nout; i < nops; i++)
        if (strpbrk(cons[i], letters.vector) && !strpbrk(cons[i], "m"))
            vector_budget--;
    /* x86-64: the registers left for the operands.  Past them an input that
       may be memory ("g", "rm") is (clang under the same pressure): the last
       ones first, those that are no constant, to a slot when no lvalue */
    uint64_t force_memory = 0;
    if (x64) {
        int budget = 0, need = 0;
        for (uint8_t r : x64_asm_order)
            if (!(used >> r & 1) &&
                (r != R12 || e->walk_state->frame_alignment <= 16))
                budget++;
        for (uint32_t i = 0; i < a->nout; i++)
            if (plan[i].kind == A64AsmOperandRegister)
                need++;
        for (uint32_t i = a->nout; i < nops; i++) {
            cc::Value immediate = {};

            if (strpbrk(cons[i], "0123456789"))
                continue;
            if ((strchr(cons[i], 'g') || strchr(cons[i], 'i')) &&
                a->ops[i].expr && cc::eval(c, a->ops[i].expr, &immediate))
                continue; /* (an immediate: no register) */
            if (strpbrk(cons[i], letters.reg) && !strpbrk(cons[i], "tufyxY") &&
                asm_fixed_letter(true, cons[i]) < 0)
                need++;
        }
        for (uint32_t i = nops; i-- > a->nout && need > budget;) {
            const char *cs = cons[i];
            uint32_t en = a->ops[i].expr;
            cc::Value constant = {};

            if (i < 64 && strpbrk(cs, letters.reg) &&
                strpbrk(cs, letters.mem) && !strpbrk(cs, "0123456789") &&
                asm_fixed_letter(true, cs) < 0 &&
                (codegen_type_is_integer(c, ast_node(c, en)->ty) ||
                 codegen_type_is_pointer(c, ast_node(c, en)->ty)) &&
                !cc::eval(c, en, &constant)) {
                force_memory |= uint64_t{1} << i;
                need--;
            }
        }
    }
    /* inputs */
    for (uint32_t i = a->nout; i < nops; i++) {
        const char *cs = cons[i];
        uint32_t en = a->ops[i].expr;
        AsmPlan *o = &plan[i];
        if (!x64)
            o->first = asm_register_group(cs);
        bool reg_ok = o->first || strpbrk(cs, letters.reg) != nullptr,
             mem_ok = strpbrk(cs, letters.mem) != nullptr;
        int tied = -1;

        if (i < 64 && (force_memory >> i & 1))
            reg_ok = false;

        if (!x64 &&
            strstr(cs, "Um")) { /* Ump, Umq: a memory operand (for ldp, stp) */
            reg_ok = false;
            mem_ok = true;
        }
        o->ast_type = ast_node(c, en)->ty;
        if (const char *number = strpbrk(cs, "0123456789"))
            tied = atoi(number);
        if (asm_is_pair(e, cs, en) ||
            (tied >= 0 && static_cast<uint32_t>(tied) < a->nout &&
             plan[tied].kind == A64AsmOperandPair)) {
            if (tied >= 0 && plan[tied].inout)
                asm_fail(e, "a tied input of no register output");
            if (asm_is_lvalue(c, en) &&
                codegen_type_size(c, o->ast_type) == 16) {
                CodegenLvalue l = virbuild_walk_lvalue_emit(e, en);
                int r = virbuild_laddr(e, &l);

                o->value = virbuild_register_read(e, r, vir::Type::Ptr);
                virbuild_tfree(e, r);
            } else {
                o->value = asm_wide_value_address(e, en);
            }
            o->kind = A64AsmOperandPair;
            o->reg = vir::VirRegisterNone;
            o->bits |= VIR_ASM_SVE_READ;
            o->tied = tied;
            continue;
        }
        if (x64 && (strpbrk(cs, "tuf") ||
                    (tied >= 0 && static_cast<uint32_t>(tied) < a->nout &&
                     plan[tied].kind == A64AsmOperandX87))) {
            bool st1 = strchr(cs, 'u') != nullptr, kept = false;
            if (tied >= 0)
                st1 = (plan[tied].bits & VIR_ASM_X87_ST1) != 0;
            else if (!strpbrk(cs, "tu"))
                kept = asm_x87_free_place(e, a, plan, i, &st1);
            asm_x87_plan(e, o, asm_x87_address(e, en), st1, true, false);
            if (kept)
                o->bits |= VIR_ASM_X87_KEPT;
            continue;
        }
        if (!x64 && tied < 0 && codegen_type_is_sve(c, o->ast_type)) {
            CodegenValue v = virbuild_walk_value_emit(e, en); /* its address */
            int r = virbuild_walk_value_to_register(e, &v);

            asm_sve_plan(e, o, virbuild_register_read(e, r, vir::Type::Ptr),
                         true, false);
            virbuild_tfree(e, r);
            continue;
        }
        if (tied >= 0) {
            if (static_cast<uint32_t>(tied) >= a->nout ||
                !asm_is_result(&plan[tied]) || plan[tied].inout)
                asm_fail(e, "a tied input of no register output");
            o->kind = plan[tied].kind;
            if (o->kind == A64AsmOperandVectorRegister) {
                o->value =
                    asm_vector_value(e, en, plan[tied].type, plan[tied].lane);
            } else {
                CodegenValue v = virbuild_walk_value_emit(e, en);
                if (v.kind == CodegenValueConstant &&
                    codegen_type_size(c, o->ast_type) <= 8)
                    virbuild_walk_value_to_register(e, &v);
                o->value =
                    asm_register_value(e, &v, o->ast_type, plan[tied].type);
                if (v.kind == CodegenValueRegister)
                    virbuild_tfree(e, v.register_number);
            }
            o->reg = static_cast<uint8_t>(tied); /* (the output's: below) */
            o->inout = true;
            continue;
        }
        bool spill = false;
        if (x64 && mem_ok && strpbrk(cs, letters.vector) && !reg_ok &&
            tied < 0) {
            if (vector_budget > 0)
                vector_budget--;
            else
                spill = ast_node(c, en)->op == cc::AstNodeKind::Variable ||
                        ast_node(c, en)->op == cc::AstNodeKind::Index ||
                        ast_node(c, en)->op == cc::AstNodeKind::Member ||
                        ast_node(c, en)->op == cc::AstNodeKind::Dereference;
        }
        if (strpbrk(cs, letters.vector) && !reg_ok && !spill) {
            vir::Type vt = asm_vector_type(e, o->ast_type, &o->lane);

            if (x64 && !strchr(cs, 'y') &&
                codegen_type_is_vector(e->compile_context, o->ast_type) &&
                codegen_type_size(e->compile_context, o->ast_type) == 8)
                vt = vir::Type::Void; /* (an mmx-sized vector, but for "y") */
            if (vt == vir::Type::Void)
                asm_fail(e, "a vector input of this type");
            o->kind = A64AsmOperandVectorRegister;
            o->low = !x64 && strpbrk(cs, "xy") != nullptr;
            o->reg = vir::VirRegisterNone;
            o->value = asm_vector_value(e, en, vt, o->lane);
            continue;
        }
        if (mem_ok && !reg_ok && !strpbrk(cs, "inIJKLMNZ")) {
            if (ast_node(c, en)->op == cc::AstNodeKind::Cast &&
                ast_node(c, en)->cast_kind() == cc::AstCastKind::ArrayDecay &&
                !(i < 64 && (force_memory >> i & 1)))
                en = ast_node(c, en)
                         ->a; /* an array as a memory operand: the array
                                  (a "g" kept out of a register is the
                                  pointer's value, in a slot) */
            CodegenLvalue l = {};
            if (asm_is_lvalue(c, en)) {
                l = virbuild_walk_lvalue_emit(e, en);
            } else {
                /* ("g" kept out of a register: the value in a slot) */
                CodegenValue value = virbuild_walk_value_emit(e, en);
                const bool wide = codegen_type_is_integer(c, o->ast_type) &&
                                  codegen_type_size(c, o->ast_type) == 16;
                if (wide && value.kind == CodegenValueConstant) {
                    o->kind = A64AsmOperandMemory;
                    o->value = asm_wide_value_address(e, en);
                    continue;
                }
                int vr = virbuild_walk_value_to_register(e, &value);
                if (wide || codegen_type_is_record_like(c, o->ast_type)) {
                    /* (its value is its address) */
                    o->kind = A64AsmOperandMemory;
                    o->value = virbuild_register_read(e, vr, vir::Type::Ptr);
                    virbuild_tfree(e, vr);
                    continue;
                }

                l = CodegenLvalue{.kind = CodegenLvalueFrame,
                                  .align = 8,
                                  .offset =
                                      virbuild_walk_slot_permanent(e, 8, 8)};
                virbuild_walk_lvalue_store_register(e, &l, o->ast_type, vr);
                virbuild_tfree(e, vr);
            }
            int r = virbuild_laddr(e, &l);

            o->kind = A64AsmOperandMemory;
            o->value = virbuild_register_read(e, r, vir::Type::Ptr);
            virbuild_tfree(e, r);
            continue;
        }
        CodegenValue v = virbuild_walk_value_emit(e, en);
        if (i < 64 && (bound_mask >> i & 1) && v.kind != CodegenValueConstant &&
            v.kind != CodegenValueAddress) {
            if (v.kind == CodegenValueRegister)
                virbuild_tfree(e, v.register_number);
            v = bound[i];
        }
        if (v.kind != CodegenValueConstant && v.kind != CodegenValueAddress &&
            !reg_ok && !mem_ok && strpbrk(cs, "iInJKLMN") &&
            codegen_type_is_integer(c, o->ast_type)) {
            /* not a constant expression, but every bit known (clang: LLVM's known bits) */
            uint64_t known = 0, bits = 0;
            int w = static_cast<int>(codegen_type_size(c, o->ast_type)) * 8;
            uint64_t all = ~0ull;
            if (w < 64)
                all = (1ull << w) - 1;

            codegen_expression_known_bits(e, en, &known, &bits);
            if (w && w <= 64 && known == all) {
                if (v.kind == CodegenValueRegister)
                    virbuild_tfree(e, v.register_number);
                v = codegen_value_constant(codegen_integer_truncate(
                    c, static_cast<I128>(bits), o->ast_type));
            }
        }
        cc::Value number = {};
        if (v.kind == CodegenValueRegister && !reg_ok &&
            (codegen_type_is_pointer(c, o->ast_type) ||
             codegen_type_is_integer(c, o->ast_type)) &&
            cc::eval(c, en, &number) && number.kind == cc::ValueKind::Integer) {
            /* (an address that is a number, as offsetof's idiom, or what the walker makes code of: the count of a
               constant's bits) */
            virbuild_tfree(e, v.register_number);
            v = codegen_value_constant(number.i);
        }
        if (!x64 && v.kind == CodegenValueConstant && v.integer == 0 &&
            strchr(cs, 'Z')) {
            o->kind = A64AsmOperandZero;
            o->value = virbuild_constant_integer(e, vir::Type::I64, 0);
            o->reg = vir::VirRegisterNone;
            continue;
        }
        vir::Target target = vir::Target::A64Linux;
        if (x64)
            target = vir::Target::X8664linux;
        bool immediate = false;
        if (v.kind == CodegenValueAddress) {
            immediate = asm_address_fits(x64, cs);
        } else if (v.kind == CodegenValueConstant) {
            uint64_t bits = codegen_type_size(c, o->ast_type) * 8;
            if (ast_type_kind(c, o->ast_type) == cc::AstTypeKind::Bool)
                bits = 1;
            int64_t printed = 0;
            immediate =
                (bits <= 64 || v.integer == static_cast<int64_t>(v.integer)) &&
                ::codegen::gen::asm_immediate(
                    target, cs, static_cast<int64_t>(v.integer), bits, printed);
            if (immediate)
                v.integer = printed;
        }
        if (immediate) {
            o->kind = A64AsmOperandImmediate;
            /* (the template prints the address, symbol and offset: nothing loads it from the GOT) */
            if (v.kind == CodegenValueAddress)
                o->value = virbuild_symbol_constant(
                    e, v.reference, static_cast<int64_t>(v.integer));
            else
                o->value = virbuild_walker_value_get(e, &v, vir::Type::I64);
            o->reg = vir::VirRegisterNone;
            continue;
        }
        vir::Type ty = asm_integer_type(e, o->ast_type);
        if (!reg_ok && ty == vir::Type::Void)
            asm_fail(e, "an input in no register, memory or immediate");
        if (!reg_ok) {
            asm_open_operand(e, o, &v, cs, target);
            continue;
        }
        vir::Type raw = vir::Type::Void;
        if (ty == vir::Type::Void)
            raw = asm_raw_type(e, o->ast_type);
        if (ty == vir::Type::Void && raw == vir::Type::Void)
            asm_fail(e, "a register input of this type");
        o->kind = A64AsmOperandRegister;
        if (raw != vir::Type::Void)
            ty = raw;
        o->value = asm_register_value(e, &v, o->ast_type, ty);
        if (v.kind == CodegenValueRegister)
            virbuild_tfree(e, v.register_number);
        int r = asm_register_variable(e, en);
        if (r < 0)
            r = asm_fixed_letter(x64, cs);
        if (r >= 0)
            o->reg = static_cast<uint8_t>(r);
        else
            o->reg = vir::VirRegisterNone;
    }
    uint32_t sve_predicates = 0; /* p0-p7: none of VIR's */
    vir::Target target = vir::Target::A64Linux;
    if (x64)
        target = vir::Target::X8664linux;
    /* r12 is a realigned frame's base for a local's address: a statement that
       names it (a register variable or clobber) addresses locals by register */
    bool names_r12 = clobbered_integer >> R12 & 1;
    for (uint32_t i = 0; i < nops; i++)
        if (plan[i].kind == A64AsmOperandRegister && plan[i].reg == R12)
            names_r12 = true;
    if (!x64 && !a->nlabel && !clobbered_float)
        asm_registers_leave(e, a, plan);
    /* registers: every operand its own, the register variables' as bound */
    for (uint32_t i = 0; i < nops; i++) {
        AsmPlan *o = &plan[i];

        if (asm_is_result(o) && i >= a->nout && o->inout)
            continue; /* (a tied input: its output's) */
        if (o->bits & VIR_ASM_ANY_REGISTER &&
            o->kind == A64AsmOperandVectorRegister)
            continue;
        if (o->kind == A64AsmOperandVectorRegister) {
            int bound_vector = asm_vector_register_fixed(e, a, i);
            if (bound_vector >= 0) {
                o->bits = gen::asm_vector_stand_in_bits(
                    target, static_cast<uint32_t>(bound_vector));
                o->reg = vir::register_make(1, bound_vector);
                if (!o->bits)
                    continue;
                clobbered_float |= 1u << bound_vector;
            }
            o->reg = asm_vector_register_take(e, &used_float, o->low);
            continue;
        }
        if (o->kind == A64AsmOperandX87 || o->kind == A64AsmOperandPair) {
            o->reg = asm_register_take(e, &used);
            if (o->kind == A64AsmOperandPair && !x64) {
                uint32_t low = 0;
                int variable = asm_register_variable(e, a->ops[i].expr);
                if (o->tied >= 0) /* (the output's registers) */
                    low = plan[o->tied].bits >> 27;
                else if (variable >= 0)
                    low = static_cast<uint32_t>(variable);
                else
                    low = asm_register_pair_take(e, &used);

                o->bits |= low << 27;
                clobbered_integer |= 3u << low;
            }
            continue;
        }
        if (o->kind == A64AsmOperandSve) {
            uint32_t n = 0;
            if (o->bits & VIR_ASM_SVE_PREDICATE) {
                n = sve_predicates++;
                if (n >= 8)
                    asm_fail(e, "more than 8 SVE predicate operands");
            } else {
                n = vir::register_number(
                    asm_vector_register_take(e, &used_float, false));
                clobbered_float |= 1u << n;
            }
            o->bits |= n << 27;
            o->reg = asm_register_take(e, &used);
            continue;
        }
        if (o->kind == A64AsmOperandRegister &&
            o->reg != vir::VirRegisterNone) {
            o->bits = gen::asm_stand_in_bits(target, o->reg);
            if (!o->bits)
                continue;
            clobbered_integer |= 1u << o->reg;
        }
        if (x64 && o->kind == A64AsmOperandMemory &&
            asm_address_is_direct(c, e->vir_builder->f, o->value, names_r12)) {
            o->reg = vir::VirRegisterNone;
            continue;
        }
        if (o->kind == A64AsmOperandRegister || o->kind == A64AsmOperandMemory)
            o->reg = asm_register_take(e, &used, o->first);
    }
    for (uint32_t i = a->nout; i < nops; i++)
        if (asm_is_result(&plan[i]) && plan[i].inout) {
            plan[i].bits = plan[plan[i].reg].bits;
            plan[i].reg = plan[plan[i].reg].reg;
        }
    /* the operand list (builder.cppm) */
    uint32_t nreg = 0, nin = 0;
    for (uint32_t i = 0; i < a->nout; i++) {
        if (plan[i].kind == A64AsmOperandVectorRegister) {
            nreg++;
            if (!(plan[i].bits & VIR_ASM_ANY_REGISTER))
                clobbered_float |= 1u << vir::register_number(plan[i].reg);
            if (plan[i].inout)
                nin++;
        } else if (plan[i].kind == A64AsmOperandRegister) {
            nreg++;
            clobbered_integer |= 1u << plan[i].reg;
            if (plan[i].inout)
                nin++;
        } else {
            nin++;
        }
    }
    nin += a->nin;
    /* asm goto: a register output goes through a slot, its register an
       in-out operand (its value 0 unless it is one) and the slot's address
       another, which the lowering stores it to on every way out */
    bool slots = a->nlabel && nreg;
    if (slots) {
        for (uint32_t i = 0; i < a->nout; i++) {
            AsmPlan *o = &plan[i];

            if (!asm_is_result(o))
                continue;
            o->slot = virbuild_walk_slot_permanent(e, 16, 16);
            CodegenLvalue at = {
                .kind = CodegenLvalueFrame, .align = 16, .offset = o->slot};
            int r = virbuild_laddr(e, &at);
            o->slot_address = virbuild_register_read(e, r, vir::Type::Ptr);
            o->slot_reg = asm_register_take(e, &used);
            const AsmPlan *input = asm_input_in_output(a, plan, o);
            if (input) {
                /* (what the register holds on entry is the input's value) */
                o->value = input->value;
                nin++;
            } else if (!o->inout && o->kind == A64AsmOperandVectorRegister) {
                /* (its register's value before the asm: the slot's) */
                if (o->lane) {
                    o->value = virbuild_vector_load(e, o->type, o->lane, r, 0);
                } else {
                    CodegenValue v =
                        virbuild_walk_lvalue_reload(e, &at, o->ast_type);

                    o->value = virbuild_walker_value_get(e, &v, o->type);
                    if (v.kind == CodegenValueRegister)
                        virbuild_tfree(e, v.register_number);
                }
                nin++;
            } else if (!o->inout) {
                vir::Type ty = o->type;
                if (ty == vir::Type::Ptr)
                    ty = vir::Type::I64;
                o->value = virbuild_constant_integer(e, ty, 0);
                nin++;
            }
            virbuild_tfree(e, r);
            nin++;
        }
        nreg = 0;
    }
    if (nin > vir::REGISTER_CONSTRAINT_MAX)
        asm_fail(e, "more input operands than the allocator's constraint has");
    auto *words = VALLOCA(uint32_t, 4 + nreg + nin);
    auto *values = VALLOCA(uint32_t, 3 + nin + a->nlabel);
    uint32_t nw = 0, nv = 0;
    words[nw++] = nreg;
    words[nw++] = nin;
    values[nv++] = nin;
    for (uint32_t i = 0; i < a->nout; i++)
        if (asm_is_result(&plan[i]) && !slots)
            words[nw++] =
                vir_asm_descriptor(i, plan[i].reg, plan[i].kind) | plan[i].bits;
    for (uint32_t i = 0; i < nops; i++) {
        AsmPlan *o = &plan[i];
        uint32_t d = vir_asm_descriptor(i, o->reg, o->kind) | o->bits;

        if (i < a->nout && asm_is_result(o)) {
            if (!o->inout && !slots)
                continue;
            d |= VIR_ASM_INOUT;
        }
        words[nw++] = d;
        values[nv++] = o->value;
        if (i < a->nout && asm_is_result(o) && slots) {
            words[nw++] =
                vir_asm_descriptor(i, o->slot_reg, A64AsmOperandOutputSlot);
            values[nv++] = o->slot_address;
        }
    }
    /* (rdx:rax, which the lowering loads and stores around a pair) */
    for (uint32_t i = 0; x64 && i < nops; i++)
        if (plan[i].kind == A64AsmOperandPair)
            clobbered_integer |= (1u << Rax) | (1u << Rdx);
    /* (an operand in x19-x28: the prologue saves it, as a clobber's) */
    if (!x64)
        clobbered_integer |= used & 0x1ff80000u;
    words[nw++] = clobbered_integer;
    words[nw++] = clobbered_float;
    vir::Type type = vir::Type::Void;
    if (nreg == 1) {
        for (uint32_t i = 0; i < a->nout; i++)
            if (asm_is_result(&plan[i]))
                type = plan[i].type;
    } else if (nreg > 1) {
        type = vir::Type::Multi;
    }
    if (a->nlabel) {
        asm_goto_terminate(e, index, words, values, nv, plan);
        for (uint32_t i = 0; i < a->nout; i++)
            if (asm_is_result(&plan[i]) &&
                plan[i].lvalue.kind == CodegenLvalueRegister)
                virbuild_tfree(e, plan[i].lvalue.register_number);
        return true;
    }
    uint32_t x =
        virbuild_insn_append(e, vir::Op::Asm, type, 0, index,
                             virbuild_asm_operands_append(e, words, values), 0);
    /* the results (the projs right after the asm), then into their outputs */
    uint32_t k = 0;
    auto *results = VALLOCA(uint32_t, nreg + 1);
    for (uint32_t i = 0; i < a->nout; i++) {
        if (!asm_is_result(&plan[i]))
            continue;
        results[k] = x;
        if (nreg > 1)
            results[k] = virbuild_insn_append(e, vir::Op::Proj, plan[i].type, 0,
                                              x, k, 0);
        k++;
    }
    k = 0;
    for (uint32_t i = 0; i < a->nout; i++) {
        AsmPlan *o = &plan[i];

        if (!asm_is_result(o))
            continue;
        asm_output_store(e, o, results[k++]);
        if (o->lvalue.kind == CodegenLvalueRegister)
            virbuild_tfree(e, o->lvalue.register_number);
    }
    /* x87 outputs that went through a slot, into their lvalues */
    for (uint32_t i = 0; i < a->nout; i++) {
        AsmPlan *o = &plan[i];

        if (o->kind != A64AsmOperandX87 || !o->has_lvalue)
            continue;
        CodegenLvalue at = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = o->slot};
        CodegenValue v = virbuild_walk_lvalue_reload(e, &at, o->ast_type);
        int r = virbuild_walk_value_to_register(e, &v);
        virbuild_walk_lvalue_store_register(e, &o->lvalue, o->ast_type, r);
        virbuild_tfree(e, r);
        if (o->lvalue.kind == CodegenLvalueRegister)
            virbuild_tfree(e, o->lvalue.register_number);
    }
    return true;
}

/* the fixed register of output k of asm instruction in */
uint8_t vir_asm_output_register(const vir::Function *f, const vir::Insn *in,
                                uint32_t k)
{
    return vir_asm_descriptor_register(f->extra[in->b + 2 + k]);
}

/* the asm's fixed operands and clobbers (the lowerings' fixed-register hooks) */
void vir_asm_fixed_get(const vir::Function *f, const vir::Insn *in,
                       vir::RegisterConstraint *x)
{
    uint32_t no = f->extra[in->b], ni = f->extra[in->b + 1];
    uint32_t clobbers = in->b + 2 + no + 2 * ni;

    x->operand_count = static_cast<uint8_t>(ni);
    for (uint32_t j = 0; j < ni; j++) {
        uint8_t r =
            vir_asm_descriptor_register(f->extra[in->b + 2 + no + 2 * j]);

        x->operands[j] = r;
        if (r == vir::VirRegisterNone &&
            !vir_asm_register_is_any(f->extra[in->b + 2 + no + 2 * j]))
            x->mem |= 1u << j; /* (an immediate or zero: in the text) */
    }
    /* (an in-out operand is the first: asm_registers_leave) */
    if (no == 1 && ni && vir_asm_register_is_any(f->extra[in->b + 2]) &&
        (f->extra[in->b + 3] & VIR_ASM_INOUT))
        x->flags |= vir::VirConstraintFlagTied;
    x->clobbered[0] = f->extra[clobbers];
    x->clobbered[1] = f->extra[clobbers + 1];
    if (no == 1)
        x->result = vir_asm_output_register(f, in, 0);
}
} // namespace codegen

} // extern "C++"
