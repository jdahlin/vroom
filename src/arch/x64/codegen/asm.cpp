/* vcc code generator, x86-64: inline asm in AT&T syntax (for -S) */
#include <array>
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

/* the register a clobber or register variable names (with or without %), -1 for none */
VPRIV int x64_asm_register_find(const char *s)
{
    if (*s == '%')
        s++;
    /* The legacy registers have one letter family and a small set of width
	 * spellings. Decode them directly instead of searching four name tables. */
    if ((s[0] == 'r' || s[0] == 'e') && s[1] && s[2] && !s[3]) {
        const char *p = s + 1;
        if (p[1] == 'x') {
            switch (p[0]) {
            case 'a':
                return RAX;
            case 'c':
                return RCX;
            case 'd':
                return RDX;
            case 'b':
                return RBX;
            }
        } else if (p[1] == 'p') {
            if (p[0] == 's')
                return RSP;
            if (p[0] == 'b')
                return RBP;
        } else if (p[1] == 'i') {
            if (p[0] == 's')
                return RSI;
            if (p[0] == 'd')
                return RDI;
        }
    }
    if (s[0] && s[1]) {
        int r;
        if (s[0] == 'a') {
            r = RAX;
        } else if (s[0] == 'c') {
            r = RCX;
        } else if (s[0] == 'd') {
            r = RDX;
        } else if (s[0] == 'b') {
            r = RBX;
        } else {
            r = -1;
        }
        if (r >= 0 && (s[1] == 'x' || s[1] == 'l' || s[1] == 'h') && !s[2])
            return r;
        if ((s[0] == 's' || s[0] == 'b' || s[0] == 'd') &&
            (s[1] == 'p' || s[1] == 'i') && (!s[2] || (s[2] == 'l' && !s[3]))) {
            if (s[0] == 's') {
                if (s[1] == 'p') {
                    return RSP;
                } else {
                    return RSI;
                }
            }
            if (s[0] == 'b' && s[1] == 'p')
                return RBP;
            if (s[0] == 'd' && s[1] == 'i')
                return RDI;
        }
    }
    if (s[0] == 'r' && s[1] >= '0' && s[1] <= '9') {
        int r = atoi(s + 1);

        if (r >= 8 && r <= 15) {
            return r;
        } else {
            return -1;
        }
    }
    if (s[0] == 'x' && s[1] == 'm' && s[2] == 'm') {
        int r = atoi(s + 3);

        if (r >= 0 && r <= 15) {
            return XMM0 + r;
        } else {
            return -1;
        }
    }
    return -1;
}

/* a register's name for an operand of size bytes; h: the high byte (ah ...) */
static void x64_asm_register_append(common::tbuf *b, int r, int size, bool h)
{
    static const auto n64 = std::to_array<const char *const>(
        {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"});
    static const auto n32 = std::to_array<const char *const>(
        {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"});
    static const auto n16 = std::to_array<const char *const>(
        {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"});
    static const auto n8 = std::to_array<const char *const>(
        {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"});
    static const auto nh =
        std::to_array<const char *const>({"ah", "ch", "dh", "bh"});

    common::vtext_char_append(b, '%');
    if (r >= XMM0) {
        common::vtext_string_append(b, "xmm");
        common::vtext_unsigned_append(b, static_cast<uint64_t>(r - XMM0));
        return;
    }
    if (h && r < 4) {
        common::vtext_string_append(b, nh[static_cast<size_t>(r)]);
        return;
    }
    if (r < 8) {
        const char *selected;
        if (size == 8) {
            selected = n64[static_cast<size_t>(r)];
        } else if (size == 4) {
            selected = n32[static_cast<size_t>(r)];
        } else if (size == 2) {
            selected = n16[static_cast<size_t>(r)];
        } else {
            selected = n8[static_cast<size_t>(r)];
        }
        common::vtext_string_append(b, selected);
        return;
    }
    common::vtext_char_append(b, 'r');
    common::vtext_unsigned_append(b, static_cast<uint64_t>(r));
    if (size != 8)
        common::vtext_char_append(b, size == 4 ? 'd' : size == 2 ? 'w' : 'b');
}

/* a local label of this function, as print.c names it */
static void x64_asm_label_append(codegen_context *e, common::tbuf *b,
                                 uint32_t l)
{
    common::vtext_string_append(b, ".LBB");
    common::vtext_unsigned_append(b, e->walk_state->function_symbol);
    common::vtext_char_append(b, '_');
    common::vtext_unsigned_append(b, l);
}

/* a memory operand as AT&T text; mark: a local's displacement is the printer's to place (the
   Windows frame: X_ASMFRAME, then the offset below the save area) */
static void x64_asm_memory_append(cc::Context *c, common::tbuf *b,
                                  const codegen_lvalue *l, bool mark)
{
    if (l->kind == CODEGEN_LVALUE_SYMBOL) {
        codegen_reference_offset_append(c, b, l->reference, l->offset);
        common::vtext_string_append(b, "(%rip)");
        return;
    }
    if (mark && l->kind == CODEGEN_LVALUE_FRAME && l->offset < 0)
        common::vtext_char_append(b, X_ASMFRAME);
    if (l->offset)
        common::vtext_signed_append(b, l->offset);
    common::vtext_char_append(b, '(');
    /* Resolve negative frame offsets after all local alignments are known. */
    if (l->kind == CODEGEN_LVALUE_FRAME && l->offset < 0)
        common::vtext_char_append(b, 0);
    else
        x64_asm_register_append(
            b, l->kind == CODEGEN_LVALUE_FRAME ? RBP : l->register_number, 8,
            false);
    common::vtext_char_append(b, ')');
}

static bool x64_asm_immediate_fits(int ch, i128 v)
{
    switch (ch) {
    case 'i':
    case 'n':
    case 'g':
        return true;
    case 'e':
    case 'Z':
        return ch == 'e' ? v >= INT32_MIN && v <= INT32_MAX
                         : v >= 0 && v <= UINT32_MAX;
    case 'I':
        return v >= 0 && v <= 31;
    case 'J':
        return v >= 0 && v <= 63;
    case 'K':
        return v >= -128 && v <= 127;
    case 'L':
        return v == 0xff || v == 0xffff || v == 0xffffffff;
    case 'M':
        return v >= 0 && v <= 3;
    case 'N':
        return v >= 0 && v <= 255;
    case 'O':
        return v >= 0 && v <= 127;
    default:
        return false;
    }
}

/* a callee-saved register the asm uses: saved by the prologue */
VPRIV void x64_callee_save_use(codegen_context *e, int r)
{
    x64_lowering_context *X = e->x64_context;

    X->csmask |= UINT64_C(1) << r;
    if (r == R12 && e->walk_state->frame_alignment > 16)
        codegen_fatal_report(e, e->current_location,
                             "x86-64: asm using r12 in a function with locals "
                             "aligned above 16 is not supported");
    if (X->winframe)
        return; /* (print.c saves what the body writes) */
    if (r == RBX || (r == RBP && X->stack_pointer_frame) ||
        (r >= R12 && r <= R15)) {
        if (!X->callee_save_slots[r])
            X->callee_save_slots[r] = walk_slot_permanent(e, 8, 8);
    }
}

namespace codegen
{

VPRIV void x64_asm_template_append(codegen_context *e, common::tbuf *rb,
                                   const ast_asm_statement *a, uint32_t loc,
                                   const X64AsmOperand *op, uint32_t nplus,
                                   const uint32_t *labels, uint32_t serial)
{
    cc::Context *c = e->compile_context;
    x64_lowering_context *X = e->x64_context;
    const char *tp = c->strs[a->tmpl - 1].s;
    uint32_t nops = a->nout + a->nin;
    bool basic = !a->extended;

    if (basic) {
        common::vtext_char_append(rb, '\t');
        for (const char *p = tp; *p; p++) {
            common::vtext_char_append(rb, *p);
            if (*p == '\n' && p[1])
                common::vtext_char_append(rb, '\t');
        }
    } else {
        int alt = 0;

        common::vtext_char_append(rb, '\t');
        for (const char *p = tp; *p; p++) {
            char mod = 0;
            int idx = -1;

            if (*p == '{' && !alt) {
                alt = 1;
                continue;
            }
            if (*p == '|' && alt == 1) {
                alt = 2;
                continue;
            }
            if (*p == '}' && alt) {
                alt = 0;
                continue;
            }
            if (alt == 2)
                continue;
            if (*p != '%') {
                common::vtext_char_append(rb, *p);
                if (*p == '\n' && p[1])
                    common::vtext_char_append(rb, '\t');
                continue;
            }
            p++;
            if (*p == '%') {
                common::vtext_char_append(rb, '%');
                continue;
            }
            if (*p == '=') {
                common::vtext_unsigned_append(
                    rb, (static_cast<uint64_t>(e->top_symbol) << 32) | serial);
                continue;
            }
            if (*p == '{' || *p == '|' || *p == '}') {
                common::vtext_char_append(rb, *p);
                continue;
            }
            if (*p && strchr("bwkqhcPalzVHn", *p) &&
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
            if (mod == 'l') {
                uint32_t k = static_cast<uint32_t>(idx) - nops - nplus;

                if (k >= a->nlabel)
                    codegen_fatal_report(
                        e, loc,
                        "invalid operand number %d in inline asm string", idx);
                x64_asm_label_append(e, rb, labels[k]);
                continue;
            }
            if (static_cast<uint32_t>(idx) >= nops) {
                uint32_t extra = static_cast<uint32_t>(idx) - nops;
                idx = -1;
                for (uint32_t j = 0; j < a->nout; j++)
                    if (op[j].is_input_output && !extra--) {
                        idx = static_cast<int>(j);
                        break;
                    }
                if (idx < 0)
                    codegen_fatal_report(e, loc,
                                         "invalid inline asm operand number");
            }
            {
                const X64AsmOperand *o = &op[idx];

                if (o->tied_output >= 0)
                    o = &op[o->tied_output];
                switch (o->kind) {
                case X64_ASM_OPERAND_REGISTER: {
                    int sz;
                    if (mod == 'b' || mod == 'h') {
                        sz = 1;
                    } else if (mod == 'w') {
                        sz = 2;
                    } else if (mod == 'k') {
                        sz = 4;
                    } else if (mod == 'q') {
                        sz = 8;
                    } else if (o->size > 8 || o->size < 1) {
                        sz = 8;
                    } else if (o->size == 3) {
                        sz = 4;
                    } else if (o->size > 4) {
                        sz = 8;
                    } else {
                        sz = o->size;
                    }

                    if (mod == 'a') {
                        common::vtext_char_append(rb, '(');
                        x64_asm_register_append(rb, o->register_number, 8,
                                                false);
                        common::vtext_char_append(rb, ')');
                    } else if (mod == 'z') {
                        char selected_5;
                        if (sz == 8) {
                            selected_5 = 'q';
                        } else if (sz == 4) {
                            selected_5 = 'l';
                        } else if (sz == 2) {
                            selected_5 = 'w';
                        } else {
                            selected_5 = 'b';
                        }
                        common::vtext_char_append(rb, selected_5);
                    } else {
                        x64_asm_register_append(rb, o->register_number, sz,
                                                mod == 'h');
                    }
                    break;
                }
                case X64_ASM_OPERAND_MEMORY:
                    x64_asm_memory_append(
                        c, rb, &o->lvalue,
                        X->winframe && e->walk_state->frame_alignment <= 16);
                    break;
                case X64_ASM_OPERAND_X87: {
                    const char *selected_6;
                    if (o->register_number) {
                        selected_6 = "%st(1)";
                    } else {
                        selected_6 = "%st";
                    }
                    common::vtext_string_append(rb, selected_6);
                } break;
                case X64_ASM_OPERAND_IMMEDIATE:
                    if (mod != 'c' && mod != 'P' && mod != 'a' && mod != 'n')
                        common::vtext_char_append(rb, '$');
                    if (o->value.kind == CODEGEN_VALUE_ADDRESS)
                        codegen_reference_offset_append(
                            c, rb, o->value.reference,
                            static_cast<int64_t>(o->value.integer)),
                            mod == 'a'
                                ? common::vtext_string_append(rb, "(%rip)")
                                : (void)0; /* (clang: %a of a symbol is RIP-relative) */
                    else
                        common::vtext_signed_append(
                            rb, mod == 'n'
                                    ? static_cast<int64_t>(
                                          0 - static_cast<uint64_t>(
                                                  o->value.integer))
                                    : static_cast<int64_t>(o->value.integer));
                    break;
                }
            }
        }
    }
}

VPRIV bool x64_asm_immediate_check(int ch, i128 v)
{
    return x64_asm_immediate_fits(ch, v);
}

VPRIV int x64_asm_register_lookup(const char *s)
{
    return x64_asm_register_find(s);
}

VPRIV void x64_asm_flag_output_append(common::tbuf *rb, const char *condition,
                                      int r)
{
    common::vtext_string_append(rb, "\n\tset");
    common::vtext_string_append(rb, condition);
    common::vtext_char_append(rb, ' ');
    x64_asm_register_append(rb, r, 1, false);
    common::vtext_string_append(rb, "\n\tmovzbl ");
    x64_asm_register_append(rb, r, 1, false);
    common::vtext_string_append(rb, ", ");
    x64_asm_register_append(rb, r, 4, false);
}

} // namespace codegen
