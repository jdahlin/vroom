/* intel.cpp: x86-64 assembler, Intel syntax (.intel_syntax noprefix): operands
 * (registers without %, immediates without $, "[base + index*scale + disp]"
 * memory with an optional "size ptr") parsed into the same XOp the AT&T parser
 * makes, then the operand order and the few differing mnemonics turned into
 * AT&T's, so both syntaxes share the instruction families and encodings. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

module as;

import :internal;
import :x64;

extern "C++" {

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
    struct Size {
        const char *word;
        int bytes;
    };
    static const auto sizes = std::to_array<Size>({
        {.word = "byte", .bytes = 1},
        {.word = "word", .bytes = 2},
        {.word = "dword", .bytes = 4},
        {.word = "qword", .bytes = 8},
        {.word = "xmmword", .bytes = 16},
        {.word = "ymmword", .bytes = 32},
        {.word = "zmmword", .bytes = 64},
        {.word = "tbyte", .bytes = 10},
        {.word = "fword", .bytes = 6},
        {.word = "xword", .bytes = 10},
        {.word = "mmword", .bytes = 8},
    });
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
    if (reg->cls == as::XrRip && !scale && o->base < 0 && o->index < 0) {
        o->base = 16;
        return 0;
    }
    if (reg->cls != as::XrGpr || (reg->size != 8 && reg->size != 4) ||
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

/* r16 to r31 and their parts, which only APX has: names of registers, not of
 * symbols */
static bool x64_intel_is_apx_register(const char *p, const char *e)
{
    if (e - p > 3 &&
        strchr("bwd", as::char_to_lower(static_cast<unsigned char>(e[-1]))))
        e--;
    if (e - p != 3 ||
        as::char_to_lower(static_cast<unsigned char>(*p)) != 'r' ||
        !as::char_is_digit(static_cast<unsigned char>(p[1])) ||
        !as::char_is_digit(static_cast<unsigned char>(p[2])))
        return false;
    int number = (p[1] - '0') * 10 + p[2] - '0';

    return number > 15 && number < 32;
}

/* whether a register is named in p..e; "rax" is a symbol */
static bool x64_intel_names_register(const char *p, const char *e)
{
    while (p < e) {
        const char *q = x64_intel_word_end(p, e);
        as::XOp reg = {};

        if (*p == '"') {
            q = p + 1;
            while (q < e && *q != '"')
                q++;
        } else if (q != p) {
            if (!as::x64_regname(p, static_cast<size_t>(q - p), &reg) ||
                x64_intel_is_apx_register(p, q))
                return true;
            p = q;
            continue;
        }
        p = q + 1;
    }
    return false;
}

/* what an address has beside its registers: terms with their signs, one sum */
struct X64Displacement {
    std::array<char, 256> text;
    size_t length;
};

/* an address, "disp[base][index*scale + disp]": what is in brackets and what is
 * beside them is one sum, its registers base and index, the rest an expression.
 * (A sum in parentheses that has a register is part of it.) */
static int x64_intel_sum(as::Context *a, const char *p, const char *e,
                         as::XOp *o, X64Displacement *rest)
{
    p = as::whitespace_skip(p, e);
    while (p < e) {
        char sign = '+';

        if (*p == '[' || *p == ']') {
            p = as::whitespace_skip(p + 1, e);
            continue;
        }
        if (*p == '+' || *p == '-') {
            sign = *p;
            p = as::whitespace_skip(p + 1, e);
        }
        const char *q = p;
        int depth = 0;

        while (q < e &&
               (depth || (*q != '+' && *q != '-' && *q != '[' && *q != ']'))) {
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
        as::XOp reg{};
        int scale = 0;

        if (x64_intel_register_term(p, end, &reg, &scale)) {
            if (sign == '-')
                return as::error_report(a, "cannot subtract a register");
            if (x64_intel_register_add(a, o, &reg, scale))
                return -1;
        } else if (x64_intel_names_register(p, end)) {
            /* the term is one pair of parentheses around a sum, or an error */
            const char *close = p;

            for (depth = 0; close < end; close++) {
                if (*close == '(')
                    depth++;
                if (*close == ')' && --depth == 0)
                    break;
            }
            if (*p != '(' || close + 1 != end || sign == '-')
                return as::error_report(a,
                                        "unexpected token in memory operand");
            if (x64_intel_sum(a, p + 1, close, o, rest))
                return -1;
        } else {
            auto n = static_cast<size_t>(end - p);

            if (rest->length + n + 1 > rest->text.size())
                return as::error_report(a, "address expression too long");
            rest->text[rest->length++] = sign;
            memcpy(rest->text.data() + rest->length, p, n);
            rest->length += n;
        }
        p = q;
    }
    return 0;
}

static int x64_intel_address(as::Context *a, const char *p, const char *e,
                             as::XOp *o)
{
    X64Displacement rest = {};

    o->kind = as::XkMem;
    o->scale = 1;
    if (x64_intel_sum(a, p, e, o, &rest))
        return -1;
    if (rest.length) {
        const char *x = rest.text.data(), *end = x + rest.length;

        if (as::x64_expr(a, &x, end, &o->v, &o->mod))
            return -1;
        if (as::whitespace_skip(x, end) != end)
            return as::error_report(a, "unexpected token in memory operand");
        o->hasv = 1;
    }
    return 0;
}

static int x64_intel_operand_body(as::Context *a, const char *p,
                                  const char *end, as::XOp *o,
                                  int *memory_size);

int x64_intel_operand(as::Context *a, const char **pp, const char *e,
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

    a->x64_intel_operand = true;
    int failed = x64_intel_operand_body(a, p, decorations, o, memory_size);
    a->x64_intel_operand = false;
    if (failed)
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

    /* (the two operands of a string instruction are of one width) */
    if (size && *memory_size && size != *memory_size)
        return as::x64_operands_refused(a);
    if (size)
        *memory_size = size;
    o->written = static_cast<uint8_t>(size);
    /* segment: */
    if (end - p > 3 && p[2] == ':') {
        as::XOp segment = {};

        if (!as::x64_regname(p, 2, &segment) && segment.cls == as::XrSeg) {
            o->seg = segment.reg;
            p = as::whitespace_skip(p + 3, end);
        }
    }
    if (memchr(p, '[', static_cast<size_t>(end - p))) {
        int depth = 0;

        for (const char *q = p; q < end; q++) {
            /* (an address is not empty) */
            if (*q == '[' && *as::whitespace_skip(q + 1, end) == ']')
                depth = -1;
            if (*q == '[')
                depth++;
            if (*q == ']')
                depth--;
            if (depth < 0 || depth > 1)
                break;
        }
        if (depth || end[-1] != ']')
            return as::error_report(a, "unexpected token in memory operand");
        return x64_intel_address(a, p, end, o);
    }
    as::XOp reg = {};

    if (!size && !o->seg && end - p > 2 && end[-1] == ')' &&
        x64_intel_word_is(p, 2, "st") &&
        *as::whitespace_skip(p + 2, end) == '(') {
        const char *q = as::x64_reg(a, p, end, &reg);

        if (!q)
            return -1;
        if (q != end)
            return as::x64_operands_refused(a);
        *o = reg;
        o->kind = as::XkReg;
        o->base = o->index = -1;
        return 0;
    }
    if (!size && !o->seg && p < end &&
        !as::x64_regname(p, static_cast<size_t>(end - p), &reg)) {
        *o = reg;
        o->kind = as::XkReg;
        o->base = o->index = -1;
        return 0;
    }
    const char *x = p;

    if (x64_intel_names_register(p, end))
        return as::x64_operands_refused(a);
    if (as::x64_expr(a, &x, end, &o->v, &o->mod))
        return -1;
    if (as::whitespace_skip(x, end) != end)
        return as::error_report(a, "unsupported Intel syntax operand");
    o->hasv = 1;
    o->kind = as::XkExpr;
    int64_t constant = 0;
    as::Value value = o->v;

    if (size || o->seg)
        o->kind = as::XkMem;
    else if (as::isconst(a, &value, &constant))
        o->kind = as::XkImm;
    return 0;
}

/* fsub and fdiv to a register other than %st, and their popping forms: AT&T's
 * names have the r where Intel's do not */
static void x64_intel_x87_reverse(char *mn, size_t capacity,
                                  common::VspanRange<const as::XOp> o)
{
    size_t n = strlen(mn);

    if (strncmp(mn, "fsub", 4) != 0 && strncmp(mn, "fdiv", 4) != 0)
        return;
    const bool reversed = mn[4] == 'r';
    const bool pops = !strcmp(mn + 4 + int{reversed}, "p");

    if (n != 4 + size_t{reversed} + size_t{pops} || n + 2 > capacity)
        return;
    if (!pops && (o.size() != 2 || o[1].cls != as::XrSt || !o[1].reg))
        return;
    if (reversed)
        memmove(mn + 4, mn + 5, n - 4);
    else
        memmove(mn + 5, mn + 4, n - 3), mn[4] = 'r';
}

char x64_intel_suffix(int bytes)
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

/* "jne qword ptr foo", "loop byte ptr foo": these have no memory
 * operand, so a symbol written as one is the target.  (jmp and call read it.) */
static void x64_intel_branch_target(std::string_view mn, int bytes, as::XOp *o)
{
    bool conditional = mn.starts_with('j') && mn != "jmp" && mn != "jrcxz" &&
                       mn != "jecxz" && mn != "jcxz";
    bool loop = mn.starts_with("loop") && bytes == 1;

    if (!conditional && !loop)
        return;
    if (o->kind == as::XkMem && o->hasv && o->v.add && o->base < 0 &&
        o->index < 0 && !o->seg)
        o->kind = as::XkExpr;
}

int x64_intel_convert(as::Context *a, char *mn, size_t capacity, as::XOp *o,
                      int nops, int memory_size)
{
    bool branch = *mn == 'j' || !strcmp(mn, "call") ||
                  !strncmp(mn, "loop", 4) || !strcmp(mn, "xbegin");

    if (nops == 1)
        x64_intel_branch_target(mn, memory_size, &o[0]);

    for (const auto &xop : common::vspan(o, nops)) {
        if (xop.kind == as::XkExpr && !branch)
            return as::error_report(a, "unsupported Intel syntax operand");
    }
    for (int i = 0; i < nops / 2; i++) {
        as::XOp swapped = o[i];

        o[i] = o[nops - 1 - i];
        o[nops - 1 - i] = swapped;
    }
    /* movzx/movsx/movsxd: AT&T names both sizes */
    if (!strcmp(mn, "movzx") || !strcmp(mn, "movsx") || !strcmp(mn, "movsxd")) {
        int from = memory_size;

        if (nops == 2 && o[0].kind == as::XkReg)
            from = o[0].size;
        char source = x64_intel_suffix(from);

        /* (movsx takes a byte or a word, movsxd a doubleword) */
        if ((mn[5] == 'd') != (from == 4))
            return as::x64_operands_refused(a);

        if (nops != 2 || !source || !x64_intel_suffix(as::opsize(&o[1])))
            return as::error_report(a, "invalid operand for instruction");
        snprintf(mn, capacity, "mov%c%c%c", mn[3], source,
                 x64_intel_suffix(as::opsize(&o[1])));
        return 0;
    }
    x64_intel_x87_reverse(mn, capacity, common::vspan(o, nops));
    if (as::x64_intel_memory_width(a, mn, capacity, common::vspan(o, nops),
                                   memory_size))
        return -1;
    /* movsd, stosd: AT&T's are movsl and stosl */
    size_t n = strlen(mn);
    bool vector = false;

    for (const auto &xop : common::vspan(o, nops))
        vector = vector || (xop.kind == as::XkReg && xop.cls != as::XrGpr);
    /* (movsd and cmpsd with a register are SSE's) */
    if (nops && !strcmp(mn, "movsd"))
        for (const auto &xop : common::vspan(o, nops))
            vector = vector || xop.kind == as::XkReg;
    if (!vector && n > 1 && mn[n - 1] == 'd' && as::x64_string_name(mn))
        mn[n - 1] = 'l';
    return 0;
}

} // namespace as

} // extern "C++"
