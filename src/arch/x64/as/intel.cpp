/* intel.cpp: x86-64 assembler, Intel syntax (.intel_syntax noprefix): operands
 * (registers without %, immediates without $, "[base + index*scale + disp]"
 * memory with an optional "size ptr") parsed into the same XOp the AT&T parser
 * makes, then the operand order and the few differing mnemonics turned into
 * AT&T's, so both syntaxes share the instruction families and encodings. */
#include "x64as.h"
#include "common/span.h"

namespace as
{

static bool x64_intel_word_is(const char *s, size_t n, const char *word)
{
    if (strlen(word) != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (static_cast<char>(
                as::char_to_lower(static_cast<unsigned char>(s[i]))) != word[i])
            return false;
    return true;
}

static const char *x64_intel_word_end(const char *p, const char *e)
{
    while (p < e && (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                     as::char_is_digit(static_cast<unsigned char>(*p))))
        p++;
    return p;
}

/* "dword ptr" and its kin at *pp: the bytes, *pp past them; 0 for none */
static int x64_intel_size_parse(const char **pp, const char *e)
{
    static const struct {
        const char *word;
        int bytes;
    } sizes[] = {
        {.word = "byte", .bytes = 1},     {.word = "word", .bytes = 2},
        {.word = "dword", .bytes = 4},    {.word = "qword", .bytes = 8},
        {.word = "xmmword", .bytes = 16}, {.word = "ymmword", .bytes = 32},
        {.word = "zmmword", .bytes = 64},
    };
    const char *p = *pp, *q = x64_intel_word_end(p, e);

    for (const auto &size : sizes) {
        if (!x64_intel_word_is(p, static_cast<size_t>(q - p), size.word))
            continue;
        const char *r = as::whitespace_skip(q, e);
        const char *t = x64_intel_word_end(r, e);

        if (!x64_intel_word_is(r, static_cast<size_t>(t - r), "ptr"))
            return 0;
        *pp = as::whitespace_skip(t, e);
        return size.bytes;
    }
    return 0;
}

/* a term of an address: a register, with its scale or 0; false: not one */
static bool x64_intel_register_term(const char *p, const char *e, as::XOp *reg,
                                    int *scale)
{
    const char *star =
        static_cast<const char *>(memchr(p, '*', static_cast<size_t>(e - p)));
    const char *left = p, *left_end = e, *right = nullptr;

    if (star) {
        left_end = star;
        right = as::whitespace_skip(star + 1, e);
    }
    while (left_end > left && (left_end[-1] == ' ' || left_end[-1] == '\t'))
        left_end--;
    *scale = 0;
    *reg = as::XOp{};
    if (!as::x64_regname(left, static_cast<size_t>(left_end - left), reg)) {
        if (right) {
            if (e - right != 1 ||
                !as::char_is_digit(static_cast<unsigned char>(*right)))
                return false;
            *scale = *right - '0';
        }
        return true;
    }
    /* scale*register */
    if (!right || left_end - left != 1 ||
        !as::char_is_digit(static_cast<unsigned char>(*left)))
        return false;
    if (as::x64_regname(right, static_cast<size_t>(e - right), reg))
        return false;
    *scale = *left - '0';
    return true;
}

static int x64_intel_register_add(as::Context *a, as::XOp *o,
                                  const as::XOp *reg, int scale)
{
    if (reg->cls == as::XR_RIP && !scale && o->base < 0 && o->index < 0) {
        o->base = 16;
        return 0;
    }
    if (reg->cls != as::XR_GPR || (reg->size != 8 && reg->size != 4) ||
        ((o->base >= 0 || o->index >= 0) && (reg->size == 4) != o->addr32))
        return as::error_report(a, "invalid register in address");
    o->addr32 = reg->size == 4;
    if (!scale && o->base < 0) {
        o->base = static_cast<int8_t>(reg->reg);
        return 0;
    }
    if (!scale)
        scale = 1;
    if (o->index >= 0 || o->base == 16 || reg->reg == 4 ||
        (scale != 1 && scale != 2 && scale != 4 && scale != 8))
        return as::error_report(a, "invalid index register");
    o->index = static_cast<int8_t>(reg->reg);
    o->scale = static_cast<uint8_t>(scale);
    return 0;
}

/* the inside of [ ]: registers into base and index, the rest one expression */
static int x64_intel_address(as::Context *a, const char *p, const char *e,
                             as::XOp *o)
{
    char expression[256];
    size_t length = 0;

    o->kind = as::XK_MEM;
    o->scale = 1;
    p = as::whitespace_skip(p, e);
    while (p < e) {
        char sign = '+';

        if (*p == '+' || *p == '-') {
            sign = *p;
            p = as::whitespace_skip(p + 1, e);
        }
        const char *q = p;
        int depth = 0;

        while (q < e && (depth || (*q != '+' && *q != '-'))) {
            if (*q == '(')
                depth++;
            if (*q == ')')
                depth--;
            q++;
        }
        const char *end = q;

        while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
            end--;
        if (end == p)
            return as::error_report(a, "unexpected token in memory operand");
        as::XOp reg;
        int scale;

        if (x64_intel_register_term(p, end, &reg, &scale)) {
            if (sign == '-')
                return as::error_report(a, "cannot subtract a register");
            if (x64_intel_register_add(a, o, &reg, scale))
                return -1;
        } else {
            auto n = static_cast<size_t>(end - p);

            if (length + n + 1 > sizeof expression)
                return as::error_report(a, "address expression too long");
            expression[length++] = sign;
            memcpy(expression + length, p, n);
            length += n;
        }
        p = q;
    }
    if (length) {
        const char *x = expression;

        if (as::expression_value_parse(a, &x, expression + length, &o->v))
            return -1;
        o->hasv = 1;
    }
    return 0;
}

static int x64_intel_operand_body(as::Context *a, const char *p,
                                  const char *end, as::XOp *o,
                                  int *memory_size);

VPRIV int x64_intel_operand(as::Context *a, const char **pp, const char *e,
                            as::XOp *o, int *memory_size)
{
    const char *p = as::whitespace_skip(*pp, e), *end = p;
    int depth = 0;

    while (end < e && (depth || *end != ',')) {
        if (*end == '[' || *end == '(')
            depth++;
        if (*end == ']' || *end == ')')
            depth--;
        end++;
    }
    *pp = end;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
        end--;
    /* zmm1{k1}{z}: read once the operand is */
    const char *decorations = as::x64_decorations_start(p, end);

    if (x64_intel_operand_body(a, p, decorations, o, memory_size))
        return -1;
    return as::x64_decorations(a, decorations, end, o);
}

/* one operand without its decorations, p..end */
static int x64_intel_operand_body(as::Context *a, const char *p,
                                  const char *end, as::XOp *o, int *memory_size)
{
    memset(o, 0, sizeof *o);
    o->base = o->index = -1;
    int size = x64_intel_size_parse(&p, end);

    if (size)
        *memory_size = size;
    /* segment: */
    if (end - p > 3 && p[2] == ':') {
        as::XOp segment = {};

        if (!as::x64_regname(p, 2, &segment) && segment.cls == as::XR_SEG) {
            o->seg = segment.reg;
            p = as::whitespace_skip(p + 3, end);
        }
    }
    if (p < end && *p == '[') {
        if (end[-1] != ']')
            return as::error_report(a, "unexpected token in memory operand");
        return x64_intel_address(a, p + 1, end - 1, o);
    }
    as::XOp reg = {};

    if (!size && !o->seg && p < end &&
        !as::x64_regname(p, static_cast<size_t>(end - p), &reg)) {
        *o = reg;
        o->kind = as::XK_REG;
        o->base = o->index = -1;
        return 0;
    }
    const char *x = p;

    if (as::expression_value_parse(a, &x, end, &o->v))
        return -1;
    if (as::whitespace_skip(x, end) != end)
        return as::error_report(a, "unsupported Intel syntax operand");
    o->hasv = 1;
    o->kind = as::XK_EXPR;
    int64_t constant;
    as::Value value = o->v;

    if (size || o->seg)
        o->kind = as::XK_MEM;
    else if (as::isconst(a, &value, &constant))
        o->kind = as::XK_IMM;
    return 0;
}

static char x64_intel_suffix(int bytes)
{
    switch (bytes) {
    case 1:
        return 'b';
    case 2:
        return 'w';
    case 4:
        return 'l';
    case 8:
        return 'q';
    default:
        return 0;
    }
}

VPRIV int x64_intel_convert(as::Context *a, char *mn, size_t capacity,
                            as::XOp *o, int nops, int memory_size)
{
    bool branch = *mn == 'j' || !strcmp(mn, "call") || !strncmp(mn, "loop", 4);
    bool general_register = false;

    for (const auto &xop : common::vspan(o, nops)) {
        if (xop.kind == as::XK_EXPR && !branch)
            return as::error_report(a, "unsupported Intel syntax operand");
        if (xop.kind == as::XK_REG)
            general_register = true;
    }
    for (int i = 0; i < nops / 2; i++) {
        as::XOp swapped = o[i];

        o[i] = o[nops - 1 - i];
        o[nops - 1 - i] = swapped;
    }
    /* movzx/movsx/movsxd: AT&T names both sizes */
    if (!strcmp(mn, "movzx") || !strcmp(mn, "movsx") || !strcmp(mn, "movsxd")) {
        int from = memory_size;

        if (nops == 2 && o[0].kind == as::XK_REG)
            from = o[0].size;
        char source = x64_intel_suffix(from);

        if (nops != 2 || !source || !x64_intel_suffix(as::opsize(&o[1])))
            return as::error_report(a, "invalid operand for instruction");
        snprintf(mn, capacity, "mov%c%c%c", mn[3], source,
                 x64_intel_suffix(as::opsize(&o[1])));
        return 0;
    }
    /* nothing but "size ptr" says how wide: the suffix does */
    if (memory_size && !general_register) {
        size_t n = strlen(mn);
        char suffix = x64_intel_suffix(memory_size);

        if (branch)
            return 0;
        if (!suffix || n + 2 > capacity)
            return as::error_report(a, "unsupported Intel syntax operand");
        mn[n] = suffix;
        mn[n + 1] = 0;
    }
    return 0;
}

} // namespace as
