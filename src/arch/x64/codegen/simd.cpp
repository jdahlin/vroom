/*
 * simd.cpp: GNU vector operations on 16-byte vectors as SSE2 instructions,
 * in place of the walker's lane-by-lane loop (codegen/walk/expression.cpp,
 * walk_vector_lanes_emit).  The operands are loaded into xmm temporaries from
 * the vectors' addresses, one instruction (a few for the predicates SSE2 does
 * not have) is applied, and the result is stored to its frame object.  What
 * SSE2 cannot express stays lane by lane.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"
#include "x86-stencils.h"

module codegen;

import :internal;
import :x64;
import :walk;

extern "C++" {

namespace codegen
{

/* how an operation is done: op on (xmm a, xmm b), the operands swapped, the
   result inverted; both signs flipped first for an unsigned order */
struct X64SimdPlan {
    const char *op;
    bool swap, invert, bias;
};

static const char *x64_simd_by_width(unsigned size, const char *b,
                                     const char *w, const char *d,
                                     const char *q)
{
    switch (size) {
    case 1:
        return b;
    case 2:
        return w;
    case 4:
        return d;
    case 8:
        return q;
    default:
        return nullptr;
    }
}

static X64SimdPlan x64_simd_float_plan(int op, bool single)
{
    X64SimdPlan p = {};
    switch (op) {
    case lex::LexTokenPlus: {
        if (single) {
            p.op = "addps";
        } else {
            p.op = "addpd";
        }
    } break;
    case lex::LexTokenMinus: {
        if (single) {
            p.op = "subps";
        } else {
            p.op = "subpd";
        }
    } break;
    case lex::LexTokenStar: {
        if (single) {
            p.op = "mulps";
        } else {
            p.op = "mulpd";
        }
    } break;
    case lex::LexTokenSlash: {
        if (single) {
            p.op = "divps";
        } else {
            p.op = "divpd";
        }
    } break;
    case lex::LexTokenEqualEqual: {
        if (single) {
            p.op = "cmpeqps";
        } else {
            p.op = "cmpeqpd";
        }
    } break;
    case lex::LexTokenExclamationEqual: {
        if (single) {
            p.op = "cmpneqps";
        } else {
            p.op = "cmpneqpd";
        }
    } break;
    case lex::LexTokenLess:
    case lex::LexTokenGreater: {
        if (single) {
            p.op = "cmpltps";
        } else {
            p.op = "cmpltpd";
        }
    }
        p.swap = op == lex::LexTokenGreater;
        break;
    case lex::LexTokenLessEqual:
    case lex::LexTokenGreaterEqual: {
        if (single) {
            p.op = "cmpleps";
        } else {
            p.op = "cmplepd";
        }
    }
        p.swap = op == lex::LexTokenGreaterEqual;
        break;
    default:
        break;
    }
    return p;
}

static X64SimdPlan x64_simd_integer_plan(int op, unsigned size, bool is_signed)
{
    X64SimdPlan p = {};
    switch (op) {
    case lex::LexTokenPlus:
        p.op = x64_simd_by_width(size, "paddb", "paddw", "paddd", "paddq");
        break;
    case lex::LexTokenMinus:
        p.op = x64_simd_by_width(size, "psubb", "psubw", "psubd", "psubq");
        break;
    case lex::LexTokenStar:
        /* SSE2 has no pmulld: x64_simd_multiply_dwords */
        p.op = x64_simd_by_width(size, nullptr, "pmullw", "pmuludq", nullptr);
        break;
    case lex::LexTokenAmpersand:
        p.op = "pand";
        break;
    case lex::LexTokenPipe:
        p.op = "por";
        break;
    case lex::LexTokenCaret:
        p.op = "pxor";
        break;
    case lex::LexTokenEqualEqual:
    case lex::LexTokenExclamationEqual:
        p.op =
            x64_simd_by_width(size, "pcmpeqb", "pcmpeqw", "pcmpeqd", nullptr);
        p.invert = op == lex::LexTokenExclamationEqual;
        break;
    case lex::LexTokenLess:
    case lex::LexTokenGreater:
    case lex::LexTokenLessEqual:
    case lex::LexTokenGreaterEqual:
        /* only "greater" exists: a < b is b > a, a <= b is not a > b */
        p.op =
            x64_simd_by_width(size, "pcmpgtb", "pcmpgtw", "pcmpgtd", nullptr);
        p.swap = op == lex::LexTokenLess || op == lex::LexTokenGreaterEqual;
        p.invert =
            op == lex::LexTokenLessEqual || op == lex::LexTokenGreaterEqual;
        p.bias = !is_signed;
        break;
    case lex::LexTokenLessLess:
        p.op = x64_simd_by_width(size, nullptr, "psllw", "pslld", "psllq");
        break;
    case lex::LexTokenGreaterGreater:
        if (is_signed)
            p.op = x64_simd_by_width(size, nullptr, "psraw", "psrad", nullptr);
        else
            p.op = x64_simd_by_width(size, nullptr, "psrlw", "psrld", "psrlq");
        break;
    default:
        break;
    }
    return p;
}

static X64SimdPlan x64_simd_plan_for(CodegenContext *e, int op,
                                     cc::AstQualifiedType vt, bool a_vector,
                                     bool b_vector, bool unary,
                                     unsigned width = 16)
{
    cc::Unit *c = e->compile_context;
    X64SimdPlan none = {};
    cc::AstQualifiedType et = ast_type(c, vt)->base;
    auto size = static_cast<unsigned>(codegen_type_size(c, et));
    bool shift =
        op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater;

    if (x64_target_has_no_simd(e) || codegen_type_size(c, vt) != width ||
        codegen_type_is_bool_vector(c, vt) || walk_type_is_wide(c, et))
        return none;
    if (codegen_type_is_float(c, et)) {
        /* (float and double only; a scalar operand stays lane by lane) */
        if (unary || !a_vector || !b_vector || (size != 4 && size != 8) ||
            walk_type_is_in_memory(e, et))
            return none;
        return x64_simd_float_plan(op, size == 4);
    }
    if (unary) {
        X64SimdPlan p = {};
        if (op == lex::LexTokenTilde)
            p = x64_simd_integer_plan(lex::LexTokenCaret, size, true);
        else if (op == lex::LexTokenMinus)
            p = x64_simd_integer_plan(lex::LexTokenMinus, size, true);
        return p;
    }
    /* a shift takes one count for every lane */
    if (shift && (!a_vector || b_vector))
        return none;
    return x64_simd_integer_plan(op, size, walk_type_is_signed(c, et));
}

bool x64_vector_operation_exists(CodegenContext *e, int op,
                                 cc::AstQualifiedType vt, bool a_vector,
                                 bool b_vector, bool unary)
{
    return x64_simd_plan_for(e, op, vt, a_vector, b_vector, unary).op !=
           nullptr;
}

const char *x64_prefetch_name(int kind)
{
    static constexpr const char *const names[] = {
        "prefetchnta", "prefetcht2", "prefetcht1", "prefetcht0", "prefetchw"};

    return names[static_cast<size_t>(kind)];
}

/* ---- shuffles: a __builtin_shufflevector of two 16-byte vectors, as the 16
 * source bytes it takes (0-15 the first operand, 16-31 the second, -1 any) */

enum class X64ShuffleKind : uint8_t {
    X64ShuffleNone,
    X64ShuffleUnpack, /* punpckl/h of lanes `width` wide */
    X64ShuffleDwords, /* pshufd */
    X64ShufflePairs,  /* shufps: two dwords of each source */
    X64ShuffleLow,    /* pshuflw */
    X64ShuffleHigh,   /* pshufhw */
    X64ShuffleRotate, /* 16 consecutive bytes of the two */
    X64ShuffleEven    /* the even lanes `width` wide of both */
};
using enum X64ShuffleKind;

struct X64ShufflePlan {
    X64ShuffleKind kind;
    int first, second; /* the operands used: 0 or 1 */
    int width;         /* unpack and even: lane bytes; rotate: the start */
    int control;
    bool high;
};

static bool x64_shuffle_byte_is(int have, int want)
{
    return have < 0 || have == want;
}

static bool x64_shuffle_unpack_matches(const int *bytes,
                                       const X64ShufflePlan *p)
{
    int base = 0;
    if (p->high)
        base = 8;
    for (int i = 0; i < 16; i++) {
        int lane = i / p->width;
        int operand = p->first;
        if (lane & 1)
            operand = p->second;
        int want = operand * 16 + base + (lane / 2) * p->width + i % p->width;
        if (!x64_shuffle_byte_is(bytes[i], want))
            return false;
    }
    return true;
}

/* the source of the `width`-byte lane at i, as operand * lanes + lane;
   -1 any, -2 not a whole aligned lane */
static int x64_shuffle_lane(const int *bytes, int i, int width)
{
    int lane = -1;
    for (int k = 0; k < width; k++) {
        int b = bytes[i * width + k];
        if (b < 0)
            continue;
        if (b % width != k || (lane >= 0 && lane != b / width))
            return -2;
        lane = b / width;
    }
    return lane;
}

/* four lanes at `from` taken from the four at `from` of one operand: their
   control byte */
static bool x64_shuffle_control(const int *bytes, int width, int from,
                                int *operand, int *control)
{
    int lanes = 16 / width;
    *operand = -1;
    *control = 0;
    for (int i = 0; i < 4; i++) {
        int s = x64_shuffle_lane(bytes, from + i, width);
        int pick = i;
        if (s == -2)
            return false;
        if (s >= 0) {
            pick = s % lanes - from;
            if (pick < 0 || pick > 3 ||
                (*operand >= 0 && *operand != s / lanes))
                return false;
            *operand = s / lanes;
        }
        *control |= pick << (2 * i);
    }
    *operand = std::max(*operand, 0);
    return true;
}

static bool x64_shuffle_words_keep(const int *bytes, int from, int operand)
{
    for (int i = from * 2; i < from * 2 + 8; i++)
        if (!x64_shuffle_byte_is(bytes[i], operand * 16 + i))
            return false;
    return true;
}

static X64ShufflePlan x64_shuffle_plan_for(const int *bytes)
{
    X64ShufflePlan p = {};

    for (p.width = 1; p.width <= 8; p.width *= 2)
        for (int pair = 0; pair < 8; pair++) {
            p.first = pair & 1;
            p.second = (pair >> 1) & 1;
            p.high = pair >> 2;
            if (x64_shuffle_unpack_matches(bytes, &p)) {
                p.kind = X64ShuffleUnpack;
                return p;
            }
        }
    p = {};
    if (x64_shuffle_control(bytes, 4, 0, &p.first, &p.control)) {
        p.kind = X64ShuffleDwords;
        return p;
    }
    {
        int low = 0, high = 0;
        bool pairs = true;
        p.first = p.second = -1;
        for (int i = 0; i < 4; i++) {
            int s = x64_shuffle_lane(bytes, i, 4);
            int *operand = &p.first;
            if (i >= 2)
                operand = &p.second;
            if (s == -1)
                continue;
            if (s < 0 || (*operand >= 0 && *operand != s / 4)) {
                pairs = false;
                break;
            }
            *operand = s / 4;
            if (i < 2)
                low |= (s % 4) << (2 * i);
            else
                high |= (s % 4) << (2 * (i - 2));
        }
        if (pairs) {
            common::keep_max(p.first, 0);
            common::keep_max(p.second, 0);
            p.control = low | (high << 4);
            p.kind = X64ShufflePairs;
            return p;
        }
    }
    if (x64_shuffle_control(bytes, 2, 0, &p.first, &p.control) &&
        x64_shuffle_words_keep(bytes, 4, p.first)) {
        p.kind = X64ShuffleLow;
        return p;
    }
    if (x64_shuffle_control(bytes, 2, 4, &p.first, &p.control) &&
        x64_shuffle_words_keep(bytes, 0, p.first)) {
        p.kind = X64ShuffleHigh;
        return p;
    }
    for (int pair = 0; pair < 4; pair++) {
        p.first = pair & 1;
        p.second = pair >> 1;
        for (int start = 1; start < 16; start++) {
            bool match = true;
            for (int i = 0; i < 16; i++) {
                int at = start + i;
                int want = p.first * 16 + at;
                if (at >= 16)
                    want = p.second * 16 + at - 16;
                match = match && x64_shuffle_byte_is(bytes[i], want);
            }
            if (match) {
                p.width = start;
                p.kind = X64ShuffleRotate;
                return p;
            }
        }
        for (int width = 1; width <= 2; width++) {
            bool match = true;
            for (int i = 0; i < 16; i++) {
                int half = p.first;
                if (i >= 8)
                    half = p.second;
                int want =
                    half * 16 + 2 * width * ((i % 8) / width) + i % width;
                match = match && x64_shuffle_byte_is(bytes[i], want);
            }
            if (match) {
                p.width = width;
                p.kind = X64ShuffleEven;
                return p;
            }
        }
    }
    p.kind = X64ShuffleNone;
    return p;
}

bool x64_vector_shuffle_exists(CodegenContext *e, const int *bytes)
{
    return !x64_target_has_no_simd(e) &&
           x64_shuffle_plan_for(bytes).kind != X64ShuffleNone;
}

/* ---- builtins that are one instruction (frontend/x86-instructions.h) */

using X64Form = frontend::X86InstructionForm;
using X64Instruction = frontend::X86Instruction;

/* frontend/x86-stencil-names.h's spellings, by row, without "__builtin_" */
const char *x64_x86_stencil_name(unsigned row)
{
    if (row >= frontend::x86_stencil_names.size())
        return "";
    return frontend::x86_stencil_names[row].name + strlen("__builtin_");
}

/* ---- builtins that are a stencil of clang's code (tools/gen-x86stencils.py) */

/* (the tables are x86-stencils.h's) */
static const uint8_t *x64_stencil_bytes()
{
    return static_cast<const uint8_t *>(
        static_cast<const void *>(x64_stencil_words.data()));
}

/* whether the target has the features: names joined by ',' (all of) and '|'
   (one of), with parentheses */
static bool x64_stencil_features(const char *&p, const X86Features &have)
{
    bool any = false, all = true;

    for (;;) {
        bool one = true;
        if (*p == '(') {
            p++;
            one = x64_stencil_features(p, have);
            if (*p == ')')
                p++;
        } else {
            std::array<char, 32> name;
            size_t n = strcspn(p, ",|()");
            if (n && n < sizeof name) {
                memcpy(name.data(), p, n);
                name[n] = 0;
                int bit = x64::x86_feature_find(name.data());
                one = bit >= 0 &&
                      x64::x86_feature_has(have, static_cast<unsigned>(bit));
            }
            p += n;
        }
        all = all && one;
        if (*p == ',') {
            p++;
            continue;
        }
        any = any || all;
        if (*p != '|')
            return any;
        p++;
        all = true;
    }
}

/* the group of row's builtin with the variant for `key` and its place in it,
   or NULL */
static const X64StencilGroup *x64_stencil_find(unsigned row, uint32_t key,
                                               unsigned *variant)
{
    unsigned first = 0;
    for (unsigned i = 0; i < row; i++)
        first += x64_stencil_kinds[x64_stencil_rows[i]].groups;

    unsigned count = x64_stencil_kinds[x64_stencil_rows[row]].groups;
    for (unsigned i = 0; i < count; i++) {
        const X64StencilGroup *g = &x64_stencil_groups[first + i];
        const X64StencilShape *shape = &x64_stencil_shapes[g->shape];
        unsigned before = 0;

        for (unsigned k = 0; k < shape->ranges; k++) {
            const X64StencilKey *range = &x64_stencil_keys[shape->keys + k];

            if (key >= range->key && key - range->key < range->keys) {
                *variant = before + (key - range->key);
                return g;
            }
            before += range->keys;
        }
    }
    return nullptr;
}

/* code as .byte lines */
static void x64_stencil_bytes_append(common::Buffer *rb, const uint8_t *code,
                                     unsigned length)
{
    for (unsigned i = 0; i < length; i += 16) {
        common::vtext_string_append(rb, "\t.byte\t");
        for (unsigned k = i; k < length && k < i + 16; k++) {
            if (k != i)
                common::vtext_char_append(rb, ',');
            common::vtext_unsigned_append(rb, code[k]);
        }
        common::vtext_char_append(rb, '\n');
    }
}

bool x86_builtin_available(const char *name, size_t length,
                           const X86Features &have)
{
    for (const X64Instruction &in : frontend::x86_instructions) {
        if (strlen(in.name) != length || memcmp(in.name, name, length))
            continue;
        int bit = x64::x86_feature_find(in.feature);
        return bit >= 0 &&
               x64::x86_feature_has(have, static_cast<unsigned>(bit));
    }
    /* (the builtins of frontend/cplusplus/c/builtins-registry.cpp's own rows) */
    struct FamilyFeature {
        const char *prefix;
        unsigned feature;
    };
    static constexpr auto families = std::to_array<FamilyFeature>({
        {.prefix = "__builtin_ia32_crc32", .feature = X86_FEATURE_CRC32},
        {.prefix = "__builtin_ia32_prefetchi",
         .feature = X86_FEATURE_PREFETCHI},
        {.prefix = "__builtin_ia32_xbegin", .feature = X86_FEATURE_RTM},
        {.prefix = "__builtin_ia32_tileloaddrs",
         .feature = X86_FEATURE_AMX_MOVRS},
        {.prefix = "__builtin_ia32_tileload", .feature = X86_FEATURE_AMX_TILE},
        {.prefix = "__builtin_ia32_tilestore", .feature = X86_FEATURE_AMX_TILE},
        {.prefix = "__builtin_ia32_tilezero", .feature = X86_FEATURE_AMX_TILE},
        {.prefix = "__builtin_ia32_tilemovrow",
         .feature = X86_FEATURE_AMX_AVX512},
        {.prefix = "__builtin_ia32_tcvtrow", .feature = X86_FEATURE_AMX_AVX512},
        {.prefix = "__builtin_ia32_tcmm", .feature = X86_FEATURE_AMX_COMPLEX},
        {.prefix = "__builtin_ia32_tdpbf16ps", .feature = X86_FEATURE_AMX_BF16},
        {.prefix = "__builtin_ia32_tdpfp16ps", .feature = X86_FEATURE_AMX_FP16},
        {.prefix = "__builtin_ia32_tdpbs", .feature = X86_FEATURE_AMX_INT8},
        {.prefix = "__builtin_ia32_tdpbu", .feature = X86_FEATURE_AMX_INT8},
        {.prefix = "__builtin_ia32_tdpb", .feature = X86_FEATURE_AMX_FP8},
        {.prefix = "__builtin_ia32_tdph", .feature = X86_FEATURE_AMX_FP8},
        {.prefix = "__builtin_ia32_pcmpestr", .feature = X86_FEATURE_SSE4_2},
        {.prefix = "__builtin_ia32_pcmpistr", .feature = X86_FEATURE_SSE4_2},
        {.prefix = "__builtin_ia32_pblendvb128", .feature = X86_FEATURE_SSE4_1},
        {.prefix = "__builtin_ia32_vec_ext_v16qi",
         .feature = X86_FEATURE_SSE4_1},
        {.prefix = "__builtin_ia32_vec_set_v16qi",
         .feature = X86_FEATURE_SSE4_1},
        {.prefix = "__builtin_ia32_vec_set_v2di",
         .feature = X86_FEATURE_SSE4_1},
        {.prefix = "__builtin_ia32_vec_set_v4si",
         .feature = X86_FEATURE_SSE4_1},
    });
    for (const FamilyFeature &f : families) {
        size_t n = strlen(f.prefix);
        if (length >= n && !memcmp(name, f.prefix, n))
            return x64::x86_feature_has(have, f.feature);
    }
    size_t row = 0;
    for (const auto &stencil : frontend::x86_stencil_names) {
        size_t at = row++;
        if (strlen(stencil.name) != length ||
            memcmp(stencil.name, name, length))
            continue;
        const char *wanted =
            x64_stencil_features_names[x64_stencil_kinds[x64_stencil_rows[at]]
                                           .features];
        return !*wanted || x64_stencil_features(wanted, have);
    }
    return true;
}

/* builtin call n's stencil: the features checked, its constant operands
   read; the group and the variant */
static const X64StencilGroup *x64_stencil_select(CodegenContext *e, uint32_t n,
                                                 unsigned *variant,
                                                 uint32_t *key)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    auto row = static_cast<unsigned>(c->ipool[ast_node(c, arg[count])->a]);
    const X64Stencil *s = &x64_stencil_kinds[x64_stencil_rows[row]];
    const char *features = x64_stencil_features_names[s->features];

    /* an inlined intrinsic is code of the function being emitted, whose
       features may be more than its own */
    const char *wanted = features;
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    bool have = x64_stencil_features(wanted, cc::x86_features_get(c, fn));
    if (!have && e->walk_state->inline_call) {
        wanted = features;
        have = x64_stencil_features(
            wanted, cc::x86_features_get(c, e->walk_state->function_symbol));
    }
    if (!have)
        codegen_fatal_report(e, x->loc,
                             "'__builtin_%s' needs target feature %s",
                             x64_x86_stencil_name(row), features);
    *key = 0;
    unsigned constants = 0;
    for (unsigned i = 0; i < count; i++) {
        if (!(s->constants & (1u << i)))
            continue;
        cc::Value value{};
        if (!cc::eval(c, arg[i], &value) ||
            value.kind != cc::ValueKind::Integer)
            codegen_fatal_report(
                e, x->loc,
                "argument to '__builtin_%s' must be a constant integer",
                x64_x86_stencil_name(row));
        *key |= static_cast<uint32_t>(value.i & 0xff) << (8 * constants++);
    }
    const X64StencilGroup *found = x64_stencil_find(row, *key, variant);
    if (!found)
        codegen_fatal_report(
            e, x->loc, "constant argument to '__builtin_%s' is out of range",
            x64_x86_stencil_name(row));
    return found;
}

/* builtin call n of frontend/x86-instructions.h: its row, the target's
   feature checked */
static const X64Instruction *x64_instruction_select(CodegenContext *e,
                                                    uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    auto row = static_cast<unsigned>(
        c->ipool[ast_node(c, c->lists[x->b + x->c - 1])->a]);
    const X64Instruction *in = &frontend::x86_instructions[row];
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    int feature = x64::x86_feature_find(in->feature);

    if (feature < 0 || !x64::x86_feature_has(cc::x86_features_get(c, fn),
                                             static_cast<unsigned>(feature)))
        codegen_fatal_report(e, x->loc, "'%s' needs target feature %s",
                             in->name, in->feature);
    if (in->form == X64Form::Shift) /* (a constant count is no asm) */
        codegen_fatal_report(
            e, x->loc, "argument to '%s' must be a constant integer", in->name);
    return in;
}

static bool x64_instruction_has_control(const X64Instruction *in)
{
    return in->form == X64Form::BinaryControl ||
           in->form == X64Form::UnaryControl;
}

/* a comparison's predicate past 7: only the VEX form of the instruction has it, the other reads three bits */
static bool x64_predicate_needs_avx(const X64Instruction *in,
                                    uint64_t immediate)
{
    return !strncmp(in->mnemonic, "cmp", 3) && (immediate & 0xff) > 7;
}

/* the instruction of builtin call n on the block at rdi (the result at 0,
   operand k at 16 * (k + 1)): the operands in xmm1, xmm2 and xmm0 (a
   pointer in rax), the result from xmm1 or eax/rax */
static void x64_instruction_append(CodegenContext *e, common::Buffer *rb,
                                   uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const X64Instruction *in = x64_instruction_select(e, n);
    const uint32_t *arg = &c->lists[x->b];
    unsigned operands = x->c - 1;
    std::array<char, 160> text;
    unsigned immediate = 0;

    if (x64_instruction_has_control(in)) {
        cc::Value value{};
        operands--;
        if (!cc::eval(c, arg[operands], &value) ||
            value.kind != cc::ValueKind::Integer)
            codegen_fatal_report(e, x->loc,
                                 "argument to '%s' must be a constant integer",
                                 in->name);
        immediate = static_cast<unsigned>(value.i & 0xff);
        uint32_t function = e->walk_state->function_symbol;
        if (e->walk_state->inline_call)
            function = e->walk_state->inline_call->function;
        if (x64_predicate_needs_avx(in, immediate) &&
            !x64::x86_feature_has(cc::x86_features_get(c, function),
                                  X86_FEATURE_AVX))
            codegen_fatal_report(e, x->loc, "'%s' needs target feature %s",
                                 in->name, "avx");
    }
    if (in->form == X64Form::Load) {
        snprintf(text.data(), sizeof text,
                 "\tmovq\t16(%%rdi), %%rax\n\t%s\t(%%rax), "
                 "%%xmm1\n",
                 in->mnemonic);
        common::vtext_string_append(rb, text.data());
    } else {
        static std::array<const char *const, 3> loads = {
            "\tmovdqu\t16(%rdi), %xmm1\n", "\tmovdqu\t32(%rdi), %xmm2\n",
            "\tmovdqu\t48(%rdi), %xmm0\n"};
        for (unsigned k = 0; k < operands && k < 3; k++)
            common::vtext_string_append(rb, loads[k]);
    }
    text[0] = 0;
    switch (in->form) {
    case X64Form::Binary:
    case X64Form::Compare:
        snprintf(text.data(), sizeof text, "\t%s\t%%xmm2, %%xmm1\n",
                 in->mnemonic);
        break;
    case X64Form::Unary:
        snprintf(text.data(), sizeof text, "\t%s\t%%xmm1, %%xmm1\n",
                 in->mnemonic);
        break;
    case X64Form::BinaryControl:
        snprintf(text.data(), sizeof text, "\t%s\t$%u, %%xmm2, %%xmm1\n",
                 in->mnemonic, immediate);
        break;
    case X64Form::UnaryControl:
        snprintf(text.data(), sizeof text, "\t%s\t$%u, %%xmm1, %%xmm1\n",
                 in->mnemonic, immediate);
        break;
    case X64Form::BinaryXmm0:
        snprintf(text.data(), sizeof text, "\t%s\t%%xmm0, %%xmm2, %%xmm1\n",
                 in->mnemonic);
        break;
    case X64Form::CompareSwapped:
        snprintf(text.data(), sizeof text,
                 "\t%s\t%%xmm1, %%xmm2\n\tmovdqa\t%%xmm2, %%xmm1\n",
                 in->mnemonic);
        break;
    case X64Form::Shift:
    case X64Form::Load:
    case X64Form::ToGeneral:
    case X64Form::Ptest:
        break;
    }
    common::vtext_string_append(rb, text.data());
    char kind = in->signature[0];
    if (kind == 'i' || kind == 'u' || kind == 'w' || kind == 'W') {
        const char *ax = "%eax";
        const char *mov = "movl";
        if (kind == 'w' || kind == 'W') {
            ax = "%rax";
            mov = "movq";
        }
        if (in->form == X64Form::ToGeneral) {
            snprintf(text.data(), sizeof text, "\t%s\t%%xmm1, %s\n",
                     in->mnemonic, ax);
        } else if (in->form == X64Form::Ptest) {
            snprintf(text.data(), sizeof text,
                     "\tptest\t%%xmm2, %%xmm1\n\t%s\t%%al\n\tandl\t$255, "
                     "%%eax\n",
                     in->mnemonic);
        } else {
            snprintf(text.data(), sizeof text,
                     "\tpslld\t$31, %%xmm1\n\tpsrld\t$31, %%xmm1\n\tmovd\t"
                     "%%xmm1, %%eax\n");
        }
        common::vtext_string_append(rb, text.data());
        snprintf(text.data(), sizeof text, "\t%s\t%s, (%%rdi)", mov, ax);
        common::vtext_string_append(rb, text.data());
    } else if (kind != 'v') {
        common::vtext_string_append(rb, "\tmovdqu\t%xmm1, (%rdi)");
    }
}
/* whether operand i of builtin call n (a stencil or an instruction) is in
   its block (not a constant) */
static bool x64_stencil_operand_in_block(cc::Unit *c, uint32_t n, unsigned i)
{
    const cc::Node *x = ast_node(c, n);
    auto row = static_cast<unsigned>(
        c->ipool[ast_node(c, c->lists[x->b + x->c - 1])->a]);

    if (x->builtin_id() == cc::BuiltinId::X86Instruction)
        return !(
            x64_instruction_has_control(&frontend::x86_instructions[row]) &&
            i == x->c - 2);
    return !(x64_stencil_kinds[x64_stencil_rows[row]].constants & (1u << i));
}

bool x64_x86_stencil_operand(CodegenContext *e, uint32_t n, unsigned i)
{
    return codegen::x64_stencil_operand_in_block(e->compile_context, n, i);
}

bool x64_stencil_operands(cc::Unit *c, uint32_t n, uint32_t *in_block)
{
    const cc::Node *x = ast_node(c, n);

    if (x->op != cc::AstNodeKind::Builtin ||
        (x->builtin_id() != cc::BuiltinId::X86Stencil &&
         x->builtin_id() != cc::BuiltinId::X86Instruction) ||
        !x->c || x->c > 33)
        return false;
    *in_block = 0;
    for (unsigned i = 0; i + 1 < x->c; i++)
        if (x64_stencil_operand_in_block(c, n, i))
            *in_block |= 1u << i;
    return true;
}

/* builtin call n as clang's code for it (VIR's stencil asm): rdi holds the
   block of the result and the operands.  The code runs as a leaf function
   would: on a stack aligned as at a call's entry, below this function's red
   zone; rbx (which it keeps) holds the stack pointer meanwhile */
void x64_x86_stencil_append(CodegenContext *e, common::Buffer *rb, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    if (ast_node(c, n)->builtin_id() == cc::BuiltinId::X86Instruction) {
        x64_instruction_append(e, rb, n);
        return;
    }
    if (ast_node(c, n)->builtin_id() == cc::BuiltinId::FltRounds) {
        common::vtext_string_append(rb, "\tfnstcw\t(%rdi)");
        return;
    }
    unsigned variant = 0;
    uint32_t key = 0;
    const X64StencilGroup *g = x64_stencil_select(e, n, &variant, &key);
    const X64StencilShape *shape = &x64_stencil_shapes[g->shape];
    unsigned size = static_cast<unsigned>(shape->length) + shape->constants;
    auto *code = static_cast<uint8_t *>(malloc(size + 1));
    if (!code)
        common::out_of_memory();
    memcpy(code, x64_stencil_bytes() + g->code, size);
    const uint32_t *fixup = &x64_stencil_fixups[shape->fixups];
    const uint8_t *own = x64_stencil_bytes() + g->columns +
                         static_cast<size_t>(variant) * shape->stored;
    for (unsigned i = 0; i < shape->stored; i++)
        code[fixup[i]] = own[i];
    for (unsigned i = shape->stored;
         i < static_cast<unsigned>(shape->stored) + shape->patched; i++) {
        unsigned constant = (fixup[i] >> 24) - 1;
        std::array<uint8_t, 4> key_bytes{};
        common::vbytes_store_u32(key_bytes.data(), key);
        code[fixup[i] & 0xffffff] = key_bytes[constant];
    }
    common::vtext_string_append(rb, "\tpushq\t%rbx\n\tmovq\t%rsp, %rbx\n"
                                    "\tsubq\t$128, %rsp\n\tandq\t$-16, %rsp\n"
                                    "\tsubq\t$8, %rsp\n");
    /* the constants it reads rip-relative go right before it, aligned, with
       a jump around them */
    if (shape->constants) {
        common::vtext_string_append(rb, "\tjmp\t99f\n\t.p2align\t6\n");
        x64_stencil_bytes_append(rb, code, shape->constants);
        common::vtext_string_append(rb, "99:\n");
    }
    x64_stencil_bytes_append(rb, code + shape->constants, shape->length);
    common::vtext_string_append(rb, "\tmovq\t%rbx, %rsp\n\tpopq\t%rbx");
    free(code);
}

/* builtin call n's checks (features, constants) as it is built */
void x64_x86_stencil_check(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    if (ast_node(c, n)->builtin_id() == cc::BuiltinId::X86Instruction) {
        x64_instruction_select(e, n);
        return;
    }
    unsigned variant = 0;
    uint32_t key = 0;
    x64_stencil_select(e, n, &variant, &key);
}

/* ---- the same instructions as VIR operations (arch/x64/vir) */

/* the lane-wise operators' single instructions */
static constexpr const char *const x64_x86_operators[] = {
    "paddb",        "paddw",       "paddd",         "paddq",
    "psubb",        "psubw",       "psubd",         "psubq",
    "pmullw",       "pand",        "por",           "pxor",
    "pcmpeqb",      "pcmpeqw",     "pcmpeqd",       "pcmpgtb",
    "pcmpgtw",      "pcmpgtd",     "addps",         "addpd",
    "subps",        "subpd",       "mulps",         "mulpd",
    "divps",        "divpd",       "cmpeqps",       "cmpeqpd",
    "cmpneqps",     "cmpneqpd",    "cmpltps",       "cmpltpd",
    "cmpleps",      "cmplepd",     "psllw",         "pslld",
    "psllq",        "psraw",       "psrad",         "psrlw",
    "psrld",        "psrlq",       "punpcklbw",     "punpcklwd",
    "punpckldq",    "punpcklqdq",  "punpckhbw",     "punpckhwd",
    "punpckhdq",    "punpckhqdq",  "pshufd",        "shufps",
    "pshuflw",      "pshufhw",     "psrldq",        "pslldq",
    "packuswb",     "packssdw",    "packsswb",      "packusdw",
    "pmaddubsw",    "pmaddwd",     "pmulhw",        "pmulhuw",
    "pmulhrsw",     "pshufb",      "pminsw",        "pmaxsw",
    "movmskps",     "pext",        "movq",          "broadcastss",
    "broadcastsd",  "pdep",        "pbroadcastb",   "pbroadcastw",
    "pbroadcastd",  "permd",       "permps",        "pblendd",
    "maxps",        "minps",       "sqrtps",        "rndscaleps",
    "roundps",      "pmuludq",     "cvtps2dq",      "rcpps",
    "rcp14ps",      "cvtdq2ps",    "cvttps2dq",     "extractf128",
    "extracti64x4", "permq",       "perm2i128",     "perm2f128",
    "pgatherdd",    "gatherdps",   "pgatherdq",     "gatherdpd",
    "cvtph2ps",     "cvtps2ph",    "extracti32x8",  "insertf128",
    "insertf32x4",  "insertf64x4", "inserti64x4",   "pmovdw",
    "permpd",       "pmulld",      "pmovzxdq",      "pmovsxdq",
    "cvtuqq2ps",    "cvtqq2ps",    "cvtuqq2pd",     "cvtqq2pd",
    "pmovqd",       "pmovwb",      "pmovqw",        "pmovdb",
    "cmpps",        "cmppd",       "rsqrtps",       "rsqrt14ps",
    "cvttpd2dq",    "ptestz",      "ptestc",        "popcntb",
    "psubusw",      "pminub",      "pmaxub",        "paddsb",
    "paddsw",       "paddusb",     "paddusw",       "psubsb",
    "psubsw",       "psubusb",     "psllvw",        "psllvd",
    "psllvq",       "psrlvw",      "psrlvd",        "psrlvq",
    "psravw",       "psravd",      "psravq",        "pminuw",
    "pminud",       "pminsb",      "pminsd",        "pmaxuw",
    "pmaxud",       "pmaxsb",      "pmaxsd",        "pabsb",
    "pabsw",        "pabsd",       "pmovzxbw",      "pmovzxwd",
    "pmovsxbw",     "pmovsxwd",    "pcmpeqq",       "pcmpgtq",
    "pcmpb",        "pcmpub",      "pcmpw",         "pcmpuw",
    "pcmpd",        "pcmpud",      "pcmpq",         "pcmpuq",
    "cvtps2pd",     "cvtpd2ps",    "cvtdq2pd",      "cvtudq2ps",
    "cvttps2udq",   "unpcklps",    "cvtudq2pd",     "cvttpd2udq",
    "minpd",        "maxpd",       "pmovb2m",       "pmovw2m",
    "pmovd2m",      "pmovq2m",     "extracti32x4",  "alignd",
    "alignq",       "palignr",     "shufi32x4",     "shufi64x2",
    "pshldw",       "pshldd",      "pshldq",        "pshrdw",
    "pshrdd",       "pshrdq",      "pmultishiftqb", "permb",
    "permw",        "bzhi",        "psadbw",        "pmovmskb",
    "movmskpd",     "pminsq",      "pminuq",        "pmaxsq",
    "pmaxuq",       "pmovzxbd",    "pmovsxbd",      "pblendw",
    "prold",        "prolq",       "prord",         "prorq",
    "sqrtpd",       "psraq"};

/* whether the operator can be emitted on zmm registers: a byte or word
   compare, through a mask register; no other compare, and no shuffle */
bool x64_x86_code_exists_on_zmm(uint32_t code)
{
    static const auto without = std::to_array<const char *const>(
        {"pcmp", "cmp", "punpck", "pshuf", "shuf", "psrldq", "pslldq", "movmsk",
         "pext", "pdep"});
    const char *name = x64_x86_operators[code & 0xfff];

    if (code & X64X86Table)
        return false;
    if (!strcmp(name, "pshufb") || !strcmp(name, "pcmpeqb") ||
        !strcmp(name, "pcmpeqw") || !strcmp(name, "pcmpgtb") ||
        !strcmp(name, "pcmpgtw") || !strcmp(name, "pcmpeqd") ||
        !strcmp(name, "pcmpgtd"))
        return true;
    for (const char *prefix : without)
        if (!strncmp(name, prefix, strlen(prefix)))
            return false;
    return true;
}

const char *x64_x86_code_mnemonic(uint32_t code)
{
    if (code & X64X86Table)
        return frontend::x86_instructions[code & 0xfff].mnemonic;
    return x64_x86_operators[code & 0xfff];
}

/* what the codes are places in: a unit in an object (codegen/link-unit.cpp) has them */
uint64_t x64_x86_codes_fingerprint()
{
    uint64_t all = common::fnv1a_seed;

    for (const char *name : x64_x86_operators)
        all = common::hash_fnv1a(name, strlen(name) + 1, all);
    for (const X64Instruction &in : frontend::x86_instructions)
        all = common::hash_fnv1a(in.mnemonic, strlen(in.mnemonic) + 1, all);
    return all;
}

/* the code of mnemonic, or false */
static bool x64_x86_operator_find(const char *mnemonic, uint32_t *code)
{
    for (unsigned i = 0;
         i < sizeof x64_x86_operators / sizeof *x64_x86_operators; i++)
        if (!strcmp(mnemonic, x64_x86_operators[i])) {
            *code = i;
            return true;
        }
    return false;
}

bool x64_x86_operator_code(const char *mnemonic, uint32_t *code)
{
    return x64_x86_operator_find(mnemonic, code);
}

/* every lane of a vector of type vt shifted by the constant count */
bool x64_x86_shift_code(CodegenContext *e, int op, cc::AstQualifiedType vt,
                        int64_t count, uint32_t *code)
{
    X64SimdPlan p = x64_simd_plan_for(
        e, op, vt, true, false, false,
        static_cast<unsigned>(codegen_type_size(e->compile_context, vt)));

    if (!p.op || count < 0 || count > 255 || !x64_x86_operator_find(p.op, code))
        return false;
    *code |= X64X86Shift | static_cast<uint32_t>(count) << 16;
    return true;
}

/* the code that shifts by count as code (a shift by a count in a register) does, with the
   count in the instruction; false when code is no such shift */
bool x64_x86_shift_immediate_code(uint32_t code, uint32_t count, uint32_t *out)
{
    static const auto shifts =
        std::to_array<const char *const>({"psllw", "pslld", "psllq", "psraw",
                                          "psrad", "psrlw", "psrld", "psrlq"});

    if (code >= sizeof x64_x86_operators / sizeof *x64_x86_operators)
        return false;
    count = std::min<uint32_t>(count,
                               255); /* (past every lane's width, as 255 is) */

    for (const char *shift : shifts)
        if (!strcmp(shift, x64_x86_operators[code])) {
            *out = code | X64X86Shift | count << 16;
            return true;
        }
    return false;
}

/* the code of the operator named mnemonic when code is the operator `is`, else false */
bool x64_x86_operator_is(uint32_t code, const char *is)
{
    return code < sizeof x64_x86_operators / sizeof *x64_x86_operators &&
           !strcmp(x64_x86_operators[code], is);
}

/* addps, mulpd: the lanes are floats, whatever type VIR gives the vector */
bool x64_x86_operator_of_floats(uint32_t code)
{
    if (code >= sizeof x64_x86_operators / sizeof *x64_x86_operators)
        return false;
    const char *name = x64_x86_operators[code];
    const size_t length = strlen(name);

    return length > 2 && name[length - 2] == 'p' &&
           (name[length - 1] == 's' || name[length - 1] == 'd');
}

uint32_t x64_x86_operator_code(const char *mnemonic)
{
    uint32_t code = 0;

    /* (a mnemonic missing from x64_x86_operators would be paddb) */
    if (!x64_x86_operator_find(mnemonic, &code))
        VBUG("x86 operator not in x64_x86_operators");
    return code;
}

/* op $count of one vector */
static uint32_t x64_x86_by_count(const char *mnemonic, int count)
{
    return x64_x86_operator_code(mnemonic) | X64X86Shift |
           static_cast<uint32_t>(count) << 16;
}

bool x64_operator_by_count(const char *mnemonic, uint32_t count, uint32_t *code)
{
    *code = x64_x86_by_count(mnemonic, static_cast<int>(count));
    return true;
}

/* the instructions of a planned shuffle */
static bool x64_shuffle_instructions(const int *bytes, X64X86Shuffle *out)
{
    X64ShufflePlan p = x64_shuffle_plan_for(bytes);
    const char *mnemonic = nullptr;
    uint32_t extra = 0;

    *out = {};
    out->first = p.first;
    out->second = -1;
    switch (p.kind) {
    case X64ShuffleUnpack:
        mnemonic =
            x64_simd_by_width(static_cast<unsigned>(p.width), "punpcklbw",
                              "punpcklwd", "punpckldq", "punpcklqdq");
        if (p.high)
            mnemonic =
                x64_simd_by_width(static_cast<unsigned>(p.width), "punpckhbw",
                                  "punpckhwd", "punpckhdq", "punpckhqdq");
        out->second = p.second;
        break;
    case X64ShufflePairs:
        mnemonic = "shufps";
        out->second = p.second;
        extra = X64X86Immediate;
        break;
    case X64ShuffleDwords:
        mnemonic = "pshufd";
        extra = X64X86Immediate | X64X86Unary;
        break;
    case X64ShuffleLow:
        mnemonic = "pshuflw";
        extra = X64X86Immediate | X64X86Unary;
        break;
    case X64ShuffleHigh:
        mnemonic = "pshufhw";
        extra = X64X86Immediate | X64X86Unary;
        break;
    case X64ShuffleRotate:
        mnemonic = "por";
        out->second = p.second;
        out->steps = 1;
        out->before[0][0] = x64_x86_by_count("psrldq", p.width);
        out->before[1][0] = x64_x86_by_count("pslldq", 16 - p.width);
        break;
    case X64ShuffleEven:
        /* as x64_simd_even_prepare, then the saturating pack */
        mnemonic = "packssdw";
        if (p.width == 1)
            mnemonic = "packuswb";
        out->second = p.second;
        out->steps = 2;
        for (auto &entry : out->before) {
            entry[0] = x64_x86_by_count("pslld", 16);
            entry[1] = x64_x86_by_count("psrad", 16);
            if (p.width == 1) {
                entry[0] = x64_x86_by_count("psllw", 8);
                entry[1] = x64_x86_by_count("psrlw", 8);
            }
        }
        break;
    case X64ShuffleNone:
        return false;
    }
    if (!mnemonic || !x64_x86_operator_find(mnemonic, &out->code))
        return false;
    out->code |= extra;
    if (extra & X64X86Immediate)
        out->code |= static_cast<uint32_t>(p.control & 0xff) << 16;
    return true;
}

bool x64_x86_shuffle_code(CodegenContext *e, const int *bytes,
                          X64X86Shuffle *out)
{
    return !x64_target_has_no_simd(e) &&
           codegen::x64_shuffle_instructions(bytes, out);
}
/* the code of a binary operator on two vectors of type vt that is one
   instruction, its operands swapped when *swapped */
bool x64_vector_plan_get(CodegenContext *e, int op, cc::AstQualifiedType vt,
                         bool a_vector, bool b_vector, bool unary,
                         X64VectorPlan *out)
{
    cc::Unit *c = e->compile_context;
    X64SimdPlan p =
        x64_simd_plan_for(e, op, vt, a_vector, b_vector, unary,
                          static_cast<unsigned>(codegen_type_size(c, vt)));

    if (!p.op || codegen_type_is_float(c, ast_type(c, vt)->base) ||
        op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater)
        return false;
    out->dwords = op == lex::LexTokenStar && !unary &&
                  codegen_type_size(c, ast_type(c, vt)->base) == 4;
    if (out->dwords) {
        if (!x64_x86_operator_find("pmuludq", &out->code))
            return false;
    } else if (!x64_x86_operator_find(p.op, &out->code)) {
        return false;
    }
    out->swap = p.swap;
    out->invert = p.invert;
    out->bias = p.bias;
    return true;
}

bool x64_x86_operation_code(CodegenContext *e, int op, cc::AstQualifiedType vt,
                            uint32_t *code, bool *swapped)
{
    cc::Unit *c = e->compile_context;
    X64SimdPlan p = x64_simd_plan_for(
        e, op, vt, true, true, false,
        static_cast<unsigned>(codegen_type_size(e->compile_context, vt)));
    bool dwords = op == lex::LexTokenStar &&
                  codegen_type_size(c, ast_type(c, vt)->base) == 4 &&
                  !codegen_type_is_float(c, ast_type(c, vt)->base);

    if (dwords && p.op && codegen_type_size(c, vt) >= 32) {
        /* (a ymm or zmm register: AVX2's and AVX-512's vpmulld) */
        *swapped = false;
        return x64_x86_operator_find("pmulld", code);
    }
    if (!p.op || p.invert || p.bias || dwords || op == lex::LexTokenLessLess ||
        op == lex::LexTokenGreaterGreater)
        return false;
    if (!x64_x86_operator_find(p.op, code))
        return false;
    *swapped = p.swap;
    return true;
}

/* the integer constant of a builtin's argument: its value, or a parameter of
   an inlined function that the walker holds as one (`(__mmask16)-1` in
   clang's `_mm512_mask_floor_ps(a, mask, b)`) */
bool x64_x86_constant_argument(CodegenContext *e, uint32_t n, cc::Value *out)
{
    cc::Unit *c = e->compile_context;

    if (cc::eval(c, n, out) && out->kind == cc::ValueKind::Integer)
        return true;
    const cc::Node *x = ast_node(c, n);
    WalkState *state = e->walk_state;

    if (x->op != cc::AstNodeKind::Variable ||
        state->constant_generations[x->a] != state->generation ||
        state->constant_values[x->a].kind != CodegenValueConstant)
        return false;
    out->kind = cc::ValueKind::Integer;
    out->i =
        static_cast<decltype(out->i)>(state->constant_values[x->a].integer);
    return true;
}

/* the code of a builtin of the instruction table that takes vectors (and a
   constant) to a vector; the target must have its feature */
static bool x64_table_code(cc::Unit *c, CodegenContext *e, uint32_t n,
                           uint32_t fn, uint32_t *code, unsigned *operands)
{
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Instruction)
        return false;
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    auto row = static_cast<unsigned>(c->ipool[ast_node(c, arg[count])->a]);
    const X64Instruction *in = &frontend::x86_instructions[row];
    int feature = x64::x86_feature_find(in->feature);

    if (feature < 0 || !x64::x86_feature_has(cc::x86_features_get(c, fn),
                                             static_cast<unsigned>(feature)))
        return false; /* (the direct emitter reports it) */
    *code = row | X64X86Table;
    /* (one of the lane-wise operators, which the passes know) */
    x64_x86_operator_find(in->mnemonic, code);
    *operands = count;
    switch (in->form) {
    case X64Form::Binary:
        return true;
    case X64Form::Unary:
        *code |= X64X86Unary;
        return true;
    case X64Form::BinaryControl:
    case X64Form::UnaryControl: {
        cc::Value value{};
        if (e) {
            if (!x64_x86_constant_argument(e, arg[count - 1], &value))
                return false;
        } else if (!cc::eval(c, arg[count - 1], &value) ||
                   value.kind != cc::ValueKind::Integer) {
            return false;
        }
        if (x64_predicate_needs_avx(in, static_cast<uint64_t>(value.i)) &&
            !x64::x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_AVX))
            return false; /* (as above) */
        *code |= X64X86Immediate | static_cast<uint32_t>(value.i & 0xff) << 16;
        if (in->form == X64Form::UnaryControl)
            *code |= X64X86Unary;
        *operands = count - 1;
        return true;
    }
    case X64Form::
        ToGeneral: /* (movmsk: the x86 operation with a scalar result) */
        *code |= X64X86Unary;
        return true;
    case X64Form::Shift: {
        cc::Value value{};
        bool is_constant = false;
        if (e)
            is_constant = x64_x86_constant_argument(e, arg[1], &value);
        else
            is_constant = cc::eval(c, arg[1], &value) &&
                          value.kind == cc::ValueKind::Integer;
        if (!is_constant) /* (the whole register's takes no other) */
            return strcmp(in->mnemonic, "pslldq") != 0 &&
                   strcmp(in->mnemonic, "psrldq") != 0;
        /* (past every lane's width, as 255 is) */
        int64_t by = 255;
        if (value.i >= 0 && value.i < 255)
            by = static_cast<int64_t>(value.i);
        *code |= X64X86Shift | static_cast<uint32_t>(by) << 16;
        *operands = 1;
        return true;
    }
    case X64Form::BinaryXmm0:
    case X64Form::Load:
    case X64Form::Compare:
    case X64Form::CompareSwapped:
    case X64Form::Ptest:
        break;
    }
    return false;
}

bool x64_x86_builtin_code(CodegenContext *e, uint32_t n, uint32_t *code,
                          unsigned *operands)
{
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    return codegen::x64_table_code(e->compile_context, e, n, fn, code,
                                   operands);
}

/* the AVX2 and AVX-512 builtins that work on each 128-bit part alone, named
   without the width: the instruction of a part, and whether the second operand is a shift count */
static const struct X64HalvedBuiltin {
    const char *name, *mnemonic;
    bool count;
} x64_halved_builtins[] = {
    {.name = "ia32_psllwi", .mnemonic = "psllw", .count = true},
    {.name = "ia32_pslldi", .mnemonic = "pslld", .count = true},
    {.name = "ia32_psllqi", .mnemonic = "psllq", .count = true},
    {.name = "ia32_psrlwi", .mnemonic = "psrlw", .count = true},
    {.name = "ia32_psrldi", .mnemonic = "psrld", .count = true},
    {.name = "ia32_psrlqi", .mnemonic = "psrlq", .count = true},
    {.name = "ia32_psrawi", .mnemonic = "psraw", .count = true},
    {.name = "ia32_psradi", .mnemonic = "psrad", .count = true},
    {.name = "ia32_packsswb", .mnemonic = "packsswb", .count = false},
    {.name = "ia32_packssdw", .mnemonic = "packssdw", .count = false},
    {.name = "ia32_packuswb", .mnemonic = "packuswb", .count = false},
    {.name = "ia32_packusdw", .mnemonic = "packusdw", .count = false},
    {.name = "ia32_pmaddubsw", .mnemonic = "pmaddubsw", .count = false},
    {.name = "ia32_pmaddwd", .mnemonic = "pmaddwd", .count = false},
    {.name = "ia32_pmulhw", .mnemonic = "pmulhw", .count = false},
    {.name = "ia32_pmulhuw", .mnemonic = "pmulhuw", .count = false},
    {.name = "ia32_pmulhrsw", .mnemonic = "pmulhrsw", .count = false},
    {.name = "ia32_pshufb", .mnemonic = "pshufb", .count = false},
    {.name = "ia32_psadbw", .mnemonic = "psadbw", .count = false},
};

/* whether builtin x is a shift of the instruction table */
static bool x64_is_table_shift(cc::Unit *c, const cc::Node *x)
{
    if (x->builtin_id() != cc::BuiltinId::X86Instruction || x->c != 3)
        return false;
    const auto row =
        static_cast<size_t>(c->ipool[ast_node(c, c->lists[x->b + 2])->a]);
    return frontend::x86_instructions[row].form == X64Form::Shift;
}

/* the code of the half's instruction of such a builtin, node n, or of a shift
   of 16 bytes by a count that is not constant; the target must have AVX2 for
   more than 16 bytes */
static bool x64_halved_code(cc::Unit *c, uint32_t n, uint32_t fn,
                            uint32_t *code, bool *count)
{
    const cc::Node *x = ast_node(c, n);
    /* (of the instruction table, the front end's own lane operations) */
    if (x->builtin_id() == cc::BuiltinId::X86Instruction && x->c == 3) {
        unsigned operands = 0;
        *count = x64_is_table_shift(c, x);
        return x64_table_code(c, nullptr, n, fn, code, &operands) &&
               operands == 2;
    }
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c != 3)
        return false;
    auto row =
        static_cast<unsigned>(c->ipool[ast_node(c, c->lists[x->b + 2])->a]);
    const char *name = x64_x86_stencil_name(row);
    size_t length = strlen(name);
    unsigned feature = X86_FEATURE_AVX2;

    if (length < 4)
        return false;
    if (!strcmp(name + length - 3, "512"))
        feature = X86_FEATURE_AVX512BW;
    else if (strcmp(name + length - 3, "256"))
        return false;
    if (!x64::x86_feature_has(cc::x86_features_get(c, fn), feature))
        return false; /* (the direct emitter reports it) */
    for (const X64HalvedBuiltin &h : x64_halved_builtins)
        if (strlen(h.name) == length - 3 &&
            !strncmp(name, h.name, length - 3)) {
            *count = h.count;
            return x64_x86_operator_find(h.mnemonic, code);
        }
    return false;
}

bool x64_x86_halved_code(CodegenContext *e, uint32_t n, uint32_t *code,
                         bool *count)
{
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    return codegen::x64_halved_code(e->compile_context, n, fn, code, count);
}

/* builtins between two widths of vector, and the compares to a mask: which
   argument is the immediate, the mask (all lanes, or it stays a stencil) and
   the rounding (the current one); -1: none */
struct X64MixedBuiltin {
    const char *name, *mnemonic;
    uint8_t operands;
    int8_t immediate = -1, mask = -1, rounding = -1;
    uint8_t immediate_bits = 1;
    /* the instruction names its second operand first */
    bool swapped = false;
};
static constexpr auto x64_mixed_builtins = std::to_array<X64MixedBuiltin>({
    {.name = "ia32_extract128i256",
     .mnemonic = "extractf128",
     .operands = 1,
     .immediate = 1},
    {.name = "ia32_vextractf128_pd256",
     .mnemonic = "extractf128",
     .operands = 1,
     .immediate = 1},
    {.name = "ia32_vextractf128_ps256",
     .mnemonic = "extractf128",
     .operands = 1,
     .immediate = 1},
    {.name = "ia32_vextractf128_si256",
     .mnemonic = "extractf128",
     .operands = 1,
     .immediate = 1},
    {.name = "ia32_extractf64x4_mask",
     .mnemonic = "extracti64x4",
     .operands = 1,
     .immediate = 1,
     .mask = 3},
    {.name = "ia32_extracti64x4_mask",
     .mnemonic = "extracti64x4",
     .operands = 1,
     .immediate = 1,
     .mask = 3},
    {.name = "ia32_extracti32x8_mask",
     .mnemonic = "extracti32x8",
     .operands = 1,
     .immediate = 1,
     .mask = 3},
    {.name = "ia32_insert128i256",
     .mnemonic = "insertf128",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_vinsertf128_pd256",
     .mnemonic = "insertf128",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_vinsertf128_ps256",
     .mnemonic = "insertf128",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_vinsertf128_si256",
     .mnemonic = "insertf128",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_insertf32x4",
     .mnemonic = "insertf32x4",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 3},
    {.name = "ia32_insertf64x4",
     .mnemonic = "insertf64x4",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_inserti64x4",
     .mnemonic = "inserti64x4",
     .operands = 2,
     .immediate = 2},
    {.name = "ia32_pmovdw512_mask",
     .mnemonic = "pmovdw",
     .operands = 1,
     .mask = 2},
    {.name = "ia32_cvttpd2dq256", .mnemonic = "cvttpd2dq", .operands = 1},
    {.name = "ia32_cvttpd2udq256_mask",
     .mnemonic = "cvttpd2udq",
     .operands = 1,
     .mask = 2},
    {.name = "ia32_vcvtph2ps256", .mnemonic = "cvtph2ps", .operands = 1},
    {.name = "ia32_vcvtph2ps512_mask",
     .mnemonic = "cvtph2ps",
     .operands = 1,
     .mask = 2,
     .rounding = 3},
    {.name = "ia32_vcvtps2ph256",
     .mnemonic = "cvtps2ph",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 7},
    {.name = "ia32_vcvtps2ph512_mask",
     .mnemonic = "cvtps2ph",
     .operands = 1,
     .immediate = 1,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_cmpd512_mask",
     .mnemonic = "pcmpd",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_ucmpd512_mask",
     .mnemonic = "pcmpud",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_cmpps512_mask",
     .mnemonic = "cmpps",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .rounding = 4,
     .immediate_bits = 31},
    {.name = "ia32_cmpb512_mask",
     .mnemonic = "pcmpb",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_ucmpb512_mask",
     .mnemonic = "pcmpub",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_cmpw512_mask",
     .mnemonic = "pcmpw",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_ucmpw512_mask",
     .mnemonic = "pcmpuw",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_cmpq512_mask",
     .mnemonic = "pcmpq",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_ucmpq512_mask",
     .mnemonic = "pcmpuq",
     .operands = 2,
     .immediate = 2,
     .mask = 3,
     .immediate_bits = 7},
    {.name = "ia32_pmovmskb256", .mnemonic = "pmovmskb", .operands = 1},
    {.name = "ia32_movmskpd256", .mnemonic = "movmskpd", .operands = 1},
    {.name = "ia32_ptestz256", .mnemonic = "ptestz", .operands = 2},
    {.name = "ia32_ptestc256", .mnemonic = "ptestc", .operands = 2},
    {.name = "ia32_pshufd256",
     .mnemonic = "pshufd",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pshufhw256",
     .mnemonic = "pshufhw",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pshuflw256",
     .mnemonic = "pshuflw",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pslldqi256_byteshift",
     .mnemonic = "pslldq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_psrldqi256_byteshift",
     .mnemonic = "psrldq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pshufd512",
     .mnemonic = "pshufd",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pshufhw512",
     .mnemonic = "pshufhw",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pshuflw512",
     .mnemonic = "pshuflw",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pslldqi512_byteshift",
     .mnemonic = "pslldq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_psrldqi512_byteshift",
     .mnemonic = "psrldq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_pblendw256",
     .mnemonic = "pblendw",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_prold512",
     .mnemonic = "prold",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_prolq512",
     .mnemonic = "prolq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_prord512",
     .mnemonic = "prord",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_prorq512",
     .mnemonic = "prorq",
     .operands = 1,
     .immediate = 1,
     .immediate_bits = 255},
    {.name = "ia32_psllv16si", .mnemonic = "psllvd", .operands = 2},
    {.name = "ia32_psrlv16si", .mnemonic = "psrlvd", .operands = 2},
    {.name = "ia32_psllv8di", .mnemonic = "psllvq", .operands = 2},
    {.name = "ia32_psrlv8di", .mnemonic = "psrlvq", .operands = 2},
    {.name = "ia32_psllv32hi", .mnemonic = "psllvw", .operands = 2},
    {.name = "ia32_psrlv32hi", .mnemonic = "psrlvw", .operands = 2},
    {.name = "ia32_psrav16si", .mnemonic = "psravd", .operands = 2},
    {.name = "ia32_psrav8di", .mnemonic = "psravq", .operands = 2},
    {.name = "ia32_psrav32hi", .mnemonic = "psravw", .operands = 2},
    {.name = "ia32_cvtb2mask512", .mnemonic = "pmovb2m", .operands = 1},
    {.name = "ia32_cvtw2mask512", .mnemonic = "pmovw2m", .operands = 1},
    {.name = "ia32_cvtd2mask512", .mnemonic = "pmovd2m", .operands = 1},
    {.name = "ia32_cvtq2mask512", .mnemonic = "pmovq2m", .operands = 1},
    {.name = "ia32_extracti32x4_mask",
     .mnemonic = "extracti32x4",
     .operands = 1,
     .immediate = 1,
     .mask = 3,
     .immediate_bits = 3},
    {.name = "ia32_extractf32x4_mask",
     .mnemonic = "extracti32x4",
     .operands = 1,
     .immediate = 1,
     .mask = 3,
     .immediate_bits = 3},
    {.name = "ia32_alignd512",
     .mnemonic = "alignd",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_alignq512",
     .mnemonic = "alignq",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_palignr256",
     .mnemonic = "palignr",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_palignr512",
     .mnemonic = "palignr",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_shuf_i32x4",
     .mnemonic = "shufi32x4",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_shuf_i64x2",
     .mnemonic = "shufi64x2",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshldw512",
     .mnemonic = "pshldw",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshldd512",
     .mnemonic = "pshldd",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshldq512",
     .mnemonic = "pshldq",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshrdw512",
     .mnemonic = "pshrdw",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshrdd512",
     .mnemonic = "pshrdd",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpshrdq512",
     .mnemonic = "pshrdq",
     .operands = 2,
     .immediate = 2,
     .immediate_bits = 255},
    {.name = "ia32_vpmultishiftqb512",
     .mnemonic = "pmultishiftqb",
     .operands = 2},
    {.name = "ia32_permvarqi512",
     .mnemonic = "permb",
     .operands = 2,
     .swapped = true},
    {.name = "ia32_permvarhi512",
     .mnemonic = "permw",
     .operands = 2,
     .swapped = true},
});

/* argument n's integer constant: e as in x64_float_code */
static bool x64_known_argument(cc::Unit *c, CodegenContext *e, uint32_t n,
                               int64_t *known)
{
    cc::Value value{};
    if (e) {
        if (!x64_x86_constant_argument(e, n, &value))
            return false;
    } else if (!cc::eval(c, n, &value) ||
               value.kind != cc::ValueKind::Integer) {
        return false;
    }
    *known = static_cast<int64_t>(value.i);
    return true;
}

/* the bits of a mask that say something to the instruction: one a lane */
static int64_t x64_mask_lanes(const char *mnemonic)
{
    struct Lanes {
        const char *mnemonic;
        int64_t bits;
    };
    static constexpr auto known = std::to_array<Lanes>({
        {.mnemonic = "extracti64x4", .bits = 0xf},
        {.mnemonic = "extracti32x4", .bits = 0xf},
        {.mnemonic = "cvttpd2udq", .bits = 0xf},
        {.mnemonic = "extracti32x8", .bits = 0xff},
        {.mnemonic = "pcmpq", .bits = 0xff},
        {.mnemonic = "pcmpuq", .bits = 0xff},
        {.mnemonic = "pcmpw", .bits = 0xffffffff},
        {.mnemonic = "pcmpuw", .bits = 0xffffffff},
        {.mnemonic = "pcmpb", .bits = -1},
        {.mnemonic = "pcmpub", .bits = -1},
    });
    for (const Lanes &row : known)
        if (!strcmp(row.mnemonic, mnemonic))
            return row.bits;
    return 0xffff;
}

/* the instructions of x64_mixed_builtins no AVX-512BW implies */
static bool x64_has_extension(X86Features features, const char *mnemonic)
{
    if (!strcmp(mnemonic, "permb") || !strcmp(mnemonic, "pmultishiftqb"))
        return x64::x86_feature_has(features, X86_FEATURE_AVX512VBMI);
    if (!strncmp(mnemonic, "pshld", 5) || !strncmp(mnemonic, "pshrd", 5))
        return x64::x86_feature_has(features, X86_FEATURE_AVX512VBMI2);
    if (!strcmp(mnemonic, "pmovd2m") || !strcmp(mnemonic, "pmovq2m") ||
        !strcmp(mnemonic, "shufi64x2"))
        return x64::x86_feature_has(features, X86_FEATURE_AVX512DQ);
    return true;
}

static bool x64_mixed_code(cc::Unit *c, CodegenContext *e, uint32_t n,
                           uint32_t fn, X86Operator *out)
{
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || !x->c)
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const unsigned count = x->c - 1;
    const char *name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, arg[count])->a]));
    const X86Features features = cc::x86_features_get(c, fn);
    auto held = [&](cc::AstQualifiedType type) {
        const uint64_t bytes = codegen_type_size(c, type);
        if (bytes == 64 || !strcmp(name, "ia32_cvttpd2udq256_mask"))
            return x64::x86_feature_has(features, X86_FEATURE_AVX512BW);
        return x64::x86_feature_has(features, X86_FEATURE_AVX2);
    };
    *out = {};
    if (!strcmp(name, "ia32_undef256") || !strcmp(name, "ia32_undef512")) {
        out->kind = X86Operator::Kind::Zero;
        return true;
    }
    for (const X64MixedBuiltin &m : x64_mixed_builtins) {
        if (strcmp(name, m.name) != 0)
            continue;
        if (!held(x->ty) || !x64_has_extension(features, m.mnemonic) ||
            !x64_x86_operator_find(m.mnemonic, &out->code))
            return false;
        uint64_t widest = codegen_type_size(c, x->ty);
        for (unsigned i = 0; i < m.operands; i++) {
            if (!held(ast_node(c, arg[i])->ty))
                return false;
            widest =
                std::max(widest, codegen_type_size(c, ast_node(c, arg[i])->ty));
        }
        int64_t known = 0;
        if (m.immediate >= 0) {
            if (!x64_known_argument(c, e, arg[m.immediate], &known))
                return false;
            out->code |= X64X86Immediate |
                         static_cast<uint32_t>(known & m.immediate_bits) << 16;
        }
        if (m.mask >= 0) {
            const int64_t lanes = x64_mask_lanes(m.mnemonic);
            const bool all = x64_known_argument(c, e, arg[m.mask], &known) &&
                             (known & lanes) == lanes;
            /* (a compare's bits are cleared by another mask) */
            if (!all && strncmp(m.mnemonic, "pcmp", 4) != 0)
                return false;
            if (!all)
                out->among = static_cast<uint8_t>(m.mask);
        }
        if (m.rounding >= 0 &&
            (!x64_known_argument(c, e, arg[m.rounding], &known) || known != 4))
            return false;
        if (m.operands == 1)
            out->code |= X64X86Unary;
        out->kind = X86Operator::Kind::Mixed;
        out->operands = m.operands;
        if (m.swapped)
            out->order = {1, 0, 2};
        return widest > 16;
    }
    return false;
}

/* the gathers: a zmm one whose mask is all ones, a ymm one by its mask, a vector */
static bool x64_gather_code(cc::Unit *c, CodegenContext *e, uint32_t n,
                            uint32_t fn, X86Operator *out)
{
    constexpr uint32_t qwords = vir::VirInsnFlagGatherQwords,
                       floats = vir::VirInsnFlagGatherFloats;
    struct Gather {
        const char *builtin;
        uint32_t flags;
    };
    static constexpr auto gathers = std::to_array<Gather>({
        {.builtin = "ia32_gathersiv16si", .flags = 0},
        {.builtin = "ia32_gathersiv16sf", .flags = floats},
        {.builtin = "ia32_gathersiv8di", .flags = qwords},
        {.builtin = "ia32_gathersiv8df", .flags = qwords | floats},
        {.builtin = "ia32_gatherd_d256", .flags = 0},
        {.builtin = "ia32_gatherd_ps256", .flags = floats},
        {.builtin = "ia32_gatherd_q256", .flags = qwords},
        {.builtin = "ia32_gatherd_pd256", .flags = qwords | floats},
    });
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c != 6 ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const char *name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, arg[5])->a]));
    const Gather *found = nullptr;
    for (const Gather &gather : gathers)
        if (!strcmp(name, gather.builtin))
            found = &gather;
    int64_t scale = 0, mask = 0;
    if (!found || !x64_known_argument(c, e, arg[4], &scale) || scale < 1 ||
        scale > 8 || !std::has_single_bit(static_cast<uint64_t>(scale)))
        return false;
    const X86Features features = cc::x86_features_get(c, fn);
    const bool masked = codegen_type_size(c, x->ty) != 64;
    if (masked) {
        if (!x64::x86_feature_has(features, X86_FEATURE_AVX2))
            return false;
    } else {
        /* (a dword index: a lane of the result for each of its lanes) */
        int64_t lanes = 0xffff;
        if (codegen_type_size(c, ast_node(c, arg[2])->ty) == 32)
            lanes = 0xff;
        if (!x64::x86_feature_has(features, X86_FEATURE_AVX512BW) ||
            !x64_known_argument(c, e, arg[3], &mask) || (mask & lanes) != lanes)
            return false;
    }
    *out = {};
    out->kind = X86Operator::Kind::Gather;
    out->code =
        found->flags |
        static_cast<uint32_t>(std::countr_zero(static_cast<uint64_t>(scale)));
    out->masked = masked;
    return true;
}

bool x64_gather_builtin_code(CodegenContext *e, uint32_t n, X86Operator *out)
{
    uint32_t fn = e->walk_state->function_symbol;
    return codegen::x64_gather_code(e->compile_context, e, n, fn, out);
}

/* lddqu: a load of 16 or 32 bytes from any address */
bool x64_load_code(cc::Unit *c, uint32_t n, uint32_t fn)
{
    const cc::Node *x = ast_node(c, n);
    if (x->c != 2)
        return false;
    const auto row =
        static_cast<unsigned>(c->ipool[ast_node(c, c->lists[x->b + 1])->a]);
    const X86Features features = cc::x86_features_get(c, fn);
    if (x->builtin_id() == cc::BuiltinId::X86Instruction)
        return !strcmp(frontend::x86_instructions[row].mnemonic, "lddqu") &&
               x64::x86_feature_has(features, X86_FEATURE_SSE3);
    return x->builtin_id() == cc::BuiltinId::X86Stencil &&
           !strcmp(x64_x86_stencil_name(row), "ia32_lddqu256") &&
           x64::x86_feature_has(features, X86_FEATURE_AVX2);
}

/* AVX-512's loads and stores of the lanes that a mask names, with those lanes
   next to each other in memory (expandload, compressstore) or not */
struct X64MaskMemoryBuiltin {
    std::string_view name; /* without its width and _mask */
    uint32_t flags;
    X86Operator::Kind kind;
};

bool x64_mask_memory_code(cc::Unit *c, uint32_t n, uint32_t fn,
                          X86Operator *out)
{
    using Kind = X86Operator::Kind;
    constexpr uint32_t bytes = vir::VirInsnFlagDotBytes;
    constexpr uint32_t words = vir::VirInsnFlagDotWords;
    constexpr uint32_t qwords = vir::VirInsnFlagDotQwords;
    constexpr uint32_t expand = vir::VirInsnFlagDotExpand;
    constexpr uint32_t compress = vir::VirInsnFlagDotCompress;
    static constexpr auto builtins = std::to_array<X64MaskMemoryBuiltin>({
        {.name = "loaddquqi", .flags = bytes, .kind = Kind::MaskLoad},
        {.name = "loaddquhi", .flags = words, .kind = Kind::MaskLoad},
        {.name = "loaddqusi", .flags = 0, .kind = Kind::MaskLoad},
        {.name = "loaddqudi", .flags = qwords, .kind = Kind::MaskLoad},
        {.name = "storedquqi", .flags = bytes, .kind = Kind::MaskStore},
        {.name = "storedquhi", .flags = words, .kind = Kind::MaskStore},
        {.name = "storedqusi", .flags = 0, .kind = Kind::MaskStore},
        {.name = "storedqudi", .flags = qwords, .kind = Kind::MaskStore},
        {.name = "loadups", .flags = 0, .kind = Kind::MaskLoad},
        {.name = "loadupd", .flags = qwords, .kind = Kind::MaskLoad},
        {.name = "loadaps", .flags = 0, .kind = Kind::MaskLoad},
        {.name = "loadapd", .flags = qwords, .kind = Kind::MaskLoad},
        {.name = "storeups", .flags = 0, .kind = Kind::MaskStore},
        {.name = "storeupd", .flags = qwords, .kind = Kind::MaskStore},
        {.name = "storeaps", .flags = 0, .kind = Kind::MaskStore},
        {.name = "storeapd", .flags = qwords, .kind = Kind::MaskStore},
        {.name = "movdqa32load", .flags = 0, .kind = Kind::MaskLoad},
        {.name = "movdqa64load", .flags = qwords, .kind = Kind::MaskLoad},
        {.name = "movdqa32store", .flags = 0, .kind = Kind::MaskStore},
        {.name = "movdqa64store", .flags = qwords, .kind = Kind::MaskStore},
        {.name = "expandloadqi",
         .flags = expand | bytes,
         .kind = Kind::MaskLoad},
        {.name = "expandloadhi",
         .flags = expand | words,
         .kind = Kind::MaskLoad},
        {.name = "expandloadsi", .flags = expand, .kind = Kind::MaskLoad},
        {.name = "expandloaddi",
         .flags = expand | qwords,
         .kind = Kind::MaskLoad},
        {.name = "expandloadsf", .flags = expand, .kind = Kind::MaskLoad},
        {.name = "expandloaddf",
         .flags = expand | qwords,
         .kind = Kind::MaskLoad},
        {.name = "compressstoreqi",
         .flags = compress | bytes,
         .kind = Kind::MaskStore},
        {.name = "compressstorehi",
         .flags = compress | words,
         .kind = Kind::MaskStore},
        {.name = "compressstoresi", .flags = compress, .kind = Kind::MaskStore},
        {.name = "compressstoredi",
         .flags = compress | qwords,
         .kind = Kind::MaskStore},
        {.name = "compressstoresf", .flags = compress, .kind = Kind::MaskStore},
        {.name = "compressstoredf",
         .flags = compress | qwords,
         .kind = Kind::MaskStore},
    });
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c != 4)
        return false;
    std::string_view name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, c->lists[x->b + 3])->a]));
    constexpr std::string_view prefix = "ia32_";
    constexpr std::string_view suffix = "_mask";
    if (!name.starts_with(prefix) || !name.ends_with(suffix) ||
        name.size() < prefix.size() + 3 + suffix.size())
        return false;
    name.remove_prefix(prefix.size());
    name.remove_suffix(suffix.size());
    const bool is_whole = name.ends_with("512");
    name.remove_suffix(3);
    for (const X64MaskMemoryBuiltin &known : builtins) {
        if (known.name != name)
            continue;
        const X86Features features = cc::x86_features_get(c, fn);
        const uint32_t lanes = known.flags & vir::VirInsnFlagDotLanes;
        unsigned feature = X86_FEATURE_AVX512F;
        if (lanes == bytes || lanes == words) {
            feature = X86_FEATURE_AVX512BW;
            if (known.flags & (expand | compress))
                feature = X86_FEATURE_AVX512VBMI2;
        }
        if (!x64::x86_feature_has(features, feature) ||
            (!is_whole &&
             !x64::x86_feature_has(features, X86_FEATURE_AVX512VL)))
            return false; /* (the stencil reports it) */
        out->kind = known.kind;
        out->code = known.flags;
        out->operands = 3;
        return true;
    }
    return false;
}

bool x64_mixed_builtin_code(CodegenContext *e, uint32_t n, X86Operator *out)
{
    uint32_t fn = e->walk_state->function_symbol;
    return codegen::x64_mixed_code(e->compile_context, e, n, fn, out);
}

/* the AVX-512 builtins of three operands on whole zmm registers: a table of
   three bits, a mask's choice between two vectors, a permutation of two, and
   the lanes a mask names moved together or apart */
struct X64TernaryBuiltin {
    const char *name;
    uint32_t flags;
    unsigned feature = X86_FEATURE_AVX512BW;
};
static constexpr auto x64_ternary_builtins = std::to_array<X64TernaryBuiltin>({
    {.name = "ia32_pternlogd512_mask", .flags = vir::VirInsnFlagDotTernary},
    {.name = "ia32_pternlogq512_mask", .flags = vir::VirInsnFlagDotTernary},
    {.name = "ia32_selectb_512",
     .flags = vir::VirInsnFlagDotMaskBlendD | vir::VirInsnFlagDotBytes},
    {.name = "ia32_selectw_512",
     .flags = vir::VirInsnFlagDotMaskBlendD | vir::VirInsnFlagDotWords},
    {.name = "ia32_selectq_512",
     .flags = vir::VirInsnFlagDotMaskBlendD | vir::VirInsnFlagDotQwords},
    {.name = "ia32_vpermi2vard512", .flags = vir::VirInsnFlagDotPermi2d},
    {.name = "ia32_vpermi2varqi512",
     .flags = vir::VirInsnFlagDotPermi2d | vir::VirInsnFlagDotBytes,
     .feature = X86_FEATURE_AVX512VBMI},
    {.name = "ia32_vpermi2varhi512",
     .flags = vir::VirInsnFlagDotPermi2d | vir::VirInsnFlagDotWords},
    {.name = "ia32_vpermi2varq512",
     .flags = vir::VirInsnFlagDotPermi2d | vir::VirInsnFlagDotQwords},
    {.name = "ia32_compressqi512_mask",
     .flags = vir::VirInsnFlagDotCompress | vir::VirInsnFlagDotBytes,
     .feature = X86_FEATURE_AVX512VBMI2},
    {.name = "ia32_compresshi512_mask",
     .flags = vir::VirInsnFlagDotCompress | vir::VirInsnFlagDotWords,
     .feature = X86_FEATURE_AVX512VBMI2},
    {.name = "ia32_compresssi512_mask", .flags = vir::VirInsnFlagDotCompress},
    {.name = "ia32_compressdi512_mask",
     .flags = vir::VirInsnFlagDotCompress | vir::VirInsnFlagDotQwords},
    {.name = "ia32_expandqi512_mask",
     .flags = vir::VirInsnFlagDotExpand | vir::VirInsnFlagDotBytes,
     .feature = X86_FEATURE_AVX512VBMI2},
    {.name = "ia32_expandhi512_mask",
     .flags = vir::VirInsnFlagDotExpand | vir::VirInsnFlagDotWords,
     .feature = X86_FEATURE_AVX512VBMI2},
    {.name = "ia32_expandsi512_mask", .flags = vir::VirInsnFlagDotExpand},
    {.name = "ia32_expanddi512_mask",
     .flags = vir::VirInsnFlagDotExpand | vir::VirInsnFlagDotQwords},
});

static bool x64_ternary_code(cc::Unit *c, CodegenContext *e, uint32_t n,
                             uint32_t fn, X86Operator *out)
{
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c < 4 ||
        !codegen_type_is_vector(c, x->ty) || codegen_type_size(c, x->ty) != 64)
        return false;
    const uint32_t *arg = &c->lists[x->b];
    const char *name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, arg[x->c - 1])->a]));
    const X86Features features = cc::x86_features_get(c, fn);
    if (!x64::x86_feature_has(features, X86_FEATURE_AVX512BW))
        return false;
    for (const X64TernaryBuiltin &row : x64_ternary_builtins) {
        if (strcmp(name, row.name) != 0)
            continue;
        if (!x64::x86_feature_has(features, row.feature))
            return false;
        *out = {};
        out->kind = X86Operator::Kind::Dot;
        out->code = row.flags;
        out->operands = 3;
        if (row.flags & vir::VirInsnFlagDotTernary) {
            int64_t table = 0, mask = 0, lanes = 0xffff;
            if (!strcmp(name, "ia32_pternlogq512_mask"))
                lanes = 0xff;
            if (!x64_known_argument(c, e, arg[3], &table) ||
                !x64_known_argument(c, e, arg[4], &mask) ||
                (mask & lanes) != lanes)
                return false;
            out->code |= static_cast<uint32_t>(table & 0xff) << 8;
        } else if (row.flags & vir::VirInsnFlagDotMaskBlendD) {
            /* mask, the lanes where it is set, the others */
            out->order = {2, 1, 0};
            out->mask_first = true;
        } else {
            /* (the instruction writes over the indices, and over what the
               mask leaves) */
            out->order = {1, 0, 2};
            out->mask_last = !(row.flags & vir::VirInsnFlagDotPermi2d);
        }
        return true;
    }
    return false;
}

/* vpdpbusd of 32 or 64 bytes: AVX-512 VNNI's, or AVX-VNNI's of 32 */
static bool x64_has_byte_dot(X86Features features, uint64_t bytes)
{
    const bool vnni = x64::x86_feature_has(features, X86_FEATURE_AVX512VNNI);
    if (bytes == 64)
        return vnni && x64::x86_feature_has(features, X86_FEATURE_AVX512BW);
    return bytes == 32 &&
           (x64::x86_feature_has(features, X86_FEATURE_AVXVNNI) ||
            (vnni && x64::x86_feature_has(features, X86_FEATURE_AVX512VL)));
}

/* the stencils on whole vectors that are one instruction of a register: max,
   min, sqrt, round, the permutes, and as vir::Op::X86Dot the fused
   multiply-add, the dot product of bytes and the blends (all lanes, the current rounding), node n in
   function fn; e: the walker's state, for the constants it holds, or null */
static bool x64_float_code(cc::Unit *c, CodegenContext *e, uint32_t n,
                           uint32_t fn, X86Operator *out)
{
    if (x64_ternary_code(c, e, n, fn, out))
        return true;
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || !x->c ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    uint64_t bytes = codegen_type_size(c, x->ty);
    const X86Features features = cc::x86_features_get(c, fn);
    /* (whole zmm float operations need AVX-512F alone, not the BW that
       VIR's other 64-byte values want) */
    bool foundation_only = false;
    if (bytes == 64) {
        foundation_only = !x64::x86_feature_has(features, X86_FEATURE_AVX512BW);
        if (!x64::x86_feature_has(features, X86_FEATURE_AVX512F))
            return false;
    } else if (bytes == 32) {
        if (!x64::x86_feature_has(features, X86_FEATURE_AVX2))
            return false;
    } else if (bytes != 16 ||
               !x64::x86_feature_has(features, X86_FEATURE_SSE2)) {
        return false; /* (16 bytes: only the square root below) */
    }
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    const char *name = x64_x86_stencil_name(
        static_cast<unsigned>(c->ipool[ast_node(c, arg[count])->a]));
    auto constant = [&](unsigned i, int64_t *known) {
        return x64_known_argument(c, e, arg[i], known);
    };
    /* a name's spelling at this width: ymm 256, zmm 512 */
    std::array<char, 64> spelled{};
    const char *ymm_or_zmm = "512", *lanes = "64";
    if (bytes == 32) {
        ymm_or_zmm = "256";
        lanes = "32";
    } else if (bytes == 16) {
        ymm_or_zmm = "128";
        lanes = "16";
    }
    auto is = [&](const char *pattern) {
        snprintf(spelled.data(), sizeof spelled, pattern, ymm_or_zmm, lanes);
        return !strcmp(name, spelled.data());
    };
    const char *mnemonic = nullptr;
    unsigned operands = 2;
    uint32_t bits = 0;
    int64_t rounding = 0, mask = 0, control = 0;
    bool fused = false, blend = false, swap_operands = false,
         accumulate = false;
    uint32_t select = 0;
    /* (the AVX-512 forms take the rounding mode; 4 is the current one) */
    if ((is("ia32_maxps%s") && bytes == 32 && count == 2) ||
        (is("ia32_maxps%s") && count == 3 && constant(2, &rounding) &&
         rounding == 4)) {
        mnemonic = "maxps";
    } else if ((is("ia32_minps%s") && bytes == 32 && count == 2) ||
               (is("ia32_minps%s") && count == 3 && constant(2, &rounding) &&
                rounding == 4)) {
        mnemonic = "minps";
    } else if (bytes == 64 && is("elementwise_popcount/%.0s%si1/1") &&
               count == 1 &&
               x64::x86_feature_has(features, X86_FEATURE_AVX512BITALG)) {
        /* (AVX512_BITALG's vpopcntb on the whole zmm) */
        mnemonic = "popcntb";
        operands = 1;
        bits = X64X86Unary;
    } else if (is("elementwise_sqrt/%.0s%sf4/1") && count == 1) {
        mnemonic = "sqrtps";
        operands = 1;
        bits = X64X86Unary;
    } else if (bytes == 32 && !strcmp(name, "ia32_roundps256") && count == 2 &&
               constant(1, &control)) {
        mnemonic = "roundps";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 64 && !strcmp(name, "ia32_rndscaleps_mask") &&
               count == 5 && constant(1, &control) && constant(3, &mask) &&
               (mask & 0xffff) == 0xffff && constant(4, &rounding) &&
               rounding == 4) {
        mnemonic = "rndscaleps";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if ((bytes == 32 && !strcmp(name, "ia32_cvtps2dq256") &&
                count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_cvtps2dq512_mask") &&
                count == 4 && constant(2, &mask) && (mask & 0xffff) == 0xffff &&
                constant(3, &rounding) && rounding == 4)) {
        mnemonic = "cvtps2dq";
        operands = 1;
        bits = X64X86Unary;
    } else if ((bytes == 32 && !strcmp(name, "ia32_rcpps256") && count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_rcp14ps512_mask") &&
                count == 3 && constant(2, &mask) &&
                (mask & 0xffff) == 0xffff)) {
        mnemonic = "rcpps";
        if (bytes == 64)
            mnemonic = "rcp14ps";
        operands = 1;
        bits = X64X86Unary;
    } else if ((bytes == 32 && !strcmp(name, "ia32_rsqrtps256") &&
                count == 1) ||
               (bytes == 64 && !strcmp(name, "ia32_rsqrt14ps512_mask") &&
                count == 3 && constant(2, &mask) &&
                (mask & 0xffff) == 0xffff)) {
        mnemonic = "rsqrtps";
        if (bytes == 64)
            mnemonic = "rsqrt14ps";
        operands = 1;
        bits = X64X86Unary;
    } else if (bytes == 32 &&
               (!strcmp(name, "ia32_cmpps256") ||
                !strcmp(name, "ia32_cmppd256")) &&
               count == 3 && constant(2, &control) && control >= 0 &&
               control < 32) {
        mnemonic = "cmpps";
        if (!strcmp(name, "ia32_cmppd256"))
            mnemonic = "cmppd";
        bits = X64X86Immediate | static_cast<uint32_t>(control) << 16;
    } else if (bytes == 32 && !strcmp(name, "ia32_permdi256") && count == 2 &&
               constant(1, &control)) {
        mnemonic = "permq";
        operands = 1;
        bits = X64X86Unary | X64X86Immediate |
               static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 32 && count == 2 &&
               (!strcmp(name, "ia32_permvarsf256") ||
                !strcmp(name, "ia32_permvarsi256"))) {
        mnemonic = "permd";
        if (!strcmp(name, "ia32_permvarsf256"))
            mnemonic = "permps";
        swap_operands = true;
    } else if (bytes == 64 && count == 2 &&
               (!strcmp(name, "ia32_permvardf512") ||
                !strcmp(name, "ia32_permvardi512") ||
                !strcmp(name, "ia32_permvarsf512") ||
                !strcmp(name, "ia32_permvarsi512"))) {
        /* the data, the indices: the instruction names the indices first */
        mnemonic = "permpd";
        if (!strcmp(name, "ia32_permvardi512"))
            mnemonic = "permq";
        else if (!strcmp(name, "ia32_permvarsf512"))
            mnemonic = "permps";
        else if (!strcmp(name, "ia32_permvarsi512"))
            mnemonic = "permd";
        swap_operands = true;
    } else if (bytes == 32 && !strcmp(name, "ia32_pblendd256") && count == 3 &&
               constant(2, &control)) {
        mnemonic = "pblendd";
        bits = X64X86Immediate | static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 32 &&
               (!strcmp(name, "ia32_permti256") ||
                !strcmp(name, "ia32_vperm2f128_ps256")) &&
               count == 3 && constant(2, &control)) {
        mnemonic = "perm2i128";
        if (!strcmp(name, "ia32_vperm2f128_ps256"))
            mnemonic = "perm2f128";
        bits = X64X86Immediate | static_cast<uint32_t>(control & 0xff) << 16;
    } else if (bytes == 64 && count == 3 &&
               (!strcmp(name, "ia32_selectps_512") ||
                !strcmp(name, "ia32_selectd_512"))) {
        /* mask, the lanes where it is set, the others */
        operands = 3;
        fused = true;
        select = vir::VirInsnFlagDotMaskBlendPs;
        if (!strcmp(name, "ia32_selectd_512"))
            select = vir::VirInsnFlagDotMaskBlendD;
    } else if (bytes == 32 && !strcmp(name, "ia32_blendvps256") && count == 3) {
        operands = 3;
        fused = true;
        blend = true;
    } else if (bytes == 64 && !strcmp(name, "ia32_vpermi2varpd512") &&
               count == 3) {
        operands = 3;
        fused = true;
        select = vir::VirInsnFlagDotPermi2pd;
    } else if (is("ia32_vpdpbusd%s") && count == 3 &&
               x64_has_byte_dot(features, bytes)) {
        operands = 3;
        fused = true;
        accumulate = true;
    } else if (is("elementwise_fma/%.0s%sf4/3") && count == 3 &&
               (bytes == 64 ||
                x64::x86_feature_has(features, X86_FEATURE_FMA))) {
        operands = 3;
        fused = true;
    } else {
        return false;
    }
    if (bytes == 16 && (fused || strcmp(mnemonic, "sqrtps")))
        return false;
    if (foundation_only &&
        ((fused && select != vir::VirInsnFlagDotPermi2pd) || swap_operands))
        return false;
    *out = {};
    out->operands = static_cast<uint8_t>(operands);
    if (!fused) {
        out->kind = X86Operator::Kind::Whole;
        if (swap_operands)
            out->order = {1, 0, 2};
        else if (operands == 1)
            out->order = {0, 0, 0};
        if (!x64_x86_operator_find(mnemonic, &out->code))
            return false;
        out->code |= bits;
        return true;
    }
    out->kind = X86Operator::Kind::Dot;
    out->code = select;
    if (select == vir::VirInsnFlagDotPermi2pd) {
        /* (vpermi2pd writes over the indices: they accumulate) */
        out->order = {1, 0, 2};
    } else if (select) {
        out->order = {2, 1, 0};
        out->mask_first = true;
    } else if (accumulate) { /* the sums, the unsigned bytes, the signed */
        out->code = 0;
    } else if (blend) { /* a, b, mask: b where the mask's sign bit is set */
        out->code = vir::VirInsnFlagDotBlend;
    } else { /* a * b + c: c accumulates */
        out->code = vir::VirInsnFlagDotFma;
        out->order = {2, 0, 1};
    }
    return true;
}

bool x64_float_builtin_code(CodegenContext *e, uint32_t n, X86Operator *out)
{
    uint32_t fn = e->walk_state->function_symbol;
    return codegen::x64_float_code(e->compile_context, e, n, fn, out);
}

X86Operator x64_operator_of(cc::Unit *c, uint32_t n, uint32_t fn)
{
    X86Operator out;
    const cc::Node *x = ast_node(c, n);
    if (x->op != cc::AstNodeKind::Builtin || !x->c)
        return out;
    if (codegen::x64_load_code(c, n, fn)) {
        out.kind = X86Operator::Kind::Load;
        out.operands = 1;
        return out;
    }
    if (codegen::x64_mask_memory_code(c, n, fn, &out))
        return out;
    bool count = false;
    if (codegen_type_is_vector(c, x->ty) &&
        (codegen_type_size(c, x->ty) >= 32 ||
         codegen::x64_is_table_shift(c, x)) &&
        x64_halved_code(c, n, fn, &out.code, &count)) {
        out.kind = X86Operator::Kind::Halved;
        if (count)
            out.kind = X86Operator::Kind::Count;
        out.operands = 2;
        return out;
    }
    if (codegen::x64_float_code(c, nullptr, n, fn, &out) ||
        codegen::x64_mixed_code(c, nullptr, n, fn, &out) ||
        codegen::x64_gather_code(c, nullptr, n, fn, &out))
        return out;
    out = {};
    unsigned operands = 0;
    /* vmovmskps of a whole ymm register */
    if (x->builtin_id() == cc::BuiltinId::X86Stencil && x->c == 2 &&
        !strcmp(x64_x86_stencil_name(static_cast<unsigned>(
                    c->ipool[ast_node(c, c->lists[x->b + 1])->a])),
                "ia32_movmskps256") &&
        x64::x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_AVX2) &&
        x64_x86_operator_find("movmskps", &out.code)) {
        out.kind = X86Operator::Kind::Scalar;
        out.operands = 1;
        return out;
    }
    if (!x64_table_code(c, nullptr, n, fn, &out.code, &operands))
        return out;
    const uint32_t *arg = &c->lists[x->b];
    uint64_t bytes = codegen_type_size(c, x->ty);
    if (!codegen_type_is_vector(c, x->ty)) {
        if (operands != 1 || bytes != 4)
            return out;
        bytes = 16;
        out.kind = X86Operator::Kind::Scalar;
    } else {
        if (bytes != 16 && bytes != 32 && bytes != 64)
            return out;
        out.kind = X86Operator::Kind::Whole;
    }
    for (unsigned i = 0; i < operands; i++) {
        cc::AstQualifiedType at = ast_node(c, arg[i])->ty;
        if (!codegen_type_is_vector(c, at) || codegen_type_size(c, at) != bytes)
            out.kind = X86Operator::Kind::None;
    }
    out.operands = static_cast<uint8_t>(operands);
    return out;
}

bool x64_operator_named(const char *mnemonic, int count, uint32_t *code)
{
    if (!x64_x86_operator_find(mnemonic, code))
        return false;
    if (count >= 0)
        *code |= X64X86Shift | static_cast<uint32_t>(count) << 16;
    return true;
}

bool x64_operator_with_immediate(const char *mnemonic, uint32_t immediate,
                                 uint32_t *code)
{
    if (!x64_x86_operator_find(mnemonic, code))
        return false;
    *code |= X64X86Immediate | immediate << 16;
    return true;
}

bool x64_unary_operator_named(const char *mnemonic, uint32_t *code)
{
    if (!x64_x86_operator_find(mnemonic, code))
        return false;
    *code |= X64X86Unary;
    return true;
}

bool x64_unary_operator_with_immediate(const char *mnemonic, uint32_t immediate,
                                       uint32_t *code)
{
    if (!x64_operator_with_immediate(mnemonic, immediate, code))
        return false;
    *code |= X64X86Unary;
    return true;
}

bool x64_instruction_named(const char *mnemonic, bool is_unary, int immediate,
                           uint32_t *code)
{
    if (!x64_x86_operator_find(mnemonic, code)) {
        uint32_t row = 0;
        while (row < frontend::x86_instructions.size() &&
               strcmp(frontend::x86_instructions[row].mnemonic, mnemonic) != 0)
            row++;
        if (row == frontend::x86_instructions.size())
            return false;
        *code = row | X64X86Table;
    }
    if (is_unary)
        *code |= X64X86Unary;
    if (immediate >= 0)
        *code |= X64X86Immediate | static_cast<uint32_t>(immediate) << 16;
    return true;
}

bool x64_shuffle_of(const int *bytes, X86Shuffle *out)
{
    return codegen::x64_shuffle_instructions(bytes, out);
}

int x64_x86_crossing_builtin(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    if (x->builtin_id() != cc::BuiltinId::X86Stencil || x->c < 2)
        return 0;
    auto row = static_cast<unsigned>(
        c->ipool[ast_node(c, c->lists[x->b + x->c - 1])->a]);
    const char *name = x64_x86_stencil_name(row);
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    if (!x64::x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_AVX2))
        return 0;
    if (!strcmp(name, "ia32_movmskps256"))
        return 1;
    if (!strcmp(name, "ia32_permvarsi256"))
        return 2;
    if (!strcmp(name, "ia32_permvarsf256"))
        return 12;
    return 0;
}
} // namespace codegen

} // extern "C++"
