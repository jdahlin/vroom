/*
 * simd.cpp: GNU vector operations on 16-byte vectors as SSE2 instructions,
 * in place of the walker's lane-by-lane loop (codegen/walk/expression.cpp,
 * walk_vector_lanes_emit).  The operands are loaded into xmm temporaries from
 * the vectors' addresses, one instruction (a few for the predicates SSE2 does
 * not have) is applied, and the result is stored to its frame object.  What
 * SSE2 cannot express stays lane by lane.
 */
#include "x64-internal.h"
#include "../../../codegen/walk/proto.h"
#include "common/span.h"

/* how an operation is done: op on (xmm a, xmm b), the operands swapped, the
   result inverted; both signs flipped first for an unsigned order */
struct x64_simd_plan {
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

static x64_simd_plan x64_simd_float_plan(int op, bool single)
{
    x64_simd_plan p = {};
    switch (op) {
    case lex::LEX_TOKEN_PLUS: {
        if (single) {
            p.op = "addps";
        } else {
            p.op = "addpd";
        }
    } break;
    case lex::LEX_TOKEN_MINUS: {
        if (single) {
            p.op = "subps";
        } else {
            p.op = "subpd";
        }
    } break;
    case lex::LEX_TOKEN_STAR: {
        if (single) {
            p.op = "mulps";
        } else {
            p.op = "mulpd";
        }
    } break;
    case lex::LEX_TOKEN_SLASH: {
        if (single) {
            p.op = "divps";
        } else {
            p.op = "divpd";
        }
    } break;
    case lex::LEX_TOKEN_EQUAL_EQUAL: {
        if (single) {
            p.op = "cmpeqps";
        } else {
            p.op = "cmpeqpd";
        }
    } break;
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL: {
        if (single) {
            p.op = "cmpneqps";
        } else {
            p.op = "cmpneqpd";
        }
    } break;
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_GREATER: {
        if (single) {
            p.op = "cmpltps";
        } else {
            p.op = "cmpltpd";
        }
    }
        p.swap = op == lex::LEX_TOKEN_GREATER;
        break;
    case lex::LEX_TOKEN_LESS_EQUAL:
    case lex::LEX_TOKEN_GREATER_EQUAL: {
        if (single) {
            p.op = "cmpleps";
        } else {
            p.op = "cmplepd";
        }
    }
        p.swap = op == lex::LEX_TOKEN_GREATER_EQUAL;
        break;
    default:
        break;
    }
    return p;
}

static x64_simd_plan x64_simd_integer_plan(int op, unsigned size,
                                           bool is_signed)
{
    x64_simd_plan p = {};
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        p.op = x64_simd_by_width(size, "paddb", "paddw", "paddd", "paddq");
        break;
    case lex::LEX_TOKEN_MINUS:
        p.op = x64_simd_by_width(size, "psubb", "psubw", "psubd", "psubq");
        break;
    case lex::LEX_TOKEN_STAR:
        /* SSE2 has no pmulld: x64_simd_multiply_dwords */
        p.op = x64_simd_by_width(size, nullptr, "pmullw", "pmuludq", nullptr);
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        p.op = "pand";
        break;
    case lex::LEX_TOKEN_PIPE:
        p.op = "por";
        break;
    case lex::LEX_TOKEN_CARET:
        p.op = "pxor";
        break;
    case lex::LEX_TOKEN_EQUAL_EQUAL:
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        p.op =
            x64_simd_by_width(size, "pcmpeqb", "pcmpeqw", "pcmpeqd", nullptr);
        p.invert = op == lex::LEX_TOKEN_EXCLAMATION_EQUAL;
        break;
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_GREATER:
    case lex::LEX_TOKEN_LESS_EQUAL:
    case lex::LEX_TOKEN_GREATER_EQUAL:
        /* only "greater" exists: a < b is b > a, a <= b is not a > b */
        p.op =
            x64_simd_by_width(size, "pcmpgtb", "pcmpgtw", "pcmpgtd", nullptr);
        p.swap =
            op == lex::LEX_TOKEN_LESS || op == lex::LEX_TOKEN_GREATER_EQUAL;
        p.invert = op == lex::LEX_TOKEN_LESS_EQUAL ||
                   op == lex::LEX_TOKEN_GREATER_EQUAL;
        p.bias = !is_signed;
        break;
    case lex::LEX_TOKEN_LESS_LESS:
        p.op = x64_simd_by_width(size, nullptr, "psllw", "pslld", "psllq");
        break;
    case lex::LEX_TOKEN_GREATER_GREATER:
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

static x64_simd_plan x64_simd_plan_for(codegen_context *e, int op,
                                       cc::ast_qualified_type vt, bool a_vector,
                                       bool b_vector, bool unary,
                                       unsigned width = 16)
{
    cc::Context *c = e->compile_context;
    x64_simd_plan none = {};
    cc::ast_qualified_type et = T(c, vt)->base;
    unsigned size = static_cast<unsigned>(codegen_type_size(c, et));
    bool shift =
        op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER;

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
        x64_simd_plan p = {};
        if (op == lex::LEX_TOKEN_TILDE)
            p = x64_simd_integer_plan(lex::LEX_TOKEN_CARET, size, true);
        else if (op == lex::LEX_TOKEN_MINUS)
            p = x64_simd_integer_plan(lex::LEX_TOKEN_MINUS, size, true);
        return p;
    }
    /* a shift takes one count for every lane */
    if (shift && (!a_vector || b_vector))
        return none;
    return x64_simd_integer_plan(op, size, walk_type_is_signed(c, et));
}

VPRIV bool x64_vector_operation_exists(codegen_context *e, int op,
                                       cc::ast_qualified_type vt, bool a_vector,
                                       bool b_vector, bool unary)
{
    return x64_simd_plan_for(e, op, vt, a_vector, b_vector, unary).op !=
           nullptr;
}

VPRIV const char *x64_prefetch_name(int kind)
{
    static const char *const names[] = {
        "prefetchnta", "prefetcht2", "prefetcht1", "prefetcht0", "prefetchw"};

    return names[kind];
}

/* ---- shuffles: a __builtin_shufflevector of two 16-byte vectors, as the 16
 * source bytes it takes (0-15 the first operand, 16-31 the second, -1 any) */

enum x64_shuffle_kind {
    X64_SHUFFLE_NONE,
    X64_SHUFFLE_UNPACK, /* punpckl/h of lanes `width` wide */
    X64_SHUFFLE_DWORDS, /* pshufd */
    X64_SHUFFLE_PAIRS,  /* shufps: two dwords of each source */
    X64_SHUFFLE_LOW,    /* pshuflw */
    X64_SHUFFLE_HIGH,   /* pshufhw */
    X64_SHUFFLE_ROTATE, /* 16 consecutive bytes of the two */
    X64_SHUFFLE_EVEN    /* the even lanes `width` wide of both */
};

struct x64_shuffle_plan {
    x64_shuffle_kind kind;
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
                                       const x64_shuffle_plan *p)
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
    if (*operand < 0)
        *operand = 0;
    return true;
}

static bool x64_shuffle_words_keep(const int *bytes, int from, int operand)
{
    for (int i = from * 2; i < from * 2 + 8; i++)
        if (!x64_shuffle_byte_is(bytes[i], operand * 16 + i))
            return false;
    return true;
}

static x64_shuffle_plan x64_shuffle_plan_for(const int *bytes)
{
    x64_shuffle_plan p = {};

    for (p.width = 1; p.width <= 8; p.width *= 2)
        for (int pair = 0; pair < 8; pair++) {
            p.first = pair & 1;
            p.second = (pair >> 1) & 1;
            p.high = pair >> 2;
            if (x64_shuffle_unpack_matches(bytes, &p)) {
                p.kind = X64_SHUFFLE_UNPACK;
                return p;
            }
        }
    p = {};
    if (x64_shuffle_control(bytes, 4, 0, &p.first, &p.control)) {
        p.kind = X64_SHUFFLE_DWORDS;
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
            if (p.first < 0)
                p.first = 0;
            if (p.second < 0)
                p.second = 0;
            p.control = low | (high << 4);
            p.kind = X64_SHUFFLE_PAIRS;
            return p;
        }
    }
    if (x64_shuffle_control(bytes, 2, 0, &p.first, &p.control) &&
        x64_shuffle_words_keep(bytes, 4, p.first)) {
        p.kind = X64_SHUFFLE_LOW;
        return p;
    }
    if (x64_shuffle_control(bytes, 2, 4, &p.first, &p.control) &&
        x64_shuffle_words_keep(bytes, 0, p.first)) {
        p.kind = X64_SHUFFLE_HIGH;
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
                p.kind = X64_SHUFFLE_ROTATE;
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
                p.kind = X64_SHUFFLE_EVEN;
                return p;
            }
        }
    }
    p.kind = X64_SHUFFLE_NONE;
    return p;
}

VPRIV bool x64_vector_shuffle_exists(codegen_context *e, const int *bytes)
{
    return !x64_target_has_no_simd(e) &&
           x64_shuffle_plan_for(bytes).kind != X64_SHUFFLE_NONE;
}

/* ---- builtins that are one instruction (frontend/x86-instructions.inc) */

enum x64_form {
    BINARY,         /* op b, a */
    UNARY,          /* op a, a */
    BINARY_CONTROL, /* op $k, b, a */
    UNARY_CONTROL,  /* op $k, a, a */
    BINARY_XMM0,    /* op b, a with the third operand in xmm0 */
    SHIFT,          /* op count, a: the count in an xmm */
    LOAD,           /* op (p), a */
    TO_GENERAL,     /* op a, r */
    COMPARE,        /* the mask's lowest bit of cmp b, a */
    COMPARE_SWAPPED,
    PTEST /* ptest b, a, then the mnemonic's condition */
};

struct x64_instruction {
    const char *name, *signature, *mnemonic;
    x64_form form;
    const char *feature;
};

/* frontend/x86-stencil-names.inc's spellings, by row */
VPRIV const char *x64_x86_stencil_name(unsigned row)
{
    static const char *const names[] = {
#define X86_STENCIL(name, signature) name,
#include "frontend/x86-stencil-names.inc"
#undef X86_STENCIL
    };
    if (row >= sizeof names / sizeof *names)
        return "";
    return names[row];
}

static const x64_instruction x64_instructions[] = {
#define X86_INSTRUCTION(name, signature, mnemonic, form, feature)              \
    {name, signature, mnemonic, form, feature},
#include "frontend/x86-instructions.inc"
#undef X86_INSTRUCTION
};

/* ---- builtins that are a stencil of clang's code (tools/gen-x86stencils.py) */

/* the names, one after another */
static const char x64_stencil_names[] =
#define X86_STENCIL(name, signature) name "\0"
#include "frontend/x86-stencil-names.inc"
#undef X86_STENCIL
    ;

static const char *x64_stencil_name(unsigned row)
{
    const char *name = x64_stencil_names;

    while (row--)
        name += strlen(name) + 1;
    return name; /* (without "__builtin_") */
}

/* ---- the same instructions as VIR operations (arch/x64/vir) */

/* the lane-wise operators' single instructions */
static const char *const x64_x86_operators[] = {
    "paddb",      "paddw",       "paddd",       "paddq",       "psubb",
    "psubw",      "psubd",       "psubq",       "pmullw",      "pand",
    "por",        "pxor",        "pcmpeqb",     "pcmpeqw",     "pcmpeqd",
    "pcmpgtb",    "pcmpgtw",     "pcmpgtd",     "addps",       "addpd",
    "subps",      "subpd",       "mulps",       "mulpd",       "divps",
    "divpd",      "cmpeqps",     "cmpeqpd",     "cmpneqps",    "cmpneqpd",
    "cmpltps",    "cmpltpd",     "cmpleps",     "cmplepd",     "psllw",
    "pslld",      "psllq",       "psraw",       "psrad",       "psrlw",
    "psrld",      "psrlq",       "punpcklbw",   "punpcklwd",   "punpckldq",
    "punpcklqdq", "punpckhbw",   "punpckhwd",   "punpckhdq",   "punpckhqdq",
    "pshufd",     "shufps",      "pshuflw",     "pshufhw",     "psrldq",
    "pslldq",     "packuswb",    "packssdw",    "packsswb",    "packusdw",
    "pmaddubsw",  "pmaddwd",     "pmulhw",      "pmulhuw",     "pmulhrsw",
    "pshufb",     "pminsw",      "pmaxsw",      "movmskps",    "pext",
    "pdep",       "pbroadcastb", "pbroadcastw", "pbroadcastd", "permd",
    "permps",     "pblendd",     "maxps",       "minps",       "sqrtps",
    "rndscaleps", "roundps",     "pmuludq",     "cvtps2dq",    "rcpps",
    "rcp14ps",    "cvtdq2ps",    "cvttps2dq",   "extractf128", "extracti64x4",
    "permq",      "perm2i128",   "perm2f128",   "pgatherdd",   "gatherdps",
    "pgatherdq",  "gatherdpd",   "cvtph2ps",    "cvtps2ph",    "extracti32x8",
    "insertf128", "insertf32x4", "insertf64x4", "inserti64x4", "pmovdw",
    "permpd",     "pmulld",      "pmovzxdq",    "pmovsxdq",    "cvtuqq2ps",
    "cvtqq2ps",   "cvtuqq2pd",   "cvtqq2pd",    "pmovqd",      "pmovwb",
    "pmovqw",     "pmovdb",      "cmpps",       "cmppd",       "rsqrtps",
    "rsqrt14ps",  "cvttpd2dq",   "ptestz",      "ptestc",      "popcntb"};

/* whether the operator can be emitted on zmm registers: a byte or word
   compare, through a mask register; no other compare, and no shuffle */
VPRIV bool x64_x86_code_exists_on_zmm(uint32_t code)
{
    static const char *const without[] = {"pcmp", "cmp",    "punpck", "pshuf",
                                          "shuf", "psrldq", "pslldq", "movmsk",
                                          "pext", "pdep"};
    const char *name = x64_x86_operators[code & 0xfff];

    if (code & X64_X86_TABLE)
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

VPRIV const char *x64_x86_code_mnemonic(uint32_t code)
{
    if (code & X64_X86_TABLE)
        return x64_instructions[code & 0xfff].mnemonic;
    return x64_x86_operators[code & 0xfff];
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

namespace codegen
{
VPRIV bool x64_x86_operator_code(const char *mnemonic, uint32_t *code)
{
    return x64_x86_operator_find(mnemonic, code);
}
} // namespace codegen

/* every lane of a vector of type vt shifted by the constant count */
VPRIV bool x64_x86_shift_code(codegen_context *e, int op,
                              cc::ast_qualified_type vt, int64_t count,
                              uint32_t *code)
{
    x64_simd_plan p = x64_simd_plan_for(
        e, op, vt, true, false, false,
        static_cast<unsigned>(codegen_type_size(e->compile_context, vt)));

    if (!p.op || count < 0 || count > 255 || !x64_x86_operator_find(p.op, code))
        return false;
    *code |= X64_X86_SHIFT | static_cast<uint32_t>(count) << 16;
    return true;
}

/* the code that shifts by count as code (a shift by a count in a register) does, with the
   count in the instruction; false when code is no such shift */
VPRIV bool x64_x86_shift_immediate_code(uint32_t code, uint32_t count,
                                        uint32_t *out)
{
    static const char *const shifts[] = {"psllw", "pslld", "psllq", "psraw",
                                         "psrad", "psrlw", "psrld", "psrlq"};

    if (code >= sizeof x64_x86_operators / sizeof *x64_x86_operators)
        return false;
    if (count > 255) /* (past every lane's width, as 255 is) */
        count = 255;
    for (const char *shift : shifts)
        if (!strcmp(shift, x64_x86_operators[code])) {
            *out = code | X64_X86_SHIFT | count << 16;
            return true;
        }
    return false;
}

/* the code of the operator named mnemonic when code is the operator `is`, else false */
VPRIV bool x64_x86_operator_is(uint32_t code, const char *is)
{
    return code < sizeof x64_x86_operators / sizeof *x64_x86_operators &&
           !strcmp(x64_x86_operators[code], is);
}

VPRIV uint32_t x64_x86_operator_code(const char *mnemonic)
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
    uint32_t code = 0;

    x64_x86_operator_find(mnemonic, &code);
    return code | X64_X86_SHIFT | static_cast<uint32_t>(count) << 16;
}

/* the instructions of a planned shuffle */
VPRIV bool x64_x86_shuffle_code(codegen_context *e, const int *bytes,
                                x64_x86_shuffle *out)
{
    if (x64_target_has_no_simd(e))
        return false;
    x64_shuffle_plan p = x64_shuffle_plan_for(bytes);
    const char *mnemonic = nullptr;
    uint32_t extra = 0;

    *out = {};
    out->first = p.first;
    out->second = -1;
    switch (p.kind) {
    case X64_SHUFFLE_UNPACK:
        mnemonic =
            x64_simd_by_width(static_cast<unsigned>(p.width), "punpcklbw",
                              "punpcklwd", "punpckldq", "punpcklqdq");
        if (p.high)
            mnemonic =
                x64_simd_by_width(static_cast<unsigned>(p.width), "punpckhbw",
                                  "punpckhwd", "punpckhdq", "punpckhqdq");
        out->second = p.second;
        break;
    case X64_SHUFFLE_PAIRS:
        mnemonic = "shufps";
        out->second = p.second;
        extra = X64_X86_IMMEDIATE;
        break;
    case X64_SHUFFLE_DWORDS:
        mnemonic = "pshufd";
        extra = X64_X86_IMMEDIATE | X64_X86_UNARY;
        break;
    case X64_SHUFFLE_LOW:
        mnemonic = "pshuflw";
        extra = X64_X86_IMMEDIATE | X64_X86_UNARY;
        break;
    case X64_SHUFFLE_HIGH:
        mnemonic = "pshufhw";
        extra = X64_X86_IMMEDIATE | X64_X86_UNARY;
        break;
    case X64_SHUFFLE_ROTATE:
        mnemonic = "por";
        out->second = p.second;
        out->steps = 1;
        out->before[0][0] = x64_x86_by_count("psrldq", p.width);
        out->before[1][0] = x64_x86_by_count("pslldq", 16 - p.width);
        break;
    case X64_SHUFFLE_EVEN:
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
    case X64_SHUFFLE_NONE:
        return false;
    }
    if (!mnemonic || !x64_x86_operator_find(mnemonic, &out->code))
        return false;
    out->code |= extra;
    if (extra & X64_X86_IMMEDIATE)
        out->code |= static_cast<uint32_t>(p.control & 0xff) << 16;
    return true;
} /* the code of a binary operator on two vectors of type vt that is one
   instruction, its operands swapped when *swapped */
VPRIV bool x64_vector_plan_get(codegen_context *e, int op,
                               cc::ast_qualified_type vt, bool a_vector,
                               bool b_vector, bool unary, X64VectorPlan *out)
{
    cc::Context *c = e->compile_context;
    x64_simd_plan p =
        x64_simd_plan_for(e, op, vt, a_vector, b_vector, unary,
                          static_cast<unsigned>(codegen_type_size(c, vt)));

    if (!p.op || codegen_type_is_float(c, T(c, vt)->base) ||
        op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER)
        return false;
    out->dwords = op == lex::LEX_TOKEN_STAR && !unary &&
                  codegen_type_size(c, T(c, vt)->base) == 4;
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

VPRIV bool x64_x86_operation_code(codegen_context *e, int op,
                                  cc::ast_qualified_type vt, uint32_t *code,
                                  bool *swapped)
{
    cc::Context *c = e->compile_context;
    x64_simd_plan p = x64_simd_plan_for(
        e, op, vt, true, true, false,
        static_cast<unsigned>(codegen_type_size(e->compile_context, vt)));
    bool dwords = op == lex::LEX_TOKEN_STAR &&
                  codegen_type_size(c, T(c, vt)->base) == 4 &&
                  !codegen_type_is_float(c, T(c, vt)->base);

    if (dwords && p.op && codegen_type_size(c, vt) >= 32) {
        /* (a ymm or zmm register: AVX2's and AVX-512's vpmulld) */
        *swapped = false;
        return x64_x86_operator_find("pmulld", code);
    }
    if (!p.op || p.invert || p.bias || dwords ||
        op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER)
        return false;
    if (!x64_x86_operator_find(p.op, code))
        return false;
    *swapped = p.swap;
    return true;
}

/* the integer constant of a builtin's argument: its value, or a parameter of
   an inlined function that the walker holds as one (`(__mmask16)-1` in
   clang's `_mm512_mask_floor_ps(a, mask, b)`) */
VPRIV bool x64_x86_constant_argument(codegen_context *e, uint32_t n,
                                     cc::Value *out)
{
    cc::Context *c = e->compile_context;

    if (cc::eval(c, n, out) && out->kind == cc::CC_VALUE_INTEGER)
        return true;
    const cc::node *x = N(n);
    walk_state *W = e->walk_state;

    if (x->op != cc::AST_NODE_VARIABLE ||
        W->constant_generations[x->a] != W->generation ||
        W->constant_values[x->a].kind != CODEGEN_VALUE_CONSTANT)
        return false;
    out->kind = cc::CC_VALUE_INTEGER;
    out->i = static_cast<decltype(out->i)>(W->constant_values[x->a].integer);
    return true;
}

/* the code of a builtin of the instruction table that takes vectors (and a
   constant) to a vector; the target must have its feature */
VPRIV bool x64_x86_builtin_code(codegen_context *e, uint32_t n, uint32_t *code,
                                unsigned *operands)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    if (x->aux != cc::CC_BUILTIN_X86_INSTRUCTION)
        return false;
    const uint32_t *arg = &c->lists[x->b];
    unsigned count = x->c - 1;
    unsigned row = static_cast<unsigned>(c->ipool[N(arg[count])->a]);
    const x64_instruction *in = &x64_instructions[row];
    uint32_t fn;
    if (e->walk_state->inline_call) {
        fn = e->walk_state->inline_call->function;
    } else {
        fn = e->walk_state->function_symbol;
    }
    int feature = x86_feature_find(in->feature);

    if (feature < 0 || !x86_feature_has(cc::x86_features_get(c, fn),
                                        static_cast<unsigned>(feature)))
        return false; /* (the direct emitter reports it) */
    *code = row | X64_X86_TABLE;
    *operands = count;
    switch (in->form) {
    case BINARY:
        return true;
    case UNARY:
        *code |= X64_X86_UNARY;
        return true;
    case BINARY_CONTROL:
    case UNARY_CONTROL: {
        cc::Value value;
        if (!x64_x86_constant_argument(e, arg[count - 1], &value))
            return false;
        *code |= X64_X86_IMMEDIATE | static_cast<uint32_t>(value.i & 0xff)
                                         << 16;
        if (in->form == UNARY_CONTROL)
            *code |= X64_X86_UNARY;
        *operands = count - 1;
        return true;
    }
    case TO_GENERAL: /* (movmsk: the x86 operation with a scalar result) */
        *code |= X64_X86_UNARY;
        return true;
    case BINARY_XMM0:
    case SHIFT:
    case LOAD:
    case COMPARE:
    case COMPARE_SWAPPED:
    case PTEST:
        break;
    }
    return false;
}

/* the AVX2 and AVX-512 builtins that work on each 128-bit part alone, named
   without the width: the instruction of a part, and whether the second operand is a shift count */
static const struct x64_halved_builtin {
    const char *name, *mnemonic;
    bool count;
} x64_halved_builtins[] = {
    {"ia32_psllwi", "psllw", true},
    {"ia32_pslldi", "pslld", true},
    {"ia32_psllqi", "psllq", true},
    {"ia32_psrlwi", "psrlw", true},
    {"ia32_psrldi", "psrld", true},
    {"ia32_psrlqi", "psrlq", true},
    {"ia32_psrawi", "psraw", true},
    {"ia32_psradi", "psrad", true},
    {"ia32_packsswb", "packsswb", false},
    {"ia32_packssdw", "packssdw", false},
    {"ia32_packuswb", "packuswb", false},
    {"ia32_packusdw", "packusdw", false},
    {"ia32_pmaddubsw", "pmaddubsw", false},
    {"ia32_pmaddwd", "pmaddwd", false},
    {"ia32_pmulhw", "pmulhw", false},
    {"ia32_pmulhuw", "pmulhuw", false},
    {"ia32_pmulhrsw", "pmulhrsw", false},
    {"ia32_pshufb", "pshufb", false},
};

/* the code of the half's instruction of such a builtin, node n; the target
   must have AVX2 */
VPRIV bool x64_x86_halved_code(codegen_context *e, uint32_t n, uint32_t *code,
                               bool *count)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    if (x->aux != cc::CC_BUILTIN_X86_STENCIL || x->c != 3)
        return false;
    unsigned row = static_cast<unsigned>(c->ipool[N(c->lists[x->b + 2])->a]);
    const char *name = x64_stencil_name(row);
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    size_t length = strlen(name);
    unsigned feature = X86_FEATURE_AVX2;

    if (length < 4)
        return false;
    if (!strcmp(name + length - 3, "512"))
        feature = X86_FEATURE_AVX512BW;
    else if (strcmp(name + length - 3, "256"))
        return false;
    if (!x86_feature_has(cc::x86_features_get(c, fn), feature))
        return false; /* (the direct emitter reports it) */
    for (const x64_halved_builtin &h : x64_halved_builtins)
        if (strlen(h.name) == length - 3 &&
            !strncmp(name, h.name, length - 3)) {
            *count = h.count;
            return x64_x86_operator_find(h.mnemonic, code);
        }
    return false;
}

VPRIV int x64_x86_crossing_builtin(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    if (x->aux != cc::CC_BUILTIN_X86_STENCIL || x->c < 2)
        return 0;
    unsigned row =
        static_cast<unsigned>(c->ipool[N(c->lists[x->b + x->c - 1])->a]);
    const char *name = x64_stencil_name(row);
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    if (x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_BMI2)) {
        /* bit gather and scatter: on general registers */
        static const char *const bits[] = {"ia32_pext_si", "ia32_pext_di",
                                           "ia32_pdep_si", "ia32_pdep_di"};

        for (int i = 0; i < 4; i++)
            if (!strcmp(name, bits[i]))
                return 4 + i;
    }
    /* (the width is the built function's; an intrinsic's own target names
       only what its instruction needs) */
    bool zmm =
        x86_feature_has(cc::x86_features_get(c, e->walk_state->function_symbol),
                        X86_FEATURE_AVX512BW);

    if (zmm &&
        x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_AVX512VNNI) &&
        (!strcmp(name, "ia32_vpdpbusd512") ||
         !strcmp(name, "ia32_vpdpbusd256")))
        return 8;
    if (zmm && !strcmp(name, "ia32_cmpd512_mask") && x->c == 5) {
        /* a, b, the predicate, the mask: only an unmasked one */
        const uint32_t *argument = &c->lists[x->b];
        cc::Value predicate, mask;

        if (x64_x86_constant_argument(e, argument[2], &predicate) &&
            x64_x86_constant_argument(e, argument[3], &mask) &&
            (mask.i & 0xffff) == 0xffff) {
            if (predicate.i == 6)
                return 9;
            if (predicate.i == 0)
                return 10;
            if (predicate.i == 1)
                return 11;
            /* not equal, not greater, not less: the compare's complement */
            if (predicate.i == 4)
                return 13;
            if (predicate.i == 2)
                return 14;
            if (predicate.i == 5)
                return 15;
        }
        return 0;
    }
    if (!x86_feature_has(cc::x86_features_get(c, fn), X86_FEATURE_AVX2))
        return 0;
    if (!strcmp(name, "ia32_movmskps256"))
        return 1;
    if (!strcmp(name, "ia32_permvarsi256"))
        return 2;
    if (!strcmp(name, "ia32_permvarsf256"))
        return 12;
    if (!strcmp(name, "ia32_extract128i256"))
        return 3;
    return 0;
}
