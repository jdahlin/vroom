/* vcc code generator: inline asm */
module;

#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* ---------------- inline asm ---------------- */

/* the register named by a clobber string, or -1 */
/*
 * Known bits of an integer expression of at most 64 bits: *k has a 1 for each
 * bit whose value is known, *v those values (0 elsewhere).  What clang gets
 * from LLVM's known-bits analysis at -O1 and above for an "i" operand that is
 * not a constant expression: the kernel's PIE_E1 ORs in
 * `arm64_use_ng_mappings ? PTE_NG : 0` and then masks those bits away.
 * The operand has been generated already (side effects, calls); this only
 * decides the value.
 */

/* the register name's letter of a vector operand's load and store */
static int a64_asm_vector_register_letter(cc::Unit *c, cc::AstQualifiedType t)
{
    if (codegen_type_is_sve_predicate(c, t)) {
        return 'p';
    }
    if (codegen_type_is_sve(c, t)) {
        return 'z';
    }
    if (codegen_type_size(c, t) == 16) {
        return 'q';
    }
    return 'd';
}

/* the text of asm statement a with its operands op (op[i] for template
   operand i; vector registers, registers, zero, memory as [xN], immediates)
   and its labels (labels[k] for operand nops + k) substituted, appended to
   rb: the direct emitter's (a64_asm_emit) and VIR's (arch/a64/vir) */
void a64_asm_template_append(CodegenContext *e, common::Buffer *rb,
                             const cc::AstAsmStatement *a, uint32_t loc,
                             const A64AsmOperand *op, const uint32_t *labels)
{
    cc::Unit *c = e->compile_context;
    const char *tp = c->strs[a->tmpl - 1].s;
    uint32_t nops = a->nout + a->nin;
    bool basic = nops == 0 && a->nclob == 0 && a->nlabel == 0;
    uint64_t uniq = 0;
    /* ("+": an input tied to the output, numbered after the inputs) */
    uint32_t nplus = 0;
    for (uint32_t k = 0; k < a->nout; k++)
        nplus += *c->strs[a->ops[k].constraint - 1].s == '+';

    /* %=: unique in the object and the same with any thread count: the
	   function's symbol and the place among its emitted asms that use %=
	   (inlined copies counted) */
    uniq = UINT64_MAX; /* taken at the first %= */
    if (basic) {
        common::vtext_string_append(rb, tp);
    } else {
        for (const char *p = tp; *p; p++) {
            char mod = 0;
            int idx = -1;

            if (*p != '%') {
                common::vtext_char_append(rb, *p);
                continue;
            }
            p++;
            if (*p == '%') {
                common::vtext_char_append(rb, '%');
                continue;
            }
            if (*p == '=') {
                if (uniq == UINT64_MAX) {
                    if (e->asm_statement_count >= 1024)
                        codegen_fatal_report(
                            e, loc,
                            "more than 1024 inline asm statements with %%= in "
                            "one function");
                    uniq = static_cast<uint64_t>(e->top_symbol) * 1024 +
                           e->asm_statement_count++;
                }
                common::vtext_unsigned_append(rb, uniq);
                continue;
            }
            if (*p == '{' || *p == '|' || *p == '}') {
                common::vtext_char_append(rb, *p);
                continue;
            }
            /* %cc is %c ([impl.clang]) */
            if (p[0] == 'c' && p[1] == 'c')
                p++;
            if (*p && strchr("wxcalHnPQRsqdbh", *p) &&
                (p[1] == '[' || (p[1] >= '0' && p[1] <= '9')))
                mod = *p++;
            if (*p == '[') {
                const char *q = strchr(p, ']');
                uint32_t len = 0;
                if (q) {
                    len = static_cast<uint32_t>(q - p - 1);
                } else {
                    len = 0;
                }

                for (uint32_t i = 0; i < nops; i++)
                    if (op[i].name &&
                        port::intern_ents[op[i].name].len == len &&
                        !memcmp(port::intern_ents[op[i].name].s, p + 1, len))
                        idx = static_cast<int>(i);
                if (idx < 0)
                    for (uint32_t k = 0; k < a->nlabel; k++) {
                        const cc::Label *lb = &c->labels[a->labels[k]];

                        if (port::intern_ents[lb->name].len == len &&
                            !memcmp(port::intern_ents[lb->name].s, p + 1, len))
                            idx = static_cast<int>(nops + nplus + k);
                    }
                if (idx < 0)
                    codegen_fatal_report(e, loc,
                                         "unknown asm operand name '%.*s'",
                                         static_cast<int>(len), p + 1);
                p = q;
            } else if (*p >= '0' && *p <= '9') {
                idx = 0;
                while (p[0] >= '0' && p[0] <= '9')
                    idx = idx * 10 + (*p++ - '0');
                p--;
            } else {
                codegen_fatal_report(
                    e, loc, "invalid %% escape in inline assembly string");
            }
            if (static_cast<uint32_t>(idx) >= nops) {
                uint32_t k = static_cast<uint32_t>(idx) - nops;

                if (k < nplus) {
                    uint32_t output = 0;
                    while (*c->strs[a->ops[output].constraint - 1].s != '+' ||
                           k--)
                        output++;
                    idx = static_cast<int>(output);
                } else if ((k -= nplus) >= a->nlabel) {
                    codegen_fatal_report(e, loc,
                                         "invalid operand number %d in inline "
                                         "asm string (%u operands, %u labels)",
                                         idx, nops, a->nlabel);
                } else {
                    a64_print_label(rb, e->top_symbol, labels[k]);
                    continue;
                }
            }
            {
                const A64AsmOperand *o = &op[idx];

                if (o->fixed == 2)
                    o = &op[o->is_input_output];
                switch (o->kind) {
                case A64AsmOperandVectorRegister:
                    if (codegen_type_is_sve(c, o->type)) {
                        common::vtext_char_append(
                            rb,
                            static_cast<char>(
                                a64_asm_vector_register_letter(c, o->type)));
                        common::vtext_unsigned_append(rb, o->register_number);
                        break;
                    }
                    {
                        char selected = 0;
                        if (mod == 'q' || mod == 'd' || mod == 's' ||
                            mod == 'h' || mod == 'b') {
                            selected = mod;
                        } else {
                            selected = 'v';
                        }
                        common::vtext_char_append(rb, selected);
                        common::vtext_unsigned_append(rb, o->register_number);
                        break;
                    }
                case A64AsmOperandRegister:
                    if (mod == 'H' && o->is_wide) {
                        a64_register_name_append(rb, o->value.register_high, 1);
                    } else if (mod == 'a') { /* address operand: [xN] */
                        common::vtext_char_append(rb, '[');
                        a64_register_name_append(rb, o->register_number, 1);
                        common::vtext_char_append(rb, ']');
                    } else {
                        a64_register_name_append(rb, o->register_number,
                                                 mod != 'w');
                    }
                    break;
                case A64AsmOperandZero:
                    a64_register_name_append(rb, Zr, mod != 'w');
                    break;
                case A64AsmOperandMemory:
                    common::vtext_char_append(rb, '[');
                    a64_register_name_append(rb, o->register_number, 1);
                    common::vtext_char_append(rb, ']');
                    break;
                case A64AsmOperandImmediate:
                    if (o->value.kind == CodegenValueAddress) {
                        codegen_reference_offset_append(
                            c, rb, o->value.reference,
                            static_cast<int64_t>(o->value.integer));
                    } else { /* clang prints a bare number, as the assembler reads it */
                        int64_t selected_2 = 0;
                        if (mod == 'n') {
                            selected_2 =
                                -static_cast<int64_t>(o->value.integer);
                        } else {
                            selected_2 = static_cast<int64_t>(o->value.integer);
                        }
                        common::vtext_signed_append(rb, selected_2);
                    }
                    break;
                }
            }
        }
    }
}
} // namespace codegen

} // extern "C++"
