/* vcc code generator: inline asm */
#include "../../../codegen/codegen-internal.h"
#include "common/span.h"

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

static int a64_asm_clobber_register(const char *s)
{
    if ((s[0] == 'x' || s[0] == 'w') && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r <= 30) {
            return r;
        } else {
            return -1;
        }
    }
    if (!strcmp(s, "lr"))
        return 30;
    return -1;
}

/* a vector register load or store as raw text: op qv|dv, [xr] (k 'z', 'p': an SVE register) */
static void a64_asm_vector_access_emit(codegen_context *e, const char *opn,
                                       int k, int v, int xr)
{
    common::tbuf *rb = &e->raw;
    size_t st = rb->n;
    a64_record *i;

    common::vtext_char_append(rb, '\t');
    common::vtext_string_append(rb, opn);
    common::vtext_char_append(rb, '\t');
    common::vtext_char_append(rb, static_cast<char>(k));
    common::vtext_unsigned_append(rb, static_cast<uint64_t>(v));
    common::vtext_string_append(rb, ", [");
    a64_register_name_append(rb, xr, 1);
    common::vtext_char_append(rb, ']');
    i = a64_record_emit(e, A64_OP_RAW);
    i->offset = static_cast<int32_t>(st);
    i->reference = static_cast<uint32_t>(rb->n - st);
}

/* the register name's letter of a vector operand's load and store */
static int a64_asm_vector_register_letter(cc::Context *c,
                                          cc::ast_qualified_type t)
{
    if (codegen_type_is_sve_predicate(c, t)) {
        return 'p';
    } else if (codegen_type_is_sve(c, t)) {
        return 'z';
    } else if (codegen_type_size(c, t) == 16) {
        return 'q';
    } else {
        return 'd';
    }
}

/* the register of a vector operand: v16+ (z16+), an SVE predicate p0+ (a governing predicate must be p0-p7) */
static uint8_t a64_asm_sve_operand_register(codegen_context *e, uint32_t loc,
                                            cc::ast_qualified_type t, int *nv,
                                            int *np)
{
    if (codegen_type_is_sve_predicate(e->compile_context, t)) {
        if (*np >= 8)
            codegen_fatal_report(e, loc, "too many SVE predicate asm operands");
        return static_cast<uint8_t>((*np)++);
    }
    if (*nv >= 15)
        codegen_fatal_report(e, loc, "too many vector asm operands");
    return static_cast<uint8_t>(16 + (*nv)++);
}

namespace codegen
{

/* the text of asm statement a with its operands op (op[i] for template
   operand i; vector registers, registers, zero, memory as [xN], immediates)
   and its labels (labels[k] for operand nops + k) substituted, appended to
   rb: the direct emitter's (a64_asm_emit) and VIR's (arch/a64/vir) */
VPRIV void a64_asm_template_append(codegen_context *e, common::tbuf *rb,
                                   const ast_asm_statement *a, uint32_t loc,
                                   const a64_asm_operand *op,
                                   const uint32_t *labels)
{
    cc::Context *c = e->compile_context;
    const char *tp = c->strs[a->tmpl - 1].s;
    uint32_t nops = a->nout + a->nin;
    bool basic = nops == 0 && a->nclob == 0 && a->nlabel == 0;
    uint64_t uniq;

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
            if (*p && strchr("wxcalHnPQRsqdbh", *p) &&
                (p[1] == '[' || (p[1] >= '0' && p[1] <= '9')))
                mod = *p++;
            if (*p == '[') {
                const char *q = strchr(p, ']');
                uint32_t len;
                if (q) {
                    len = static_cast<uint32_t>(q - p - 1);
                } else {
                    len = 0;
                }

                for (uint32_t i = 0; i < nops; i++)
                    if (op[i].name &&
                        common::intern_ents[op[i].name].len == len &&
                        !memcmp(common::intern_ents[op[i].name].s, p + 1, len))
                        idx = static_cast<int>(i);
                if (idx < 0)
                    for (uint32_t k = 0; k < a->nlabel; k++) {
                        const label *lb = &c->labels[a->labels[k]];

                        if (common::intern_ents[lb->name].len == len &&
                            !memcmp(common::intern_ents[lb->name].s, p + 1,
                                    len))
                            idx = static_cast<int>(nops + k);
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

                if (k >= a->nlabel)
                    codegen_fatal_report(e, loc,
                                         "invalid operand number %d in inline "
                                         "asm string (%u operands, %u labels)",
                                         idx, nops, a->nlabel);
                a64_print_label(rb, e->top_symbol, labels[k]);
                continue;
            }
            {
                const a64_asm_operand *o = &op[idx];

                if (o->fixed == 2)
                    o = &op[o->is_input_output];
                switch (o->kind) {
                case A64_ASM_OPERAND_VECTOR_REGISTER:
                    if (codegen_type_is_sve(c, o->type)) {
                        common::vtext_char_append(
                            rb,
                            static_cast<char>(
                                a64_asm_vector_register_letter(c, o->type)));
                        common::vtext_unsigned_append(rb, o->register_number);
                        break;
                    }
                    char selected;
                    if (mod == 'q' || mod == 'd' || mod == 's' || mod == 'h' ||
                        mod == 'b') {
                        selected = mod;
                    } else {
                        selected = 'v';
                    }
                    common::vtext_char_append(rb, selected);
                    common::vtext_unsigned_append(rb, o->register_number);
                    break;
                case A64_ASM_OPERAND_REGISTER:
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
                case A64_ASM_OPERAND_ZERO:
                    a64_register_name_append(rb, ZR, mod != 'w');
                    break;
                case A64_ASM_OPERAND_MEMORY:
                    common::vtext_char_append(rb, '[');
                    a64_register_name_append(rb, o->register_number, 1);
                    common::vtext_char_append(rb, ']');
                    break;
                case A64_ASM_OPERAND_IMMEDIATE:
                    if (o->value.kind == CODEGEN_VALUE_ADDRESS) {
                        codegen_reference_offset_append(
                            c, rb, o->value.reference,
                            static_cast<int64_t>(o->value.integer));
                    } else { /* clang prints a bare number, as the assembler reads it */
                        int64_t selected_2;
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

VPRIV void a64_asm_emit(codegen_context *e, uint32_t n)
{
    using namespace codegen;
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    const ast_asm_statement *a = &c->asms[x->a];
    uint32_t nops = a->nout + a->nin;
    a64_asm_operand *op;
    uint32_t clobs = 0, reserved = 0;
    uint32_t tramp[64];
    bool basic = nops == 0 && a->nclob == 0 && a->nlabel == 0;
    a64_abi_spill sp = {0};
    common::tbuf *rb = &e->raw;
    size_t start;
    int nvreg = 0, npreg = 0;

    if (!e->is_reachable)
        return;
    if (nops > 64 || a->nlabel > 64)
        codegen_fatal_report(e, x->loc, "too many asm operands");
    op = static_cast<a64_asm_operand *>(
        alloca((nops + 1) * sizeof(a64_asm_operand)));
    memset(op, 0, (nops + 1) * sizeof(a64_asm_operand));
    /* clobbered registers: keep temporaries out of them */
    for (auto clobber : a->clobbers_range()) {
        int r = a64_asm_clobber_register(c->strs[clobber - 1].s);

        if (r >= 0)
            clobs |= 1u << r;
        const char *cl = c->strs[clobber - 1].s;
        if (cl[0] && strchr("vqdshb", cl[0]) && atoi(cl + 1) >= 8 &&
            atoi(cl + 1) <= 15 && cl[1] >= '0' && cl[1] <= '9')
            e->saves_d8_d15 = true; /* (the prologue saves q8-q15) */
    }
    e->callee_saved_used |=
        clobs &
        ((1u << 29) -
         (1u
          << 19)); /* callee-saved ones it clobbers: the prologue saves them */
    for (int i = 0; i < CODEGEN_TEMPORARY_COUNT; i++)
        if ((clobs >> codegen_temporary_registers[i]) & 1) {
            if (e->temporaries_in_use & (1u << i)) {
                /* live across a clobber: save it */
                if (!sp.mask)
                    memset(&sp, 0, sizeof(sp));
                sp.slots[i] = a64_frame_slot_allocate(e, 8, 8);
                a64_record_emit_memory(e, A64_OP_ST, 3, 0,
                                       codegen_temporary_registers[i],
                                       A64_REGISTER_FRAME, sp.slots[i]);
                sp.mask |= 1u << i;
            } else {
                e->temporaries_in_use |= 1u << i;
                reserved |= 1u << i;
            }
        }
    /* outputs: lvalues and registers */
    for (uint32_t i = 0; i < a->nout; i++) {
        const ast_asm_operand *ao = &a->ops[i];
        const char *cs = c->strs[ao->constraint - 1].s;
        a64_asm_operand *o = &op[i];
        bool mem_ok = strpbrk(cs, "mQog") != nullptr,
             reg_ok = strpbrk(cs, "rg") != nullptr;
        uint32_t en = ao->expr;

        o->is_output = 1;
        o->is_input_output = strchr(cs, '+') != nullptr;
        o->type = N(en)->ty;
        o->name = ao->name;
        if ((codegen_type_is_vector(c, o->type) ||
             codegen_type_is_sve(c, o->type)) &&
            strpbrk(cs, "wxU")) {
            /* a vector in v16+ (an SVE predicate in p0+): loaded before the template if read, stored after it */
            o->kind = A64_ASM_OPERAND_VECTOR_REGISTER;
            o->register_number = a64_asm_sve_operand_register(
                e, x->loc, o->type, &nvreg, &npreg);
            o->lvalue = gen_lval(e, en);
            continue;
        }
        if (strpbrk(cs, "wxy") && !reg_ok)
            codegen_fatal_report(
                e, x->loc, "floating point asm operands are not supported");
        if (mem_ok && !reg_ok) {
            codegen_lvalue l = gen_lval(e, en);
            codegen_value av = laddr(e, &l);

            o->kind = A64_ASM_OPERAND_MEMORY;
            o->register_number = static_cast<uint8_t>(toreg(e, &av));
            continue;
        }
        o->kind = A64_ASM_OPERAND_REGISTER;
        o->lvalue = gen_lval(e, en);
        if (N(en)->op == cc::AST_NODE_VARIABLE &&
            codegen_symbol_is_local_variable(c, N(en)->a) &&
            codegen_symbol_binding_get(e, N(en)->a)->register_number != 0xff &&
            codegen_symbol_binding_get(e, N(en)->a)->kind ==
                CODEGEN_BINDING_SLOT) {
            o->fixed = 1;
            o->register_number =
                codegen_symbol_binding_get(e, N(en)->a)->register_number;
        }
        o->is_wide = codegen_type_is_wide(c, o->type);
        if (o->is_input_output) {
            codegen_lvalue l2 = o->lvalue;
            codegen_value v = load(e, &l2, o->type);

            o->value = v;
        }
    }
    /* inputs */
    for (uint32_t i = a->nout; i < nops; i++) {
        const ast_asm_operand *ao = &a->ops[i];
        const char *cs = c->strs[ao->constraint - 1].s;
        a64_asm_operand *o = &op[i];
        uint32_t en = ao->expr;
        bool reg_ok = strpbrk(cs, "rpg") != nullptr,
             mem_ok =
                 strpbrk(cs, "mQog") != nullptr; /* p: address in a register */
        int tied = -1;

        o->type = N(en)->ty;
        o->name = ao->name;
        for (const char *p = cs; *p; p++)
            if (*p >= '0' && *p <= '9')
                tied = atoi(p);
        if ((codegen_type_is_vector(c, o->type) ||
             codegen_type_is_sve(c, o->type)) &&
            strpbrk(cs, "wxU") && tied < 0) {
            codegen_value v = gen(e, en); /* the vector's address */

            toreg(e, &v);
            o->kind = A64_ASM_OPERAND_VECTOR_REGISTER;
            o->register_number = a64_asm_sve_operand_register(
                e, x->loc, o->type, &nvreg, &npreg);
            o->value = v;
            continue;
        }
        if (tied >= 0 && static_cast<uint32_t>(tied) < a->nout) {
            /* the input goes into the output's register */
            codegen_value v = gen(e, en);
            a64_asm_operand *to = &op[tied];

            val_free(e, &to->value);
            to->value = v;
            to->is_input_output = 1;
            o->kind = A64_ASM_OPERAND_REGISTER;
            o->register_number = 0xff;
            o->fixed = 2; /* alias of the output */
            o->is_input_output = static_cast<uint8_t>(tied);
            continue;
        }
        if (mem_ok && !reg_ok && !strpbrk(cs, "inIJKLMNZ")) {
            codegen_lvalue l;

            if (N(en)->op == cc::AST_NODE_CAST &&
                N(en)->aux == cc::AST_CAST_ARRAY_DECAY)
                en =
                    N(en)
                        ->a; /* an array as a memory operand: the array itself */
            l = gen_lval(e, en);
            codegen_value av = laddr(e, &l);

            o->kind = A64_ASM_OPERAND_MEMORY;
            o->register_number = static_cast<uint8_t>(toreg(e, &av));
            continue;
        }
        {
            codegen_value v = gen(e, en);
            bool imm = false;

            if (v.kind != CODEGEN_VALUE_CONSTANT &&
                v.kind != CODEGEN_VALUE_ADDRESS && !reg_ok && !mem_ok &&
                strpbrk(cs, "iInJKLMN")) {
                /* not a constant expression, but every bit known (clang: LLVM's known bits) */
                uint64_t k, kv;
                int w;
                if (codegen_type_is_integer(c, N(en)->ty)) {
                    w = static_cast<int>(codegen_type_size(c, N(en)->ty)) * 8;
                } else {
                    w = 0;
                }

                codegen_expression_known_bits(e, en, &k, &kv);
                if (w && w <= 64 && k == (w >= 64 ? ~0ull : (1ull << w) - 1)) {
                    val_free(e, &v);
                    v = codegen_value_constant(codegen_integer_truncate(
                        c, static_cast<i128>(kv), N(en)->ty));
                }
            }
            if (v.kind == CODEGEN_VALUE_CONSTANT ||
                v.kind == CODEGEN_VALUE_ADDRESS) {
                if (strchr(cs, 'Z') && v.kind == CODEGEN_VALUE_CONSTANT &&
                    v.integer == 0) {
                    o->kind = A64_ASM_OPERAND_ZERO;
                    continue;
                }
                for (const char *p = cs; *p; p++)
                    if (strchr("iInJKLMNsg", *p) &&
                        (v.kind == CODEGEN_VALUE_ADDRESS
                             ? (*p == 'i' || *p == 's' || *p == 'g')
                             : *p == 'g' || codegen_constraint_immediate_fits(
                                                *p, v.integer)))
                        imm = true;
            }
            if (imm) {
                o->kind = A64_ASM_OPERAND_IMMEDIATE;
                o->value = v;
                if (v.kind == CODEGEN_VALUE_ADDRESS)
                    codegen_reference_note(e, v.reference);
                continue;
            }
            if (!reg_ok && !strchr(cs, 'Z')) {
                if (mem_ok) {
                    /* a value for a memory operand: put it in a slot */
                    int64_t sl = a64_frame_slot_allocate(
                        e,
                        codegen_type_size(c, o->type)
                            ? codegen_type_size(c, o->type)
                            : 8,
                        16);
                    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                                        .align = 16,
                                        .offset = sl};
                    int r;

                    store(e, &l, o->type, &v);
                    val_free(e, &v);
                    r = treg(e);
                    a64_record_emit_immediate(e, A64_OP_ADDI, 1, r,
                                              A64_REGISTER_FRAME, sl);
                    o->kind = A64_ASM_OPERAND_MEMORY;
                    o->register_number = static_cast<uint8_t>(r);
                    continue;
                }
                codegen_fatal_report(e, x->loc,
                                     "impossible constraint in asm: '%s'", cs);
            }
            o->kind = A64_ASM_OPERAND_REGISTER;
            o->is_wide = codegen_type_is_wide(c, o->type);
            if (o->is_wide)
                toreg2(e, &v, codegen_type_is_signed(c, o->type));
            else
                toreg(e, &v);
            o->value = v;
            if (N(en)->op == cc::AST_NODE_VARIABLE &&
                codegen_symbol_is_local_variable(c, N(en)->a) &&
                codegen_symbol_binding_get(e, N(en)->a)->register_number !=
                    0xff &&
                codegen_symbol_binding_get(e, N(en)->a)->kind ==
                    CODEGEN_BINDING_SLOT) {
                o->fixed = 1;
                o->register_number =
                    codegen_symbol_binding_get(e, N(en)->a)->register_number;
            } else {
                o->register_number = v.register_number;
            }
        }
    }
    /* output registers */
    for (auto &operand : common::vspan(op, a->nout)) {
        a64_asm_operand *o = &operand;

        if (o->kind != A64_ASM_OPERAND_REGISTER)
            continue;
        if (o->is_input_output) {
            if (o->is_wide)
                toreg2(e, &o->value, false);
            else if (o->value.kind != CODEGEN_VALUE_REGISTER)
                toreg(e, &o->value);
            if (!o->fixed)
                o->register_number = o->value.register_number;
        } else if (!o->fixed) {
            o->register_number = static_cast<uint8_t>(treg(e));
            o->value = codegen_value_register(o->register_number);
            if (o->is_wide) {
                o->value.kind = CODEGEN_VALUE_REGISTER_PAIR;
                o->value.register_high = static_cast<uint8_t>(treg(e));
            }
        }
    }
    /* fixed registers last, so evaluating the others cannot clobber them */
    for (auto &operand : common::vspan(op, nops)) {
        a64_asm_operand *o = &operand;

        if (o->fixed == 1 && (o->is_input_output || !o->is_output) &&
            o->value.kind != CODEGEN_VALUE_NONE)
            a64_record_emit_move(e, 1, o->register_number,
                                 o->value.register_number);
    }
    /* asm goto with outputs: the labels go through trampolines that store them */
    for (uint32_t k = 0; k < a->nlabel; k++) {
        if (a->nout) {
            tramp[k] = a64_label_new(e);
        } else {
            tramp[k] = user_label(e, a->labels[k]);
        }
    }
    /* vector operands into their registers, last so no call in between clobbers them */
    for (auto &operand : common::vspan(op, nops)) {
        a64_asm_operand *o = &operand;
        int q = a64_asm_vector_register_letter(c, o->type);

        if (o->kind != A64_ASM_OPERAND_VECTOR_REGISTER)
            continue;
        if (!o->is_output) {
            a64_asm_vector_access_emit(e, "ldr", q, o->register_number,
                                       o->value.register_number);
            val_free(e, &o->value);
        } else if (o->is_input_output) {
            codegen_lvalue l2 = o->lvalue;
            codegen_value av = laddr(e, &l2);
            int r = toreg(e, &av);

            a64_asm_vector_access_emit(e, "ldr", q, o->register_number, r);
            val_free(e, &av);
        }
    }
    /* the template */
    start = rb->n;
    /* fp clobbered: x29 pushed around the text, so the frame record stays
       valid (the epilogue restores sp from it) */
    bool keep_fp = (clobs >> 29 & 1) && !a->nlabel;
    if (keep_fp)
        common::vtext_string_append(rb, "str\tx29, [sp, #-16]!\n\t");
    a64_asm_template_append(e, rb, a, x->loc, op, tramp);
    if (keep_fp)
        common::vtext_string_append(rb, "\n\tldr\tx29, [sp], #16");
    {
        a64_record *i = a64_record_emit(e, A64_OP_RAW);

        i->offset = static_cast<int32_t>(start);
        i->reference = static_cast<uint32_t>(rb->n - start);
        i->condition = 1;
        /*
		 * Extended asm reads and writes only its operands and clobbers:
		 * the registers go after the text (cond 2, A64_RAW_HAS_REGISTER_MASKS) for opt.c.
		 * Basic asm and asm goto (its labels need what is live there)
		 * stay unknown.
		 */
        if (!basic && !a->nlabel) {
            uint64_t m[2] = {(1ull << 18) | (1ull << 29) | (1ull << 30),
                             clobs}; /* reads, writes */

            for (const auto &operand : common::vspan(op, nops)) {
                const a64_asm_operand *o = &operand;
                uint64_t r;

                if (o->kind == A64_ASM_OPERAND_MEMORY) {
                    m[0] |= 1ull << o->register_number;
                    continue;
                }
                if (o->kind != A64_ASM_OPERAND_REGISTER ||
                    o->register_number == 0xff)
                    continue;
                r = 1ull << o->register_number;
                if (o->value.kind == CODEGEN_VALUE_REGISTER_PAIR)
                    r |= 1ull << o->value.register_high;
                if (o->is_output)
                    m[1] |= r;
                if (!o->is_output || o->is_input_output)
                    m[0] |= r;
            }
            common::vtext_append(rb, reinterpret_cast<const char *>(m),
                                 sizeof(m));
            i->condition = A64_RAW_HAS_REGISTER_MASKS;
        }
    }
    for (auto &operand : common::vspan(op, a->nout)) {
        a64_asm_operand *o = &operand;

        if (o->kind == A64_ASM_OPERAND_VECTOR_REGISTER) {
            codegen_lvalue l2 = o->lvalue;
            codegen_value av = laddr(e, &l2);
            int r = toreg(e, &av);

            a64_asm_vector_access_emit(
                e, "str", a64_asm_vector_register_letter(c, o->type),
                o->register_number, r);
            val_free(e, &av);
        }
    }
    /* fixed output registers back into their temporaries */
    for (auto &operand : common::vspan(op, a->nout)) {
        a64_asm_operand *o = &operand;

        if (o->kind == A64_ASM_OPERAND_REGISTER && o->fixed == 1) {
            if (o->value.kind != CODEGEN_VALUE_REGISTER) {
                o->value = codegen_value_register(treg(e));
            }
            a64_record_emit_move(e, 1, o->value.register_number,
                                 o->register_number);
        }
    }
    if (sp.mask)
        a64_abi_temporaries_restore(e, &sp);
    e->temporaries_in_use &= ~reserved;
    /* store the outputs (on the fallthrough path and through each trampoline) */
    {
        uint32_t lafter;
        if (a->nlabel && a->nout) {
            lafter = a64_label_new(e);
        } else {
            lafter = 0;
        }

        for (int pass = 0; pass <= static_cast<int>(a->nout ? a->nlabel : 0);
             pass++) {
            if (pass > 0) {
                e->label_reference_counts[tramp[pass - 1]] |=
                    CODEGEN_LABEL_EXTERNAL; /* (the asm jumps here) */
                a64_label_define_forced(e, tramp[pass - 1]);
            }
            for (auto &operand : common::vspan(op, a->nout)) {
                a64_asm_operand *o = &operand;

                if (o->kind != A64_ASM_OPERAND_REGISTER)
                    continue;
                {
                    codegen_value v = o->value;
                    codegen_lvalue l = o->lvalue;

                    store(e, &l, o->type, &v);
                }
            }
            if (pass > 0)
                a64_jump_emit(e, user_label(e, a->labels[pass - 1]));
            else if (lafter)
                a64_jump_emit(e, lafter);
        }
        if (lafter)
            deflabel(e, lafter);
    }
    for (auto &operand : common::vspan(op, nops)) {
        a64_asm_operand *o = &operand;

        if (o->kind == A64_ASM_OPERAND_REGISTER && o->fixed != 2)
            val_free(e, &o->value);
        if (o->kind == A64_ASM_OPERAND_MEMORY)
            tfree(e, o->register_number);
        if (o->is_output && o->kind == A64_ASM_OPERAND_REGISTER)
            lfree(e, &o->lvalue);
    }
    /* asm goto without outputs: the labels are branch targets */
    if (!a->nout)
        for (auto entry : common::vspan(tramp, a->nlabel)) {
            a64_label_edge_add(e, entry);
            e->label_reference_counts[entry]++;
            e->label_reference_counts[entry] |= CODEGEN_LABEL_EXTERNAL;
        }
}
