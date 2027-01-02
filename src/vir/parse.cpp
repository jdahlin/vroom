/*
 * The text form, parsing (SPEC-vir.md 11.3-11.5).  Safe on arbitrary bytes:
 * every error is reported as file:line:col by the caller and never crashes.
 *
 * The whole text is lexed first.  A function is read into parser-local
 * records (instructions in text order, operands as `pop`s); at its closing
 * brace the names are resolved, the constants created with the type their
 * position requires (11.5), and the function assembled in the constants-
 * first layout of 2.3.  Nothing is repaired: what the text says is what the
 * verifier sees (a block without a terminator is S3, not a syntax error).
 */
#include <bit>
#include <array>
#include <errno.h>
#include <setjmp.h>

#include "common/format.h"
#include "common/hash-table.h"
#include "common/attributes.h"
#include "vir-internal.h"
#include "common/span.h"
#include "common/vector.h"
#include "common/fail.h"
#include "vir/byte-shuffle.h"

namespace vir
{

/* ---------------- name maps ---------------- */

struct ParseNameEntry {
    const char *string;
    uint32_t name_length;
    uint32_t state;        /* 0 not defined, 1 defined */
    uint32_t id;           /* what it names */
    uint32_t line, column; /* first mention */
};
struct ParseNames {
    common::ClearableHashIndex index; /* of entries, by name */
    common::vector<vir::ParseNameEntry> entries;
};

/* the entry for a name; *isnew when it was created (id and st 0) */
static uint32_t parse_name_get(vir::ParseNames *m, const char *s, uint32_t n,
                               bool *isnew)
{
    auto [at, added] = m->index.try_emplace(
        common::hash_bytes(s, n), m->entries.size(), [&](uint32_t i) {
            const vir::ParseNameEntry *e = &m->entries[i];
            return e->name_length == n && !memcmp(e->string, s, n);
        });
    *isnew = added;
    if (added) {
        vir::ParseNameEntry e = {.string = s,
                                 .name_length = n,
                                 .state = 0,
                                 .id = 0,
                                 .line = 0,
                                 .column = 0};
        m->entries.push_back(e);
    }
    return at;
}

static void parse_names_reset(vir::ParseNames *m)
{
    m->entries.clear();
    m->index.clear();
}

static void parse_names_free(vir::ParseNames *m)
{
    m->index.release();
    m->entries.release();
}

/* ---------------- tokens ---------------- */

static constexpr int VirParseTokenEof = 0, VirParseTokenNl = 1,
                     VirParseTokenId = 2, VirParseTokenInt = 3,
                     VirParseTokenFlt = 4, VirParseTokenStr = 5,
                     VirParseTokenSym = 6, VirParseTokenSlot = 7,
                     VirParseTokenAsm = 8, VirParseTokenSig = 9,
                     VirParseTokenPunct = 10, VirParseTokenArrow = 11,
                     VirParseTokenDots = 12, VirParseTokenDotdot = 13;

struct ParseToken {
    uint8_t kind, character;
    uint32_t line, column, len;
    const char *string;
    uint64_t value; /* INT: the value; STR: offset in the string buffer */
};

/* a pop: an operand as written; resolved when the function is complete */
static constexpr int VirParseOperandKindName = 0, VirParseOperandKindInt = 1,
                     VirParseOperandKindFlt = 2, VirParseOperandKindBits = 3,
                     VirParseOperandKindSym = 4, VirParseOperandKindSlot = 5,
                     VirParseOperandKindLabel = 6;
struct ParseOperandRecord {
    uint8_t kind, is_negative;
    vir::Type type; /* the `:type` suffix, Type::Void none */
    uint32_t line, column;
    uint32_t id; /* name entry, unit symbol, slot, block name entry */
    uint64_t
        value; /* integer (two's complement), float bits (as a double or the bits) */
    int64_t addend; /* addend of a symbol or slot */
};

static constexpr int VirParseFixupVal = 0, VirParseFixupBlk = 1;
static constexpr int VirParseListModePos = 0, VirParseListModeList = 1,
                     VirParseListModeBr =
                         2; /* how the wanted type of a value is known */
struct ParseFixup {
    uint8_t kind, mode,
        field;          /* fld: 0..2 an instruction field, 3 an extra word */
    uint32_t kind_code; /* the instruction (index into B) */
    uint32_t position;  /* the extra word */
    uint32_t
        operand; /* VIR_PARSE_FIXUP_VAL: the pop; VIR_PARSE_FIXUP_BLK: the block name entry */
    uint32_t
        auxiliary; /* VIR_PARSE_LIST_MODE_BR: the target's name entry (the argument index is `at - the list start` via cnt) */
    uint32_t index; /* VIR_PARSE_LIST_MODE_BR: the argument index */
    uint32_t line, col;
};

struct ParseSwitchCase {
    uint64_t low, high;
    uint32_t block, line, column;
};
struct ParsePosition {
    uint32_t line, column, count, column_start, column_end;
}; /* per instruction; cnt: br args, switch cases [c0, c1) */
struct ParseBlock {
    uint32_t first, insn_count, parameter_count, flags, name;
};
struct ParseConstantDefinition {
    vir::Insn insn;
    uint32_t operand, name;
}; /* a constant written as an instruction line */

struct ParseDebugValue { /* `dbg N = operand|none` (D5a) */
    uint32_t before;     /* the next instruction parsed */
    uint32_t variable;
    uint32_t operand; /* ~0: none */
    uint32_t value;   /* resolved in parse_function_finish */
    bool memory;      /* `mem $N`: the variable is that slot's memory */
};

struct ParseState {
    const char *source{};
    vir::Unit *unit{};
    vir::ParseError *error_record{};
    jmp_buf join_block{};
    common::vector<vir::ParseToken> tokens;
    common::vector<char> string_buffer; /* decoded strings */
    uint32_t position{};                /* the token index */
    /* unit level */
    vir::ParseNames signature_name, asm_name;
    /* per function */
    vir::Function function{};
    bool in_function{};
    vir::ParseNames values, block_records, slot_names;
    common::vector<vir::Insn> blocks;
    common::vector<vir::ParsePosition> block_parameter_count;
    common::vector<vir::ParseBlock> parsed_block;
    common::vector<vir::ParseOperandRecord> operands;
    common::vector<vir::ParseFixup> fixups;
    common::vector<vir::ParseSwitchCase> switch_cases;
    common::vector<vir::ParseConstantDefinition> constant_definitions;
    common::vector<vir::ParseDebugValue> debug_values;
    common::vector<uint32_t>
        signature_offset; /* per unit signature: its offset in the function's extra, or ~0 */
    common::vector<uint32_t> scratch;
    uint32_t function_symbol{};
    uint32_t function_signature_offset{};
};

VNORETURN static void parse_error_at(vir::ParseState *p, uint32_t line,
                                     uint32_t col, const char *fmt, ...)
    VFORMAT(4, 5);
static void parse_error_at(vir::ParseState *p, uint32_t line, uint32_t col,
                           const char *fmt, ...)
{
    va_list ap;

    p->error_record->line = line;
    p->error_record->col = col;
    va_start(ap, fmt);
    vsnprintf(p->error_record->message, sizeof(p->error_record->message), fmt,
              ap);
    va_end(ap);
    longjmp(p->join_block, 1);
}

#define VIR_PARSE_ERROR(p, t, ...)                                             \
    vir::parse_error_at((p), (t)->line, (t)->column, __VA_ARGS__)

/* ---------------- lexer ---------------- */

static inline bool parse_character_is_identifier_start(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static inline bool parse_character_is_identifier(int c)
{
    return vir::parse_character_is_identifier_start(c) ||
           (c >= '0' && c <= '9') || c == '.';
}
static inline bool parse_character_is_symbol(int c)
{
    return vir::parse_character_is_identifier(c) || c == '$';
}
static void parse_string_append(vir::ParseState *p, int c)
{
    p->string_buffer.push_back(static_cast<char>(c));
}

static void parse_tokens_lex(vir::ParseState *p, const char *src, size_t n)
{
    const char *c = src, *end = src + n, *ls = src;
    uint32_t line = 1;
    bool nl = true;

    while (c < end) {
        vir::ParseToken t = {.kind = 0};

        if (*c == ' ' || *c == '\t' || *c == '\r') {
            c++;
            continue;
        }
        if (*c == ';') {
            while (c < end && *c != '\n')
                c++;
            continue;
        }
        t.line = line;
        t.column = static_cast<uint32_t>(c - ls) + 1;
        t.string = c;
        if (*c == '\n') {
            c++;
            line++;
            ls = c;
            if (!nl) {
                t.kind = vir::VirParseTokenNl;
                t.len = 1;
                p->tokens.push_back(t);
                nl = true;
            }
            continue;
        }
        nl = false;
        if (vir::parse_character_is_identifier_start(*c)) {
            while (c < end && vir::parse_character_is_identifier(*c))
                c++;
            t.kind = vir::VirParseTokenId;
        } else if (*c >= '0' && *c <= '9') {
            uint64_t v = 0;
            bool ovf = false, flt = false;

            if (*c == '0' && c + 1 < end && (c[1] == 'x' || c[1] == 'X') &&
                c + 2 < end && common::hex_digit_value(c[2]) >= 0) {
                const char *q = c + 2;

                while (q < end && common::hex_digit_value(*q) >= 0)
                    q++;
                if (q < end && *q == '.' &&
                    q + 1 <
                        end) { /* a hexadecimal float needs its p exponent */
                    const char *r = q + 1;

                    while (r < end && common::hex_digit_value(*r) >= 0)
                        r++;
                    if (r < end && (*r == 'p' || *r == 'P'))
                        flt = true, q = r;
                }
                if (!flt && q < end && (*q == 'p' || *q == 'P'))
                    flt = true;
                if (flt) { /* p, an optional sign, digits */
                    q++;
                    if (q < end && (*q == '+' || *q == '-'))
                        q++;
                    if (q >= end || *q < '0' || *q > '9') {
                        p->error_record->line = t.line,
                        p->error_record->col = t.column;
                        snprintf(p->error_record->message,
                                 sizeof(p->error_record->message),
                                 "malformed hexadecimal float");
                        longjmp(p->join_block, 1);
                    }
                    while (q < end && *q >= '0' && *q <= '9')
                        q++;
                    c = q;
                    t.kind = vir::VirParseTokenFlt;
                } else {
                    for (c += 2; c < end && common::hex_digit_value(*c) >= 0;
                         c++) {
                        if (v >> 60)
                            ovf = true;
                        v = v << 4 |
                            static_cast<uint64_t>(common::hex_digit_value(*c));
                    }
                    t.kind = vir::VirParseTokenInt;
                }
            } else {
                for (; c < end && *c >= '0' && *c <= '9'; c++) {
                    auto d = static_cast<unsigned>(*c - '0');

                    if (v > (UINT64_MAX - d) / 10)
                        ovf = true;
                    v = v * 10 + d;
                }
                t.kind = vir::VirParseTokenInt;
            }
            if (ovf ||
                (c < end && (vir::parse_character_is_identifier_start(*c) ||
                             (*c >= '0' && *c <= '9')))) {
                p->error_record->line = t.line, p->error_record->col = t.column;
                snprintf(
                    p->error_record->message, sizeof(p->error_record->message),
                    ovf ? "integer constant too large" : "malformed number");
                longjmp(p->join_block, 1);
            }
            t.value = v;
        } else if (*c == '"') {
            t.kind = vir::VirParseTokenStr;
            t.value = p->string_buffer.size();
            c++;
            for (;;) {
                int ch = 0;

                if (c >= end || *c == '\n') {
                    p->error_record->line = t.line,
                    p->error_record->col = t.column;
                    snprintf(p->error_record->message,
                             sizeof(p->error_record->message),
                             "unterminated string");
                    longjmp(p->join_block, 1);
                }
                if (*c == '"') {
                    c++;
                    break;
                }
                if (*c != '\\') {
                    vir::parse_string_append(p,
                                             static_cast<unsigned char>(*c++));
                    continue;
                }
                c++;
                if (c >= end)
                    continue;
                ch = *c++;
                switch (ch) {
                case 'n':
                    vir::parse_string_append(p, '\n');
                    break;
                case 't':
                    vir::parse_string_append(p, '\t');
                    break;
                case 'r':
                    vir::parse_string_append(p, '\r');
                    break;
                case 'a':
                    vir::parse_string_append(p, 7);
                    break;
                case 'b':
                    vir::parse_string_append(p, 8);
                    break;
                case 'f':
                    vir::parse_string_append(p, 12);
                    break;
                case 'v':
                    vir::parse_string_append(p, 11);
                    break;
                case '\\':
                case '"':
                case '\'':
                case '?':
                    vir::parse_string_append(p, ch);
                    break;
                case 'x': {
                    int v = 0, nd = 0;

                    while (c < end && common::hex_digit_value(*c) >= 0) {
                        v = (v << 4 | common::hex_digit_value(*c)) & 255;
                        c++;
                        nd++;
                    }
                    if (!nd) {
                        p->error_record->line = line,
                        p->error_record->col =
                            static_cast<uint32_t>(c - ls) + 1;
                        snprintf(p->error_record->message,
                                 sizeof(p->error_record->message),
                                 "\\x without digits");
                        longjmp(p->join_block, 1);
                    }
                    vir::parse_string_append(p, v);
                    break;
                }
                default:
                    if (ch >= '0' && ch <= '7') {
                        int v = ch - '0';

                        for (int i = 0;
                             i < 2 && c < end && *c >= '0' && *c <= '7'; i++)
                            v = v * 8 + (*c++ - '0');
                        vir::parse_string_append(p, v & 255);
                    } else {
                        p->error_record->line = line,
                        p->error_record->col = static_cast<uint32_t>(c - ls);
                        snprintf(p->error_record->message,
                                 sizeof(p->error_record->message),
                                 "unknown escape sequence");
                        longjmp(p->join_block, 1);
                    }
                }
            }
            t.len = static_cast<uint32_t>(p->string_buffer.size() - t.value);
            p->tokens.push_back(t);
            continue;
        } else if (*c == '@' || *c == '$' || *c == '!' || *c == '%') {
            if (*c == '@') {
                t.kind = vir::VirParseTokenSym;
            } else if (*c == '$') {
                t.kind = vir::VirParseTokenSlot;
            } else if (*c == '!') {
                t.kind = vir::VirParseTokenAsm;
            } else {
                t.kind = vir::VirParseTokenSig;
            }
            c++;
            t.string = c;
            while (c < end && (t.kind == vir::VirParseTokenSym
                                   ? vir::parse_character_is_symbol(*c)
                                   : vir::parse_character_is_identifier(*c)))
                c++;
            if (c == t.string) {
                p->error_record->line = t.line, p->error_record->col = t.column;
                snprintf(p->error_record->message,
                         sizeof(p->error_record->message),
                         "a name is expected after `%c`", t.string[-1]);
                longjmp(p->join_block, 1);
            }
            t.len = static_cast<uint32_t>(c - t.string);
            p->tokens.push_back(t);
            continue;
        } else if (c + 2 < end + 0 && c[0] == '.' && c[1] == '.' &&
                   c[2] == '.') {
            t.kind = vir::VirParseTokenDots;
            c += 3;
        } else if (c + 1 < end && c[0] == '.' && c[1] == '.') {
            t.kind = vir::VirParseTokenDotdot;
            c += 2;
        } else if (c + 1 < end && c[0] == '-' && c[1] == '>') {
            t.kind = vir::VirParseTokenArrow;
            c += 2;
        } else if (strchr(",:=(){}[]&+-.", *c) && *c) {
            t.kind = vir::VirParseTokenPunct;
            t.character = static_cast<uint8_t>(*c++);
        } else {
            p->error_record->line = t.line;
            p->error_record->col = t.column;
            snprintf(p->error_record->message, sizeof(p->error_record->message),
                     "unexpected character 0x%02x",
                     static_cast<unsigned char>(*c));
            longjmp(p->join_block, 1);
        }
        t.len = static_cast<uint32_t>(c - t.string);
        p->tokens.push_back(t);
    }
    {
        vir::ParseToken t = {.kind = 0};

        if (!nl) {
            t.kind = vir::VirParseTokenNl;
            t.line = line;
            t.column = static_cast<uint32_t>(c - ls) + 1;
            p->tokens.push_back(t);
        }
        t.kind = vir::VirParseTokenEof;
        t.line = line;
        t.column = static_cast<uint32_t>(c - ls) + 1;
        p->tokens.push_back(t);
    }
}

/* ---------------- token helpers ---------------- */

static vir::ParseToken *parse_token_current(vir::ParseState *p)
{
    return &p->tokens[p->position];
}
static vir::ParseToken *parse_token_peek(vir::ParseState *p, uint32_t k)
{
    uint32_t selected = 0;
    if (p->position + k < p->tokens.size()) {
        selected = p->position + k;
    } else {
        selected = p->tokens.size() - 1;
    }
    return &p->tokens[selected];
}
static vir::ParseToken *parse_token_next(vir::ParseState *p)
{
    vir::ParseToken *t = vir::parse_token_current(p);

    if (t->kind != vir::VirParseTokenEof)
        p->position++;
    return t;
}
static bool parse_token_is_punctuation(const vir::ParseToken *t, char ch)
{
    return t->kind == vir::VirParseTokenPunct && t->character == ch;
}
static bool parse_token_is_identifier(const vir::ParseToken *t, const char *s)
{
    return t->kind == vir::VirParseTokenId && strlen(s) == t->len &&
           !memcmp(t->string, s, t->len);
}
static bool parse_punctuation_accept(vir::ParseState *p, char ch)
{
    if (vir::parse_token_is_punctuation(vir::parse_token_current(p), ch)) {
        p->position++;
        return true;
    }
    return false;
}
static void parse_punctuation_expect(vir::ParseState *p, char ch)
{
    if (!vir::parse_punctuation_accept(p, ch))
        VIR_PARSE_ERROR(p, vir::parse_token_current(p), "expected `%c`", ch);
}
static vir::ParseToken *parse_token_kind_expect(vir::ParseState *p, int k,
                                                const char *what)
{
    if (vir::parse_token_current(p)->kind != k)
        VIR_PARSE_ERROR(p, vir::parse_token_current(p), "expected %s", what);
    return vir::parse_token_next(p);
}
static void parse_keyword_expect(vir::ParseState *p, const char *kw)
{
    if (!vir::parse_token_is_identifier(vir::parse_token_current(p), kw))
        VIR_PARSE_ERROR(p, vir::parse_token_current(p), "expected `%s`", kw);
    p->position++;
}
static void parse_newline_expect(vir::ParseState *p)
{
    if (vir::parse_token_current(p)->kind != vir::VirParseTokenNl &&
        vir::parse_token_current(p)->kind != vir::VirParseTokenEof)
        VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                        "unexpected text at the end of the line");
    if (vir::parse_token_current(p)->kind == vir::VirParseTokenNl)
        p->position++;
}

static uint64_t parse_integer_expect(vir::ParseState *p, bool allow_neg,
                                     bool *neg)
{
    bool ng = false;
    vir::ParseToken *t = nullptr;

    if (allow_neg && vir::parse_punctuation_accept(p, '-'))
        ng = true;
    t = vir::parse_token_kind_expect(p, vir::VirParseTokenInt, "an integer");
    if (neg)
        *neg = ng;
    if (ng && t->value > static_cast<uint64_t>(INT64_MAX) + 1)
        VIR_PARSE_ERROR(p, t, "integer constant too large");
    if (ng) {
        return -t->value;
    }
    return t->value;
}

static uint32_t parse_unsigned_expect(vir::ParseState *p, const char *what,
                                      uint32_t max)
{
    vir::ParseToken *t = vir::parse_token_current(p);
    uint64_t v = vir::parse_integer_expect(p, false, nullptr);

    if (v > max)
        VIR_PARSE_ERROR(p, t, "%s out of range", what);
    return static_cast<uint32_t>(v);
}

/* the type token t names, Type::Void none */
static vir::Type parse_token_type(const vir::ParseToken *t)
{
    for (uint32_t i = 1; i < vir::type_count; i++)
        if (t->kind == vir::VirParseTokenId &&
            strlen(vir::type_names[i]) == t->len &&
            !memcmp(vir::type_names[i], t->string, t->len))
            return static_cast<vir::Type>(i);
    return vir::Type::Void;
}

static vir::Type parse_type_expect(vir::ParseState *p)
{
    vir::ParseToken *t = vir::parse_token_current(p);
    vir::Type ty = vir::parse_token_type(t);

    if (ty == vir::Type::Void)
        VIR_PARSE_ERROR(p, t,
                        "expected a type (i32, i64, f32, f64, ptr, multi)");
    p->position++;
    return ty;
}

static const char *parse_token_string(vir::ParseState *p,
                                      const vir::ParseToken *t, size_t *n)
{
    *n = t->len;
    const char *selected = nullptr;
    if (!p->string_buffer.empty()) {
        selected = p->string_buffer.data() + t->value;
    } else {
        selected = "";
    }
    return vir::unit_string_copy(p->unit, selected, t->len);
}

static uint32_t parse_alignment_log2(vir::ParseState *p,
                                     const vir::ParseToken *t, uint64_t a,
                                     uint32_t maxlog)
{
    uint32_t l = 0;

    if (!std::has_single_bit(a))
        VIR_PARSE_ERROR(p, t, "an alignment must be a power of two");
    while ((static_cast<uint64_t>(1) << l) < a)
        l++;
    if (l > maxlog)
        VIR_PARSE_ERROR(p, t, "alignment too large");
    return l;
}

/* ---------------- signatures, groups ---------------- */

static uint32_t parse_group(vir::ParseState *p, uint32_t *w1)
{
    vir::ParseToken *t = vir::parse_token_current(p);

    *w1 = 0;
    if (vir::parse_token_is_identifier(t, "none")) {
        p->position++;
        return vir::group_word0(vir::VirGroupNone, 0, 0, 0, 0, 0, 0);
    }
    if (vir::parse_token_is_identifier(t, "sret")) {
        p->position++;
        if (!vir::parse_punctuation_accept(p, ':'))
            return vir::group_word0(vir::VirGroupSret, 0, 0, 0, 0, 0, 0);
        vir::parse_keyword_expect(p, "scalable");
        *w1 = vir::group_word1(
            static_cast<uint32_t>(vir::parse_integer_expect(p, false, nullptr)),
            0);
        return vir::group_word0(vir::VirGroupSret, 0, 0, 0, 0, 0,
                                vir::GROUP_SCALABLE);
    }
    if (vir::parse_token_is_identifier(t, "empty")) {
        p->position++;
        return vir::group_word0(vir::VirGroupReg, 0, 0, 0, 0, 0, 0);
    }
    if (vir::parse_token_is_identifier(t, "mem")) {
        uint64_t sz = 0, al = 0;
        vir::ParseToken *at = nullptr;

        p->position++;
        at = vir::parse_token_current(p);
        sz = vir::parse_integer_expect(p, false, nullptr);
        if (sz >= (static_cast<uint64_t>(1) << 28))
            VIR_PARSE_ERROR(p, at, "a memory group's size must be below 2^28");
        vir::parse_keyword_expect(p, "align");
        at = vir::parse_token_current(p);
        al = vir::parse_integer_expect(p, false, nullptr);
        *w1 = vir::group_word1(static_cast<uint32_t>(sz),
                               vir::parse_alignment_log2(p, at, al, 15));
        uint32_t flags = 0;
        if (vir::parse_token_is_identifier(vir::parse_token_current(p),
                                           "scalable")) {
            p->position++;
            flags = vir::GROUP_SCALABLE;
        }
        return vir::group_word0(vir::VirGroupMem, 0, 0, 0, 0, 0, flags);
    }
    {
        std::array<uint32_t, 8> cl = {0, 0, 0, 0, 0, 0, 0, 0};
        uint32_t n = 0, flags = 0;

        if (vir::parse_token_is_identifier(t, "pad")) {
            p->position++;
            if (!vir::parse_punctuation_accept(p, ':'))
                VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                "expected ':' after pad");
            flags = vir::GROUP_SECOND_WORD;
        } else if (vir::parse_token_is_identifier(t, "simd")) {
            p->position++;
            if (!vir::parse_punctuation_accept(p, ':'))
                VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                "expected ':' after simd");
            flags = vir::GROUP_SIMD;
        }
        for (;;) {
            vir::ParseToken *pt = vir::parse_token_current(p);
            uint32_t c = 0;
            if (vir::parse_token_is_identifier(pt, "int")) {
                c = vir::VirClassInt;
            } else if (vir::parse_token_is_identifier(pt, "f32")) {
                c = vir::VirClassF32;
            } else if (vir::parse_token_is_identifier(pt, "v128")) {
                c = vir::VirClassV128;
            } else if (vir::parse_token_is_identifier(pt, "v256")) {
                c = vir::VirClassV256;
            } else if (vir::parse_token_is_identifier(pt, "v512")) {
                c = vir::VirClassV512;
            } else if (vir::parse_token_is_identifier(pt, "f64")) {
                c = vir::VirClassF64;
            } else if (vir::parse_token_is_identifier(pt, "externref")) {
                c = vir::VirClassExternref;
            } else {
                c = 0;
            }

            if (!c)
                VIR_PARSE_ERROR(p, pt,
                                "expected a group (none, empty, pad, int, f32, "
                                "f64, mem, sret)");
            if (n == 8)
                VIR_PARSE_ERROR(p, pt, "at most 8 pieces in a group");
            if (n > 3 && c != cl[3])
                VIR_PARSE_ERROR(p, pt,
                                "pieces 4 to 7 have the class of piece 3");
            cl[n++] = c;
            p->position++;
            if (!vir::parse_punctuation_accept(p, ':'))
                break;
            if (flags)
                VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                "one piece after pad");
        }
        t = vir::parse_token_current(p);
        if (n == 1 && !flags && cl[0] == vir::VirClassInt &&
            t->kind == vir::VirParseTokenInt)
            *w1 = vir::parse_unsigned_expect(p, "the bytes of the group", 4);
        return vir::group_word0(vir::VirGroupReg, n, cl[0], cl[1], cl[2], cl[3],
                                flags);
    }
}

static void parse_signature_declaration(vir::ParseState *p)
{
    vir::ParseToken *nt = nullptr;
    bool isnew = false;
    uint32_t e = 0, ng = 0, var = 0, w1 = 0, res0 = 0, res1 = 0;
    common::vector<uint32_t> w;

    vir::parse_token_next(p);
    nt = vir::parse_token_kind_expect(p, vir::VirParseTokenSig,
                                      "a signature name (%name)");
    e = vir::parse_name_get(&p->signature_name, nt->string, nt->len, &isnew);
    if (!isnew)
        VIR_PARSE_ERROR(p, nt, "signature %%%.*s declared twice", (int)nt->len,
                        nt->string);
    vir::parse_punctuation_expect(p, '=');
    vir::parse_punctuation_expect(p, '(');
    if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ')')) {
        for (;;) {
            uint32_t w0 = 0;

            if (vir::parse_token_current(p)->kind == vir::VirParseTokenDots) {
                p->position++;
                var = 1;
                break;
            }
            w0 = vir::parse_group(p, &w1);
            if (ng == 0xffff)
                VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                "too many groups");
            w.push_back(w0);
            w.push_back(w1);
            ng++;
            if (!vir::parse_punctuation_accept(p, ','))
                break;
        }
    }
    vir::parse_punctuation_expect(p, ')');
    vir::parse_token_kind_expect(p, vir::VirParseTokenArrow, "`->`");
    res0 = vir::parse_group(p, &res1);
    vir::parse_newline_expect(p);
    {
        auto *all = static_cast<uint32_t *>(
            malloc(static_cast<size_t>(3 + w.size()) * 4));

        if (!all)
            common::out_of_memory();
        all[0] = vir::signature_header(ng, var);
        all[1] = res0;
        all[2] = res1;
        if (!w.empty())
            memcpy(&all[3], w.data(), static_cast<size_t>(w.size()) * 4);
        p->signature_name.entries[e].state = 1;
        p->signature_name.entries[e].id =
            vir::unit_signature_words_intern(p->unit, all, 3 + w.size());
        free(all);
    }
    w.release();
}

/* ---------------- unit level ---------------- */

static uint32_t parse_symbol_reference(vir::ParseState *p,
                                       const vir::ParseToken *t)
{
    uint32_t i = vir::unit_symbol_intern(p->unit, t->string, t->len);

    if (!p->unit->symbols[i].line) {
        p->unit->symbols[i].line = t->line;
        p->unit->symbols[i].column = t->column;
    }
    return i;
}

static void parse_asm_declaration(vir::ParseState *p)
{
    vir::ParseToken *nt = nullptr, *st = nullptr;
    bool isnew = false;
    uint32_t e = 0;
    vir::UnitAsm a{};
    std::array<const char *, 3> kw = {"outs", "ins", "clobber"};
    std::array<uint32_t *, 3> cnt = {&a.output_count, &a.input_count,
                                     &a.clobber_count};
    std::array<const char ***, 3> lst = {&a.outputs, &a.inputs, &a.clobbers};

    memset(&a, 0, sizeof(a));
    vir::parse_token_next(p);
    nt = vir::parse_token_kind_expect(p, vir::VirParseTokenAsm,
                                      "an asm template name (!name)");
    e = vir::parse_name_get(&p->asm_name, nt->string, nt->len, &isnew);
    if (!isnew)
        VIR_PARSE_ERROR(p, nt, "asm template !%.*s declared twice",
                        (int)nt->len, nt->string);
    st = vir::parse_token_kind_expect(p, vir::VirParseTokenStr,
                                      "the template string");
    {
        size_t n = 0;

        a.asm_template = vir::parse_token_string(p, st, &n);
    }
    for (int k = 0; k < 3; k++) {
        common::vector<const char *> l;

        vir::parse_keyword_expect(p, kw[static_cast<size_t>(k)]);
        vir::parse_punctuation_expect(p, '(');
        if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ')'))
            for (;;) {
                vir::ParseToken *s = vir::parse_token_kind_expect(
                    p, vir::VirParseTokenStr, "a string");
                size_t n = 0;
                const char *c = vir::parse_token_string(p, s, &n);

                l.push_back(c);
                if (!vir::parse_punctuation_accept(p, ','))
                    break;
            }
        vir::parse_punctuation_expect(p, ')');
        *cnt[static_cast<size_t>(k)] = l.size();
        *lst[static_cast<size_t>(k)] =
            static_cast<const char **>(p->unit->memory.allocate(
                static_cast<size_t>(l.size()) * sizeof(char *)));
        if (!l.empty())
            memcpy(static_cast<void *>(*lst[static_cast<size_t>(k)]), l.data(),
                   static_cast<size_t>(l.size()) * sizeof(char *));
        l.release();
    }
    if (vir::parse_token_is_identifier(vir::parse_token_current(p), "labels")) {
        p->position++;
        a.labels = vir::parse_unsigned_expect(p, "the label count", 65535);
    }
    vir::parse_newline_expect(p);
    p->unit->asms.push_back(a);
    p->asm_name.entries[e].state = 1;
    p->asm_name.entries[e].id = p->unit->asms.size() - 1;
}

static void parse_symbol_define(vir::ParseState *p, vir::ParseToken *t,
                                vir::SymbolKind kind)
{
    uint32_t s = vir::parse_symbol_reference(p, t);
    vir::UnitSymbol *y = &p->unit->symbols[s];

    if (y->kind != vir::SymbolKind::Undeclared)
        VIR_PARSE_ERROR(p, t, "symbol @%.*s defined twice", (int)t->len,
                        t->string);
    y->kind = kind;
}

static void parse_data_declaration(vir::ParseState *p)
{
    bool tls =
        vir::parse_token_is_identifier(vir::parse_token_current(p), "tdata");
    vir::ParseToken *st = nullptr, *at = nullptr;
    uint32_t s = 0, al = 0;
    vir::Unit *u = p->unit;

    vir::parse_token_next(p);
    st = vir::parse_token_kind_expect(p, vir::VirParseTokenSym,
                                      "a symbol (@name)");
    vir::SymbolKind kind_2 = vir::SymbolKind::Data;
    if (tls)
        kind_2 = vir::SymbolKind::ThreadData;
    vir::parse_symbol_define(p, st, kind_2);
    s = vir::parse_symbol_reference(p, st);
    vir::parse_keyword_expect(p, "align");
    at = vir::parse_token_current(p);
    al = vir::parse_unsigned_expect(p, "the alignment", 1u << 15);
    if (!std::has_single_bit(al))
        VIR_PARSE_ERROR(p, at, "an alignment must be a power of two");
    u->symbols[s].align = al;
    vir::parse_punctuation_expect(p, '=');
    vir::parse_punctuation_expect(p, '{');
    u->symbols[s].item_first = u->item.size();
    if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), '}'))
        for (;;) {
            vir::Item it{};
            vir::ParseToken *t = vir::parse_token_current(p);

            memset(&it, 0, sizeof(it));
            if (vir::parse_token_is_identifier(t, "zero")) {
                p->position++;
                it.type = 0xff;
                it.value = vir::parse_integer_expect(p, false, nullptr);
            } else if (vir::parse_token_is_identifier(t, "bytes")) {
                vir::ParseToken *b = nullptr;
                size_t n = 0;

                p->position++;
                b = vir::parse_token_kind_expect(p, vir::VirParseTokenStr,
                                                 "a string");
                it.type = 0xfe;
                it.bytes = vir::parse_token_string(p, b, &n);
                it.value = n;
            } else {
                vir::Type ty = vir::parse_token_type(t);
                bool neg = false;

                if (ty == vir::Type::Void || ty == vir::Type::Multi)
                    VIR_PARSE_ERROR(p, t,
                                    "expected a data item (i32, i64, f32, f64, "
                                    "ptr, zero, bytes)");
                p->position++;
                it.type = std::to_underlying(ty);
                if (ty == vir::Type::Ptr && vir::parse_token_current(p)->kind ==
                                                vir::VirParseTokenSym) {
                    vir::ParseToken *y = vir::parse_token_next(p);

                    it.symbol = vir::parse_symbol_reference(p, y) + 1;
                    if (vir::parse_token_is_punctuation(
                            vir::parse_token_current(p), '+') ||
                        vir::parse_token_is_punctuation(
                            vir::parse_token_current(p), '-')) {
                        bool ng = vir::parse_token_is_punctuation(
                            vir::parse_token_current(p), '-');

                        p->position++;
                        it.value = vir::parse_integer_expect(p, false, nullptr);
                        if (ng)
                            it.value = -it.value;
                    }
                } else if (ty == vir::Type::F32 || ty == vir::Type::F64) {
                    bool ng = vir::parse_punctuation_accept(p, '-');
                    vir::ParseToken *f = vir::parse_token_current(p);
                    std::array<char, 96> tmp;

                    if (f->kind == vir::VirParseTokenId &&
                        vir::parse_token_is_identifier(f, "bits") &&
                        vir::parse_token_is_punctuation(
                            vir::parse_token_peek(p, 1), ':')) {
                        p->position += 2;
                        it.value = vir::parse_integer_expect(p, false, nullptr);
                    } else {
                        double d = 0.0;

                        if (f->kind != vir::VirParseTokenFlt &&
                            f->kind != vir::VirParseTokenInt)
                            VIR_PARSE_ERROR(
                                p, f, "expected a floating-point constant");
                        if (f->len >= sizeof(tmp))
                            VIR_PARSE_ERROR(p, f,
                                            "floating-point constant too long");
                        memcpy(tmp.data(), f->string, f->len);
                        tmp[f->len] = 0;
                        d = strtod(tmp.data(), nullptr);
                        p->position++;
                        if (ng)
                            d = -d;
                        if (ty == vir::Type::F32) {
                            auto fl = static_cast<float>(d);

                            if (static_cast<double>(fl) != d)
                                VIR_PARSE_ERROR(
                                    p, f, "not exactly representable as f32");
                            memcpy(&it.value, &fl, 4);
                            it.value &= 0xffffffffu;
                        } else {
                            memcpy(&it.value, &d, 8);
                        }
                    }
                } else {
                    it.value = vir::parse_integer_expect(p, true, &neg);
                    if (ty == vir::Type::I32 &&
                        (neg ? static_cast<int64_t>(it.value) < INT32_MIN
                             : it.value > UINT32_MAX))
                        VIR_PARSE_ERROR(p, t, "constant out of range for i32");
                }
            }
            u->item.push_back(it);
            u->symbols[s].item_count++;
            if (!vir::parse_punctuation_accept(p, ','))
                break;
        }
    vir::parse_punctuation_expect(p, '}');
    vir::parse_newline_expect(p);
}

/* ---------------- operands ---------------- */

static uint32_t parse_operand_push(vir::ParseState *p,
                                   vir::ParseOperandRecord o)
{
    p->operands.push_back(o);
    return p->operands.size() - 1;
}

static void parse_value_name_check(vir::ParseState *p, const vir::ParseToken *t)
{
    if (t->len < 2 || t->string[0] != 'v')
        VIR_PARSE_ERROR(p, t, "expected a value (vN) or a constant");
}

/* the entry of a value or block name; blocks and values are separate tables */
static uint32_t parse_name_reference(vir::ParseState *p, vir::ParseNames *m,
                                     const vir::ParseToken *t)
{
    bool isnew = false;
    uint32_t e = vir::parse_name_get(m, t->string, t->len, &isnew);

    if (isnew) {
        m->entries[e].line = t->line;
        m->entries[e].column = t->column;
    }
    return e;
}

static uint32_t parse_block_reference(vir::ParseState *p)
{
    vir::ParseToken *t = vir::parse_token_current(p);

    if (t->kind != vir::VirParseTokenId || t->len < 2 || t->string[0] != 'b')
        VIR_PARSE_ERROR(p, t, "expected a block (bN)");
    p->position++;
    return vir::parse_name_reference(p, &p->block_records, t);
}

/* an operand as written: a value name or a constant with its optional :type */
static uint32_t parse_operand_read(vir::ParseState *p)
{
    vir::ParseToken *t = vir::parse_token_current(p);
    vir::ParseOperandRecord o{};
    bool neg = false;

    memset(&o, 0, sizeof(o));
    o.line = t->line;
    o.column = t->column;
    if (t->kind == vir::VirParseTokenId &&
        !(vir::parse_token_is_identifier(t, "bits") &&
          vir::parse_token_is_punctuation(vir::parse_token_peek(p, 1), ':') &&
          vir::parse_token_peek(p, 2)->kind == vir::VirParseTokenInt)) {
        vir::parse_value_name_check(p, t);
        p->position++;
        o.kind = vir::VirParseOperandKindName;
        o.id = vir::parse_name_reference(p, &p->values, t);
        return vir::parse_operand_push(p, o);
    }
    if (t->kind == vir::VirParseTokenId) { /* bits:0x... */
        p->position += 2;
        o.kind = vir::VirParseOperandKindBits;
        o.value = vir::parse_integer_expect(p, false, nullptr);
    } else if (t->kind == vir::VirParseTokenSym ||
               t->kind == vir::VirParseTokenSlot) {
        bool ng = false;

        p->position++;
        o.addend = 0;
        if (vir::parse_token_is_punctuation(vir::parse_token_current(p), '+') ||
            vir::parse_token_is_punctuation(vir::parse_token_current(p), '-')) {
            ng = vir::parse_token_is_punctuation(vir::parse_token_current(p),
                                                 '-');
            p->position++;
            o.addend = static_cast<int64_t>(
                vir::parse_integer_expect(p, false, nullptr));
            if (ng)
                o.addend = -o.addend;
        }
        if (t->kind == vir::VirParseTokenSym) {
            o.kind = vir::VirParseOperandKindSym;
            o.id = vir::parse_symbol_reference(p, t);
        } else {
            bool isnew = false;
            uint32_t e =
                vir::parse_name_get(&p->slot_names, t->string, t->len, &isnew);

            if (isnew || !p->slot_names.entries[e].state)
                VIR_PARSE_ERROR(p, t, "undefined slot $%.*s", (int)t->len,
                                t->string);
            o.kind = vir::VirParseOperandKindSlot;
            o.id = p->slot_names.entries[e].id;
        }
    } else if (vir::parse_token_is_punctuation(t, '&')) {
        vir::ParseToken *b = nullptr;

        p->position++;
        b = vir::parse_token_current(p);
        if (b->kind != vir::VirParseTokenId || b->len < 2 ||
            b->string[0] != 'b')
            VIR_PARSE_ERROR(p, b, "expected a block (bN) after `&`");
        p->position++;
        o.kind = vir::VirParseOperandKindLabel;
        o.id = vir::parse_name_reference(p, &p->block_records, b);
    } else if (vir::parse_token_is_punctuation(t, '-') ||
               t->kind == vir::VirParseTokenInt ||
               t->kind == vir::VirParseTokenFlt) {
        vir::ParseToken *n = nullptr;

        if (vir::parse_punctuation_accept(p, '-'))
            neg = true;
        n = vir::parse_token_current(p);
        if (n->kind == vir::VirParseTokenInt) {
            o.kind = vir::VirParseOperandKindInt;
            o.value = vir::parse_integer_expect(p, false, nullptr);
            if (neg) {
                if (o.value > static_cast<uint64_t>(INT64_MAX) + 1)
                    VIR_PARSE_ERROR(p, n, "integer constant too large");
                o.value = -o.value;
            }
        } else if (n->kind == vir::VirParseTokenFlt) {
            std::array<char, 96> tmp;
            double d = 0.0;

            if (n->len >= sizeof(tmp))
                VIR_PARSE_ERROR(p, n, "floating-point constant too long");
            memcpy(tmp.data(), n->string, n->len);
            tmp[n->len] = 0;
            d = strtod(tmp.data(), nullptr);
            if (neg)
                d = -d;
            p->position++;
            o.kind = vir::VirParseOperandKindFlt;
            memcpy(&o.value, &d, 8);
        } else {
            VIR_PARSE_ERROR(p, n, "expected a constant");
        }
        o.is_negative = neg;
    } else {
        VIR_PARSE_ERROR(p, t, "expected a value or a constant");
    }
    if (vir::parse_token_is_punctuation(
            vir::parse_token_current(p),
            ':')) /* the type suffix of a constant */
        if (vir::parse_token_type(vir::parse_token_peek(p, 1)) !=
            vir::Type::Void) {
            p->position++;
            o.type = vir::parse_type_expect(p);
        }
    return vir::parse_operand_push(p, o);
}

static void parse_fixup_add(vir::ParseState *p, vir::ParseFixup x)
{
    p->fixups.push_back(x);
}

/* an operand in field fld of the instruction about to be pushed */
static uint32_t parse_field_value(vir::ParseState *p, uint32_t fld)
{
    uint32_t po = vir::parse_operand_read(p);
    vir::ParseFixup x = {.kind = vir::VirParseFixupVal,
                         .mode = vir::VirParseListModePos,
                         .field = static_cast<uint8_t>(fld),
                         .kind_code = p->blocks.size(),
                         .position = 0,
                         .operand = po,
                         .auxiliary = 0,
                         .index = 0,
                         .line = p->operands[po].line,
                         .col = p->operands[po].column};

    vir::parse_fixup_add(p, x);
    return 0;
}

static uint32_t parse_field_block(vir::ParseState *p, uint32_t fld)
{
    vir::ParseToken *t = vir::parse_token_current(p);
    uint32_t bn = vir::parse_block_reference(p);
    vir::ParseFixup x = {.kind = vir::VirParseFixupBlk,
                         .mode = 0,
                         .field = static_cast<uint8_t>(fld),
                         .kind_code = p->blocks.size(),
                         .position = 0,
                         .operand = bn,
                         .auxiliary = 0,
                         .index = 0,
                         .line = t->line,
                         .col = t->column};

    vir::parse_fixup_add(p, x);
    return 0;
}

/* an extra word that holds a value or a block id: reserved by the caller, fixed up later */
static void parse_list_value(vir::ParseState *p, uint32_t at, uint32_t mode,
                             uint32_t aux, uint32_t idx, uint32_t po)
{
    vir::ParseFixup x = {.kind = vir::VirParseFixupVal,
                         .mode = static_cast<uint8_t>(mode),
                         .field = 3,
                         .kind_code = p->blocks.size(),
                         .position = at,
                         .operand = po,
                         .auxiliary = aux,
                         .index = idx,
                         .line = p->operands[po].line,
                         .col = p->operands[po].column};

    vir::parse_fixup_add(p, x);
}

static void parse_list_block(vir::ParseState *p, uint32_t at, uint32_t bn,
                             vir::ParseToken *t)
{
    vir::ParseFixup x = {.kind = vir::VirParseFixupBlk,
                         .mode = 0,
                         .field = 3,
                         .kind_code = p->blocks.size(),
                         .position = at,
                         .operand = bn,
                         .auxiliary = 0,
                         .index = 0,
                         .line = t->line,
                         .col = t->column};

    vir::parse_fixup_add(p, x);
}

/* ---------------- flags ---------------- */

static bool parse_form_has_low_bit_fields(uint32_t form)
{
    return form == vir::VirFormLoad || form == vir::VirFormStore ||
           form == vir::VirFormAtom || form == vir::VirFormExt ||
           form == vir::VirFormCc;
}

static void parse_flags(vir::ParseState *p, vir::Insn *in)
{
    const vir::OpcodeInfo *oi = &vir::opcode_info(in->op);
    static const struct {
        const char *n;
        uint32_t bit;
        bool low;
    } F[] = {
        {.n = "nsw", .bit = vir::VirInsnFlagNsw, .low = true},
        {.n = "nuw", .bit = vir::VirInsnFlagNuw, .low = true},
        {.n = "exact", .bit = vir::VirInsnFlagExact, .low = true},
        {.n = "nz", .bit = vir::VirInsnFlagNz, .low = true},
        {.n = "byte", .bit = vir::VirInsnFlagNarrowByte, .low = true},
        {.n = "half", .bit = vir::VirInsnFlagNarrowHalf, .low = true},
        {.n = "signed", .bit = vir::VirInsnFlagMs, .low = true},
        {.n = "exposed", .bit = vir::VirInsnFlagExposed, .low = true},
        {.n = "relaxed", .bit = vir::VirInsnFlagRelaxed, .low = false},
        {.n = "release", .bit = vir::VirInsnFlagRelease, .low = false},
        {.n = "nonnull", .bit = vir::VirInsnFlagNonnull, .low = true},
        {.n = "volatile", .bit = vir::VirInsnFlagVol, .low = false},
        {.n = "noreturn", .bit = vir::VirInsnFlagCallNoreturn, .low = true},
        {.n = "pure", .bit = vir::VirInsnFlagCallPure, .low = true},
        {.n = "const", .bit = vir::VirInsnFlagCallConst, .low = true},
        {.n = "musttail", .bit = vir::VirInsnFlagCallMusttail, .low = true},
        {.n = "allocation", .bit = vir::VirInsnFlagCallAllocation, .low = true},
        {.n = "signals", .bit = vir::VirInsnFlagSignals, .low = false},
        {.n = "likely", .bit = vir::VirInsnFlagLikely, .low = true},
        {.n = "unlikely", .bit = vir::VirInsnFlagUnlikely, .low = true},
        {.n = "finite", .bit = vir::VirInsnFlagFinite, .low = true},
        {.n = "unreachable", .bit = vir::VirInsnFlagUnreachable, .low = true},
        {.n = "negp", .bit = vir::VirInsnFlagNegp, .low = true},
        {.n = "negc", .bit = vir::VirInsnFlagNegc, .low = true},
        {.n = "contracted", .bit = vir::VirInsnFlagContracted, .low = true},
        {.n = "number", .bit = vir::VirInsnFlagNumber, .low = true},
    };
    int nalign = 0;

    for (;;) {
        vir::ParseToken *t = vir::parse_token_current(p);
        bool found = false;

        if (t->kind != vir::VirParseTokenId)
            return;
        if (in->op == vir::Op::Param &&
            vir::parse_token_is_identifier(t, "readable")) {
            p->position++;
            in->c = vir::parse_unsigned_expect(p, "how many bytes", UINT32_MAX);
            continue;
        }
        if (vir::parse_token_is_identifier(t, "align")) {
            vir::ParseToken *at = nullptr;
            uint32_t l = 0;

            p->position++;
            at = vir::parse_token_current(p);
            l = vir::parse_alignment_log2(
                p, at, vir::parse_integer_expect(p, false, nullptr), 15);
            switch (oi->form) {
            case vir::VirFormLoad:
            case vir::VirFormStore:
            case vir::VirFormAtom:
            case vir::VirFormParam:
                in->flags = static_cast<uint16_t>((in->flags & ~0xf0) | l << 4);
                break;
            case vir::VirFormMemcpy:
                if (in->op == vir::Op::Memcpy && nalign == 1) {
                    in->flags =
                        static_cast<uint16_t>((in->flags & ~0xf00) | l << 8);
                    nalign = 2;
                    continue;
                }
                if (nalign)
                    VIR_PARSE_ERROR(p, t, "too many alignments");
                in->flags = static_cast<uint16_t>(
                    (in->flags & ~0xff0) | l << 4 |
                    (in->op == vir::Op::Memcpy ? l << 8 : 0));
                nalign = 1;
                continue;
            default:
                VIR_PARSE_ERROR(p, t, "`align` is not allowed on %s", oi->name);
            }
            continue;
        }
        if (in->op == vir::Op::Barrier) {
            bool kind = false;

            for (uint32_t k = 1; k < sizeof vir::barrier_kind_names /
                                         sizeof *vir::barrier_kind_names;
                 k++)
                if (vir::parse_token_is_identifier(
                        t, vir::barrier_kind_names[k])) {
                    in->flags = static_cast<uint16_t>(k);
                    kind = true;
                }
            if (kind) {
                p->position++;
                continue;
            }
        }
        if (in->op == vir::Op::Wasmeffect &&
            vir::parse_token_is_identifier(t, "row")) {
            p->position++;
            vir::ParseToken *at = vir::parse_token_current(p);
            const uint64_t row = vir::parse_integer_expect(p, false, nullptr);
            if (row > 0xff)
                VIR_PARSE_ERROR(p, at, "no such row");
            in->flags = static_cast<uint16_t>(row);
            continue;
        }
        if (in->op == vir::Op::Fround) {
            bool named = false;
            for (uint32_t k = 0; k < vir::rounding_mode_names.size(); k++)
                if (vir::parse_token_is_identifier(
                        t, vir::rounding_mode_names[k])) {
                    in->flags = static_cast<uint16_t>(k);
                    named = true;
                }
            if (named) {
                p->position++;
                continue;
            }
        }
        if (in->op == vir::Op::Neon &&
            vir::parse_token_is_identifier(t, "into")) {
            p->position++;
            in->flags = vir::VirInsnFlagInto;
            continue;
        }
        if (in->op == vir::Op::Neoninto &&
            vir::parse_token_is_identifier(t, "form")) {
            p->position++;
            in->flags = static_cast<uint16_t>(
                vir::parse_unsigned_expect(p, "the form", UINT16_MAX));
            continue;
        }
        if (vir::parse_token_is_identifier(t, "tag")) {
            uint32_t v = 0;

            p->position++;
            v = vir::parse_unsigned_expect(p, "the tag", UINT32_MAX);
            if (in->op == vir::Op::Load)
                in->b = v;
            else if (in->op == vir::Op::Store)
                in->c = v;
            else
                VIR_PARSE_ERROR(p, t, "`tag` is not allowed on %s", oi->name);
            continue;
        }
        if (in->op == vir::Op::Load &&
            vir::parse_token_is_identifier(t, "zeros")) {
            p->position++;
            vir::LoadFacts facts = vir::load_facts(in->c);
            facts.zeros = vir::parse_unsigned_expect(p, "the zero bits", 63);
            in->c = vir::load_operand(facts);
            continue;
        }
        if (in->op == vir::Op::Load &&
            vir::parse_token_is_identifier(t, "bits")) {
            p->position++;
            vir::LoadFacts facts = vir::load_facts(in->c);
            facts.bits = vir::parse_unsigned_expect(p, "the bits", 63);
            in->c = vir::load_operand(facts);
            continue;
        }
        if (in->op == vir::Op::Memcpy &&
            vir::parse_token_is_identifier(t, "volatile")) {
            in->flags |= vir::VirInsnFlagCopyVolatile;
            p->position++;
            continue;
        }
        for (auto entry : F)
            if (vir::parse_token_is_identifier(t, entry.n)) {
                if (entry.low && vir::parse_form_has_low_bit_fields(oi->form))
                    VIR_PARSE_ERROR(p, t, "flag `%s` is not allowed on %s",
                                    entry.n, oi->name);
                in->flags |= entry.bit;
                p->position++;
                found = true;
                break;
            }
        if (!found)
            VIR_PARSE_ERROR(p, t, "unknown flag `%.*s`", (int)t->len,
                            t->string);
    }
}

/* ---------------- instructions ---------------- */

/* the suffix of an op token: "slt" of `icmp.slt` (NULL when there is none) */
static void parse_opcode_split(const vir::ParseToken *t, const char **nm_,
                               size_t *nl, const char **sfx, size_t *sl)
{
    const char *d = static_cast<const char *>(memchr(t->string, '.', t->len));

    *nm_ = t->string;
    if (d) {
        *nl = static_cast<size_t>(d - t->string);
        *sfx = d + 1;
        *sl = t->len - *nl - 1;
    } else {
        *nl = t->len;
        *sfx = nullptr;
        *sl = 0;
    }
}

static void parse_memory_suffix(vir::ParseState *p, vir::ParseToken *t,
                                const char *sfx, size_t sl, vir::Insn *in,
                                bool sign_ok, bool sign_req)
{
    uint32_t w = 0;
    size_t i = 0;

    if (!sfx || !sl || sfx[0] < '1' || sfx[0] > '8')
        VIR_PARSE_ERROR(p, t, "expected a width suffix (.1 .2 .4 .8) on %s",
                        vir::opcode_info(in->op).name);
    w = static_cast<uint32_t>(sfx[0] - '0');
    i = 1;
    if (w != 1 && w != 2 && w != 4 && w != 8)
        VIR_PARSE_ERROR(p, t, "the width must be 1, 2, 4 or 8");
    uint16_t selected = 0;
    if (w == 1) {
        selected = 0;
    } else if (w == 2) {
        selected = 1;
    } else if (w == 4) {
        selected = 2;
    } else {
        selected = 3;
    }
    in->flags |= selected;
    if (i < sl && (sfx[i] == 's' || sfx[i] == 'u')) {
        if (!sign_ok)
            VIR_PARSE_ERROR(p, t, "%s has no sign suffix",
                            vir::opcode_info(in->op).name);
        if (sfx[i] == 's')
            in->flags |= vir::VirInsnFlagMs;
        i++;
    } else if (sign_req) {
        VIR_PARSE_ERROR(p, t, "expected `s` or `u` after the width");
    }
    if (i != sl)
        VIR_PARSE_ERROR(p, t, "malformed suffix");
}

/* operand list `v1, 5:i64` into the extra words [off, off+n) (a vector of pops first) */
static void parse_operand_list(vir::ParseState *p, uint32_t term, uint32_t mode,
                               uint32_t aux, uint32_t *npops)
{
    /* the pops are collected in scratch, then the caller reserves the words */
    p->scratch.clear();
    if (!(term == 1 ? vir::parse_token_is_punctuation(
                          vir::parse_token_current(p), ')')
          : term == 2
              ? vir::parse_token_current(p)->kind == vir::VirParseTokenNl ||
                    vir::parse_token_current(p)->kind == vir::VirParseTokenEof
              : false))
        for (;;) {
            p->scratch.push_back(vir::parse_operand_read(p));
            if (!vir::parse_punctuation_accept(p, ','))
                break;
        }
    (void)mode;
    (void)aux;
    *npops = p->scratch.size();
}

static void parse_insn(vir::ParseState *p, vir::Type rty)
{
    vir::ParseToken *ot = vir::parse_token_next(p);
    const char *nmp = nullptr, *sfx = nullptr;
    size_t nl = 0, sl = 0;
    const vir::OpcodeInfo *oi = nullptr;
    vir::Insn in{};
    vir::ParsePosition pos = {.line = ot->line,
                              .column = ot->column,
                              .count = 0,
                              .column_start = 0,
                              .column_end = 0};

    vir::parse_opcode_split(ot, &nmp, &nl, &sfx, &sl);
    oi = vir::opcode_find(nmp, nl);
    if (!oi)
        VIR_PARSE_ERROR(p, ot, "unknown instruction `%.*s`", (int)nl, nmp);
    memset(&in, 0, sizeof(in));
    in.op = oi->op;
    in.type = rty;
    if (!p->in_function || p->parsed_block.empty())
        VIR_PARSE_ERROR(p, ot, "an instruction must be inside a block");
    if (sfx && oi->form != vir::VirFormCc && oi->form != vir::VirFormExt &&
        oi->form != vir::VirFormLoad && oi->form != vir::VirFormStore &&
        oi->form != vir::VirFormAtom)
        VIR_PARSE_ERROR(p, ot, "%s takes no suffix", oi->name);
    switch (oi->form) {
    case vir::
        VirFormConst: { /* a named constant: it becomes an entry of the constant region as written */
        vir::ParseConstantDefinition d{};
        uint32_t po = vir::parse_operand_read(p);

        memset(&d, 0, sizeof(d));
        d.insn = in;
        d.operand = po;
        d.name = ~0u;
        vir::parse_flags(p, &d.insn);
        vir::parse_newline_expect(p);
        if (d.insn.flags)
            VIR_PARSE_ERROR(p, ot, "a constant has no flags");
        p->constant_definitions.push_back(d);
        return; /* the caller records the name */
    }
    case vir::
        VirFormBparam: /* normally written in the block header; here it is a stray one (verifier rule S4) */
    case vir::VirFormNone:
        break;
    case vir::VirFormCc: {
        uint32_t cc = ~0u;

        if (!sfx)
            VIR_PARSE_ERROR(p, ot, "expected a condition code suffix");
        if (oi->op == vir::Op::Icmp || oi->op == vir::Op::Vicmp) {
            for (uint32_t i = 0; i < 10; i++)
                if (strlen(vir::integer_condition_names[i]) == sl &&
                    !memcmp(vir::integer_condition_names[i], sfx, sl))
                    cc = i;
        } else {
            for (uint32_t i = 0; i < 8; i++)
                if (strlen(vir::float_condition_names[i]) == sl &&
                    !memcmp(vir::float_condition_names[i], sfx, sl))
                    cc = i;
        }
        if (cc == ~0u)
            VIR_PARSE_ERROR(p, ot, "unknown condition code `%.*s`", (int)sl,
                            sfx);
        in.flags = static_cast<uint16_t>(cc);
        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        in.b = vir::parse_field_value(p, 1);
        break;
    }
    case vir::VirFormExt: {
        uint32_t w = 0;

        if (!sfx || sl < 2 || sfx[0] < '1' || sfx[0] > '8' ||
            (sfx[1] != 's' && sfx[1] != 'u') || sl != 2)
            VIR_PARSE_ERROR(p, ot, "expected ext.<width><s|u>");
        w = static_cast<uint32_t>(sfx[0] - '0');
        if (w != 1 && w != 2 && w != 4 && w != 8)
            VIR_PARSE_ERROR(p, ot, "the width must be 1, 2, 4 or 8");
        in.flags =
            static_cast<uint16_t>((w == 1   ? 0
                                   : w == 2 ? 1
                                   : w == 4 ? 2
                                            : 3) |
                                  (sfx[1] == 's' ? vir::VirInsnFlagMs : 0));
        in.a = vir::parse_field_value(p, 0);
        break;
    }
    case vir::VirFormLoad:
        vir::parse_memory_suffix(p, ot, sfx, sl, &in, true, false);
        in.a = vir::parse_field_value(p, 0);
        break;
    case vir::VirFormStore:
        vir::parse_memory_suffix(p, ot, sfx, sl, &in, false, false);
        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        in.b = vir::parse_field_value(p, 1);
        break;
    case vir::VirFormAtom:
        vir::parse_memory_suffix(p, ot, sfx, sl, &in, false, false);
        for (uint32_t k = 0;
             k < 3 && oi->operand_kinds[k] != vir::VirOperandKindNone; k++) {
            uint32_t v = 0;

            if (k)
                vir::parse_punctuation_expect(p, ',');
            v = vir::parse_field_value(p, k);
            if (k == 0)
                in.a = v;
            else if (k == 1)
                in.b = v;
            else
                in.c = v;
        }
        break;
    case vir::VirFormMemcpy:
        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        in.b = vir::parse_field_value(p, 1);
        vir::parse_punctuation_expect(p, ',');
        in.c = vir::parse_field_value(p, 2);
        break;
    case vir::VirFormParam: {
        vir::ParseToken *g = vir::parse_token_current(p);

        in.a = vir::parse_unsigned_expect(p, "the group", 0xffff);
        (void)g;
        vir::parse_punctuation_expect(p, '.');
        in.b = vir::parse_unsigned_expect(p, "the piece", 0xffff);
        break;
    }
    case vir::VirFormVshuffle: {
        std::array<uint32_t, 4> words = {};
        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        in.b = vir::parse_field_value(p, 1);
        for (uint32_t k = 0; k < 16; k++) {
            vir::parse_punctuation_expect(p, ',');
            words[k / 4] |=
                vir::parse_unsigned_expect(p, "a byte", vir::BYTE_SHUFFLE_ZERO)
                << (k % 4 * 8);
        }
        in.c = vir::extra_add(&p->function, words.data(), 4);
        break;
    }
    case vir::VirFormVconst: {
        std::array<uint32_t, 16> words = {};
        const uint32_t n = vir::type_size(in.type) / 4;
        for (uint32_t k = 0; k < n && k < words.size(); k++) {
            if (k)
                vir::parse_punctuation_expect(p, ',');
            words[k] = vir::parse_unsigned_expect(p, "a word", UINT32_MAX);
        }
        in.a = vir::extra_add(&p->function, words.data(), n);
        break;
    }
    case vir::VirFormData: {
        std::array<uint32_t, 1 + vir::DATA_WORDS_MAX> words = {};
        do {
            if (words[0] == vir::DATA_WORDS_MAX)
                VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                "more than %u words", vir::DATA_WORDS_MAX);
            words[++words[0]] =
                vir::parse_unsigned_expect(p, "a word", UINT32_MAX);
        } while (vir::parse_punctuation_accept(p, ','));
        in.a = vir::extra_add(&p->function, words.data(), 1 + words[0]);
        break;
    }
    case vir::VirFormTls: {
        vir::ParseToken *s = vir::parse_token_kind_expect(
            p, vir::VirParseTokenSym, "a symbol (@name)");

        in.a = vir::parse_symbol_reference(p, s);
        vir::parse_punctuation_expect(p, ',');
        in.b = vir::parse_unsigned_expect(p, "the model", UINT32_MAX);
        break;
    }
    case vir::VirFormVaarg: {
        uint32_t w0 = 0;
        uint32_t w1 = 0;
        std::array<uint32_t, 2> g;

        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        w0 = vir::parse_group(p, &w1);
        g[0] = w0;
        g[1] = w1;
        in.b = vir::extra_add(&p->function, g.data(), 2);
        break;
    }
    case vir::VirFormCall:
    case vir::VirFormInvoke: {
        vir::ParseToken *st = nullptr;
        bool isnew = false;
        uint32_t e = 0, si = 0, n = 0, off = 0;
        bool invoke = oi->form == vir::VirFormInvoke;

        in.a = vir::parse_field_value(p, 0);
        st = vir::parse_token_kind_expect(p, vir::VirParseTokenSig,
                                          "a signature (%name)");
        e = vir::parse_name_get(&p->signature_name, st->string, st->len,
                                &isnew);
        if (isnew || !p->signature_name.entries[e].state)
            VIR_PARSE_ERROR(p, st, "undeclared signature %%%.*s", (int)st->len,
                            st->string);
        si = p->signature_name.entries[e].id;
        if (p->signature_offset[si] == ~0u)
            p->signature_offset[si] = vir::extra_add(
                &p->function,
                &p->unit->signature_words[p->unit->signatures[si].offset],
                p->unit->signatures[si].count);
        in.b = p->signature_offset[si];
        vir::parse_punctuation_expect(p, '(');
        vir::parse_operand_list(p, 1, vir::VirParseListModeList, 0, &n);
        vir::parse_punctuation_expect(p, ')');
        {
            /* invoke: the normal and the unwind block after the values */
            uint32_t extra_words = 0;

            if (invoke)
                extra_words = 2;
            auto *w = static_cast<uint32_t *>(
                calloc(static_cast<size_t>(n) + 1 + extra_words, 4));

            if (!w)
                common::out_of_memory();
            w[0] = n;
            off = vir::extra_add(&p->function, w, n + 1 + extra_words);
            free(w);
        }
        in.c = off;
        for (uint32_t i = 0; i < n; i++)
            vir::parse_list_value(p, off + 1 + i, vir::VirParseListModeList, 0,
                                  i, p->scratch[i]);
        if (invoke) {
            vir::ParseToken *nt = nullptr, *ut = nullptr;
            uint32_t normal = 0, unwind = 0;

            vir::parse_token_kind_expect(p, vir::VirParseTokenArrow, "`->`");
            nt = vir::parse_token_current(p);
            normal = vir::parse_block_reference(p);
            vir::parse_keyword_expect(p, "unwind");
            ut = vir::parse_token_current(p);
            unwind = vir::parse_block_reference(p);
            vir::parse_list_block(p, off + 1 + n, normal, nt);
            vir::parse_list_block(p, off + 2 + n, unwind, ut);
        }
        break;
    }
    case vir::VirFormLandingpad: {
        common::vector<uint32_t> w;
        uint32_t flags = 0;

        if (vir::parse_token_is_identifier(vir::parse_token_current(p),
                                           "cleanup")) {
            p->position++;
            flags |= 1;
        }
        w.push_back(flags);
        w.push_back(0);
        /* in a filter(@T...): the index of its marker word (0: not in one) */
        uint32_t marker = 0;
        for (;;) {
            vir::ParseToken *t = vir::parse_token_current(p);
            uint32_t word = 0;

            if (marker && vir::parse_token_is_punctuation(t, ')')) {
                p->position++;
                marker = 0;
                continue;
            }
            if (marker || vir::parse_token_is_identifier(t, "catch")) {
                if (!marker)
                    p->position++;
                word = vir::parse_symbol_reference(
                           p, vir::parse_token_kind_expect(
                                  p, vir::VirParseTokenSym,
                                  "the caught type's symbol (@name)")) +
                       1;
                if (marker)
                    w[marker]++;
            } else if (vir::parse_token_is_identifier(t, "filter")) {
                p->position++;
                vir::parse_punctuation_expect(p, '(');
                marker = w.size();
                word = vir::LANDINGPAD_FILTER;
            } else if (vir::parse_token_is_identifier(t, "catchall"))
                p->position++;
            else
                break;
            w.push_back(word);
            w[1]++;
        }
        in.a = vir::extra_add(&p->function, w.data(), w.size());
        w.release();
        break;
    }
    case vir::VirFormSymbol:
        in.a = vir::parse_symbol_reference(
            p, vir::parse_token_kind_expect(p, vir::VirParseTokenSym,
                                            "a symbol (@name)"));
        break;
    case vir::VirFormAsm:
    case vir::VirFormAsmgoto: {
        vir::ParseToken *tt = vir::parse_token_kind_expect(
            p, vir::VirParseTokenAsm, "an asm template (!name)");
        bool isnew = false;
        uint32_t e = vir::parse_name_get(&p->asm_name, tt->string, tt->len,
                                         &isnew),
                 no = 0, ni = 0, off = 0;
        common::vector<uint32_t> w;
        common::vector<uint32_t> vs;

        if (isnew || !p->asm_name.entries[e].state)
            VIR_PARSE_ERROR(p, tt, "undeclared asm template !%.*s",
                            (int)tt->len, tt->string);
        in.a = p->asm_name.entries[e].id;
        vir::parse_keyword_expect(p, "outs");
        vir::parse_punctuation_expect(p, '(');
        if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ')'))
            for (;;) {
                w.push_back(vir::parse_unsigned_expect(p, "the operand index",
                                                       UINT32_MAX));
                if (!vir::parse_punctuation_accept(p, ','))
                    break;
            }
        vir::parse_punctuation_expect(p, ')');
        no = w.size();
        vir::parse_keyword_expect(p, "ins");
        vir::parse_punctuation_expect(p, '(');
        ni = 0;
        if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ')'))
            for (;;) {
                w.push_back(vir::parse_unsigned_expect(p, "the operand index",
                                                       UINT32_MAX));
                w.push_back(0);
                vs.push_back(vir::parse_operand_read(p));
                ni++;
                if (!vir::parse_punctuation_accept(p, ','))
                    break;
            }
        vir::parse_punctuation_expect(p, ')');
        {
            auto *all = static_cast<uint32_t *>(
                malloc((static_cast<size_t>(w.size()) + 2) * 4));

            if (!all)
                common::out_of_memory();
            all[0] = no;
            all[1] = ni;
            if (!w.empty())
                memcpy(&all[2], w.data(), static_cast<size_t>(w.size()) * 4);
            off = vir::extra_add(&p->function, all, w.size() + 2);
            free(all);
        }
        in.b = off;
        for (uint32_t i = 0; i < ni; i++)
            vir::parse_list_value(p, off + 2 + no + 2 * i + 1,
                                  vir::VirParseListModeList, 0, i, vs[i]);
        w.release();
        vs.release();
        if (oi->form == vir::VirFormAsmgoto) {
            uint32_t ft = 0, nl2 = 0, loff = 0;
            common::vector<uint32_t> ls;
            vir::ParseToken *ftt = nullptr;

            vir::parse_token_kind_expect(p, vir::VirParseTokenArrow, "`->`");
            ftt = vir::parse_token_current(p);
            ft = vir::parse_block_reference(p);
            vir::parse_punctuation_expect(p, '[');
            common::vector<vir::ParseToken *> lts;

            if (!vir::parse_token_is_punctuation(vir::parse_token_current(p),
                                                 ']'))
                for (;;) {
                    vir::ParseToken *bt = vir::parse_token_current(p);

                    ls.push_back(vir::parse_block_reference(p));
                    lts.push_back(bt);
                    nl2++;
                    if (!vir::parse_punctuation_accept(p, ','))
                        break;
                }
            vir::parse_punctuation_expect(p, ']');
            {
                auto *all = static_cast<uint32_t *>(
                    calloc(static_cast<size_t>(nl2) + 2, 4));

                if (!all)
                    common::out_of_memory();
                all[0] = nl2;
                loff = vir::extra_add(&p->function, all, nl2 + 2);
                free(all);
            }
            in.c = loff;
            vir::parse_list_block(p, loff + 1, ft, ftt);
            for (uint32_t i = 0; i < nl2; i++)
                vir::parse_list_block(p, loff + 2 + i, ls[i], lts[i]);
            ls.release();
            lts.release();
        }
        break;
    }
    case vir::VirFormBr: {
        vir::ParseToken *bt = vir::parse_token_current(p);
        uint32_t bn = vir::parse_block_reference(p), n = 0, off = 0;

        vir::ParseFixup x = {.kind = vir::VirParseFixupBlk,
                             .mode = 0,
                             .field = 0,
                             .kind_code = p->blocks.size(),
                             .position = 0,
                             .operand = bn,
                             .auxiliary = 0,
                             .index = 0,
                             .line = bt->line,
                             .col = bt->column};

        vir::parse_fixup_add(p, x);
        if (vir::parse_punctuation_accept(p, '(')) {
            vir::parse_operand_list(p, 1, vir::VirParseListModeBr, bn, &n);
            vir::parse_punctuation_expect(p, ')');
            if (n) {
                off =
                    vir::extra_add(&p->function, p->scratch.data(),
                                   n); /* the words hold pop indices for now */
                for (uint32_t i = 0; i < n; i++)
                    vir::parse_list_value(p, off + i, vir::VirParseListModeBr,
                                          bn, i, p->scratch[i]);
            }
        }
        in.c = off;
        pos.count = n;
        break;
    }
    case vir::VirFormSwitch: {
        uint32_t bd = 0;
        vir::ParseToken *bt = nullptr;

        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, ',');
        bt = vir::parse_token_current(p);
        bd = vir::parse_block_reference(p);
        {
            vir::ParseFixup x = {.kind = vir::VirParseFixupBlk,
                                 .mode = 0,
                                 .field = 1,
                                 .kind_code = p->blocks.size(),
                                 .position = 0,
                                 .operand = bd,
                                 .auxiliary = 0,
                                 .index = 0,
                                 .line = bt->line,
                                 .col = bt->column};

            vir::parse_fixup_add(p, x);
        }
        vir::parse_punctuation_expect(p, '[');
        pos.column_start = p->switch_cases.size();
        if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ']'))
            for (;;) {
                vir::ParseSwitchCase c{};
                bool n1 = false, n2 = false;
                vir::ParseToken *ct = vir::parse_token_current(p);

                c.low = vir::parse_integer_expect(p, true, &n1);
                c.high = c.low;
                if (vir::parse_token_current(p)->kind ==
                    vir::VirParseTokenDotdot) {
                    p->position++;
                    c.high = vir::parse_integer_expect(p, true, &n2);
                    (void)n2;
                }
                (void)n1;
                vir::parse_punctuation_expect(p, ':');
                c.line = ct->line;
                c.column = ct->column;
                c.block = vir::parse_block_reference(p);
                if (p->switch_cases.size() - pos.column_start >=
                    vir::MAX_SWITCH)
                    VIR_PARSE_ERROR(p, ct, "too many switch cases");
                p->switch_cases.push_back(c);
                if (!vir::parse_punctuation_accept(p, ','))
                    break;
            }
        vir::parse_punctuation_expect(p, ']');
        pos.column_end = p->switch_cases.size();
        break;
    }
    case vir::VirFormSuspend: {
        in.a = vir::parse_field_block(p, 0);
        break;
    }
    case vir::VirFormIbr: {
        uint32_t n = 0, off = 0;
        common::vector<uint32_t> ls;
        common::vector<vir::ParseToken *> lts;

        in.a = vir::parse_field_value(p, 0);
        vir::parse_punctuation_expect(p, '[');
        if (!vir::parse_token_is_punctuation(vir::parse_token_current(p), ']'))
            for (;;) {
                vir::ParseToken *bt = vir::parse_token_current(p);

                ls.push_back(vir::parse_block_reference(p));
                lts.push_back(bt);
                n++;
                if (!vir::parse_punctuation_accept(p, ','))
                    break;
            }
        vir::parse_punctuation_expect(p, ']');
        {
            auto *all =
                static_cast<uint32_t *>(calloc(static_cast<size_t>(n) + 1, 4));

            if (!all)
                common::out_of_memory();
            all[0] = n;
            off = vir::extra_add(&p->function, all, n + 1);
            free(all);
        }
        in.c = off;
        for (uint32_t i = 0; i < n; i++)
            vir::parse_list_block(p, off + 1 + i, ls[i], lts[i]);
        ls.release();
        lts.release();
        break;
    }
    case vir::VirFormRet: {
        uint32_t n = 0, off = 0;

        vir::parse_operand_list(p, 2, vir::VirParseListModeList, 0, &n);
        {
            auto *all =
                static_cast<uint32_t *>(calloc(static_cast<size_t>(n) + 1, 4));

            if (!all)
                common::out_of_memory();
            all[0] = n;
            off = vir::extra_add(&p->function, all, n + 1);
            free(all);
        }
        in.c = off;
        for (uint32_t i = 0; i < n; i++)
            vir::parse_list_value(p, off + 1 + i, vir::VirParseListModeList, 0,
                                  i, p->scratch[i]);
        break;
    }
    default: { /* VIR_FORM_STD: the operands the table lists, in order */
        uint32_t nop = 0;

        for (uint32_t k = 0; k < 3; k++) {
            uint32_t kd = oi->operand_kinds[k], v = 0;

            if (kd == vir::VirOperandKindNone)
                continue;
            if (nop++)
                vir::parse_punctuation_expect(p, ',');
            if (kd == vir::VirOperandKindImm)
                v = vir::parse_unsigned_expect(p, "the immediate", UINT32_MAX);
            else if (kd == vir::VirOperandKindBlk)
                v = vir::parse_field_block(p, k);
            else
                v = vir::parse_field_value(p, k);
            if (k == 0)
                in.a = v;
            else if (k == 1)
                in.b = v;
            else
                in.c = v;
        }
        break;
    }
    }
    vir::parse_flags(p, &in);
    vir::parse_newline_expect(p);
    p->blocks.push_back(in);
    p->block_parameter_count.push_back(pos);
    p->parsed_block[p->parsed_block.size() - 1].insn_count++;
}

/* ---------------- function ---------------- */

static void parse_debug_value_push(vir::ParseState *p, vir::ParseDebugValue d)
{
    p->debug_values.push_back(d);
}

/* a block or the function ends at t: a debug value comes before an instruction of its block */
static void parse_debug_values_closed(vir::ParseState *p,
                                      const vir::ParseToken *t)
{
    if (!p->debug_values.empty() &&
        p->debug_values[p->debug_values.size() - 1].before == p->blocks.size())
        vir::parse_error_at(
            p, t->line, t->column,
            "a debug value is followed by no instruction of its block");
}

static void parse_function_reset(vir::ParseState *p)
{
    vir::parse_names_reset(&p->values);
    vir::parse_names_reset(&p->block_records);
    vir::parse_names_reset(&p->slot_names);
    p->blocks.clear();
    p->block_parameter_count.clear();
    p->parsed_block.clear();
    p->operands.clear();
    p->fixups.clear();
    p->switch_cases.clear();
    p->constant_definitions.clear();
    p->debug_values.clear();
    p->signature_offset.assign(p->unit->signatures.size(), ~0u);
    p->scratch.clear();
}

static void parse_value_define(vir::ParseState *p, const vir::ParseToken *t,
                               uint32_t st, uint32_t id)
{
    bool isnew = false;
    uint32_t e = vir::parse_name_get(&p->values, t->string, t->len, &isnew);
    vir::ParseNameEntry *n = nullptr;

    n = &p->values.entries[e];
    if (isnew) {
        n->line = t->line;
        n->column = t->column;
    }
    if (n->state)
        VIR_PARSE_ERROR(p, t, "value %.*s defined twice", (int)t->len,
                        t->string);
    n->state = st;
    n->id = id;
}

static void parse_block_header(vir::ParseState *p)
{
    vir::ParseToken *bt = vir::parse_token_next(p);
    bool isnew = false;
    uint32_t e =
        vir::parse_name_get(&p->block_records, bt->string, bt->len, &isnew);
    vir::ParseBlock b = {.first = p->blocks.size(),
                         .insn_count = 0,
                         .parameter_count = 0,
                         .flags = 0,
                         .name = e};

    if (isnew) {
        p->block_records.entries[e].line = bt->line;
        p->block_records.entries[e].column = bt->column;
    }
    if (p->block_records.entries[e].state)
        VIR_PARSE_ERROR(p, bt, "block %.*s defined twice", (int)bt->len,
                        bt->string);
    p->block_records.entries[e].state = 1;
    p->block_records.entries[e].id = p->parsed_block.size();
    if (bt->len < 2 || bt->string[0] != 'b')
        VIR_PARSE_ERROR(p, bt, "a block is named bN");
    p->parsed_block.push_back(b);
    if (vir::parse_punctuation_accept(p, '(')) {
        for (;;) {
            vir::ParseToken *vt = vir::parse_token_current(p);
            vir::Insn in{};
            vir::ParsePosition pos = {.line = vt->line,
                                      .column = vt->column,
                                      .count = 0,
                                      .column_start = 0,
                                      .column_end = 0};

            vir::parse_value_name_check(p, vt);
            if (p->parsed_block[p->parsed_block.size() - 1].parameter_count >=
                vir::MAX_BPARAM)
                VIR_PARSE_ERROR(p, vt, "too many block parameters");
            p->position++;
            vir::parse_punctuation_expect(p, ':');
            memset(&in, 0, sizeof(in));
            in.op = vir::Op::Bparam;
            in.type = vir::parse_type_expect(p);
            vir::parse_value_define(p, vt, 1, p->blocks.size());
            p->blocks.push_back(in);
            p->block_parameter_count.push_back(pos);
            p->parsed_block[p->parsed_block.size() - 1].insn_count++;
            p->parsed_block[p->parsed_block.size() - 1].parameter_count++;
            if (!vir::parse_punctuation_accept(p, ','))
                break;
        }
        vir::parse_punctuation_expect(p, ')');
    }
    for (;;) {
        vir::ParseToken *t = vir::parse_token_current(p);

        if (vir::parse_token_is_identifier(t, "loop"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagLoop;
        else if (vir::parse_token_is_identifier(t, "addr"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagAddr;
        else if (vir::parse_token_is_identifier(t, "cold"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagCold;
        else if (vir::parse_token_is_identifier(t, "lpad"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagLpad;
        else if (vir::parse_token_is_identifier(t, "short"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagShort;
        else if (vir::parse_token_is_identifier(t, "widerest"))
            p->parsed_block[p->parsed_block.size() - 1].flags |=
                vir::VirBlockFlagWideRest;
        else
            break;
        p->position++;
    }
    vir::parse_punctuation_expect(p, ':');
    vir::parse_newline_expect(p);
}

/* the type of a value operand, or 0 when it is a constant without a suffix */
static vir::Type parse_operand_type(vir::ParseState *p,
                                    const vir::ParseOperandRecord *o)
{
    if (o->kind == vir::VirParseOperandKindName) {
        const vir::ParseNameEntry *e = &p->values.entries[o->id];

        if (!e->state)
            vir::parse_error_at(p, o->line, o->column, "undefined value %.*s",
                                static_cast<int>(e->name_length), e->string);
        if (e->state == 1) {
            return p->blocks[e->id].type;
        }
        return p->constant_definitions[e->id].insn.type;
    }
    return o->type;
}

/* the constant instruction for a pop of a given type; vir_constant_add or vir_constant_raw_add */
static uint32_t parse_constant_make(vir::ParseState *p,
                                    const vir::ParseOperandRecord *o,
                                    vir::Type ty, bool raw)
{
    vir::Op op{};
    uint32_t a = 0, b = 0, c = 0, v = 0;
    uint64_t x = 0;

    if (ty == vir::Type::Void)
        vir::parse_error_at(p, o->line, o->column,
                            "a `:type` suffix is required here");
    switch (o->kind) {
    case vir::VirParseOperandKindInt:
        if (ty != vir::Type::I32 && ty != vir::Type::I64 &&
            ty != vir::Type::Ptr)
            vir::parse_error_at(
                p, o->line, o->column,
                "an integer constant needs an integer or pointer type, not %s",
                vir::type_name(ty));
        op = vir::Op::Iconst;
        x = o->value;
        if (ty == vir::Type::I32 &&
            (o->is_negative ? static_cast<int64_t>(x) < INT32_MIN
                            : x > UINT32_MAX))
            vir::parse_error_at(p, o->line, o->column,
                                "constant out of range for i32");
        if (ty == vir::Type::I32 && o->is_negative)
            x &= 0xffffffffu;
        b = static_cast<uint32_t>(x);
        if (ty == vir::Type::I32) {
            c = 0;
        } else {
            c = static_cast<uint32_t>(x >> 32);
        }
        break;
    case vir::VirParseOperandKindFlt:
    case vir::VirParseOperandKindBits: {
        if (ty != vir::Type::F32 && ty != vir::Type::F64)
            vir::parse_error_at(
                p, o->line, o->column,
                "a floating-point constant needs f32 or f64, not %s",
                vir::type_name(ty));
        op = vir::Op::Fconst;
        x = o->value;
        if (o->kind == vir::VirParseOperandKindFlt && ty == vir::Type::F32) {
            double d = 0.0;
            float fl = 0.0;

            memcpy(&d, &x, 8);
            fl = static_cast<float>(d);
            if (static_cast<double>(fl) != d)
                vir::parse_error_at(p, o->line, o->column,
                                    "not exactly representable as f32");
            x = 0;
            memcpy(&x, &fl, 4);
        }
        if (ty == vir::Type::F32 && x > UINT32_MAX)
            vir::parse_error_at(p, o->line, o->column,
                                "an f32 pattern has 32 bits");
        b = static_cast<uint32_t>(x);
        if (ty == vir::Type::F32) {
            c = 0;
        } else {
            c = static_cast<uint32_t>(x >> 32);
        }
        break;
    }
    case vir::VirParseOperandKindSym:
    case vir::VirParseOperandKindSlot:
        if (ty != vir::Type::Ptr)
            vir::parse_error_at(p, o->line, o->column,
                                "an address constant has type ptr, not %s",
                                vir::type_name(ty));
        if (o->kind == vir::VirParseOperandKindSym) {
            op = vir::Op::Symaddr;
        } else {
            op = vir::Op::Slotaddr;
        }
        a = o->id;
        b = static_cast<uint32_t>(static_cast<uint64_t>(o->addend));
        c = static_cast<uint32_t>(static_cast<uint64_t>(o->addend) >> 32);
        break;
    default: /* VIR_PARSE_OPERAND_KIND_LABEL */
        if (ty != vir::Type::Ptr)
            vir::parse_error_at(p, o->line, o->column,
                                "an address constant has type ptr, not %s",
                                vir::type_name(ty));
        op = vir::Op::Labeladdr;
        a = p->block_records.entries[o->id].id;
        break;
    }
    if (raw) {
        v = vir::constant_raw_add(&p->function, op, ty, a, b, c);
    } else {
        v = vir::constant_add(&p->function, op, ty, a, b, c);
    }
    if (!v)
        vir::parse_error_at(p, o->line, o->column, "function too large");
    return v;
}

static void parse_function_finish(vir::ParseState *p,
                                  const vir::ParseToken *close)
{
    vir::Function *f = &p->function;
    uint32_t *cid = nullptr, nconst = 0, nb = p->parsed_block.size();
    common::vector<uint32_t>
        pc; /* the constant made for each fixup's pop (or 0) */

    if (!nb)
        vir::parse_error_at(p, close->line, close->column,
                            "a function needs at least one block");
    /* every block mentioned is defined */
    for (uint32_t i = 0; i < p->block_records.entries.size(); i++)
        if (!p->block_records.entries[i].state)
            vir::parse_error_at(
                p, p->block_records.entries[i].line,
                p->block_records.entries[i].column, "undefined block %.*s",
                static_cast<int>(p->block_records.entries[i].name_length),
                p->block_records.entries[i].string);
    cid = static_cast<uint32_t *>(
        calloc(static_cast<size_t>(p->constant_definitions.size()) + 1, 4));
    if (!cid)
        common::out_of_memory();
    /* constants written as instructions: in text order, not unified */
    for (uint32_t i = 0; i < p->constant_definitions.size(); i++) {
        vir::ParseConstantDefinition *d = &p->constant_definitions[i];
        const vir::ParseOperandRecord *o = &p->operands[d->operand];

        cid[i] = vir::parse_constant_make(p, o, d->insn.type, true);
        if (d->insn.op != f->insns[cid[i]].op)
            vir::parse_error_at(p, o->line, o->column,
                                "a constant of this kind is written %s",
                                vir::opcode_info(f->insns[cid[i]].op).name);
    }
    /* the constants operands need, with the type their position gives (11.5) */
    for (uint32_t i = 0; i < p->fixups.size(); i++) {
        vir::ParseFixup *x = &p->fixups[i];
        const vir::ParseOperandRecord *o = nullptr;
        uint32_t k = 0;
        vir::Op op{};
        vir::Type ty{}, ity{};

        pc.push_back(0);
        if (x->kind != vir::VirParseFixupVal)
            continue;
        o = &p->operands[x->operand];
        if (o->kind == vir::VirParseOperandKindName) {
            vir::parse_operand_type(p, o); /* reports an undefined name */
            continue;
        }
        k = x->kind_code;
        op = p->blocks[k].op;
        ity = p->blocks[k].type;
        ty = o->type;
        if (ty == vir::Type::Void && x->mode == vir::VirParseListModePos) {
            ty = vir::operand_type_fixed(op, ity, x->field);
            if (ty == vir::Type::Void &&
                (op == vir::Op::Icmp ||
                 op == vir::Op::Fcmp)) { /* the other operand fixes it */
                for (uint32_t j = 0; j < p->fixups.size(); j++) {
                    vir::ParseFixup *y = &p->fixups[j];

                    if (j != i && y->kind == vir::VirParseFixupVal &&
                        y->kind_code == k &&
                        y->mode == vir::VirParseListModePos &&
                        y->field != x->field)
                        ty = vir::parse_operand_type(p,
                                                     &p->operands[y->operand]);
                }
            }
        } else if (ty == vir::Type::Void &&
                   x->mode == vir::VirParseListModeBr) {
            uint32_t tb = p->block_records.entries[x->auxiliary].id;

            if (x->index < p->parsed_block[tb].parameter_count)
                ty = p->blocks[p->parsed_block[tb].first + x->index].type;
        }
        if (ty == vir::Type::Void && (o->kind == vir::VirParseOperandKindSym ||
                                      o->kind == vir::VirParseOperandKindSlot ||
                                      o->kind == vir::VirParseOperandKindLabel))
            ty = vir::Type::
                Ptr; /* an address is a pointer, whatever the position */
        pc[i] = vir::parse_constant_make(p, o, ty, false);
    }
    /* a debug value's constant, at its own :type */
    for (auto &d : p->debug_values) {
        const vir::ParseOperandRecord *o = nullptr;

        if (d.operand == ~0u)
            continue;
        o = &p->operands[d.operand];
        if (o->kind == vir::VirParseOperandKindName)
            continue;
        if (o->type == vir::Type::Void && !d.memory)
            vir::parse_error_at(p, o->line, o->column,
                                "a debug value's constant needs its :type");
        vir::Type type = o->type;

        if (d.memory)
            type = vir::Type::Ptr;
        d.value = vir::parse_constant_make(p, o, type, false);
    }
    nconst = f->insn_count;
    for (auto &d : p->debug_values)
        if (d.operand != ~0u &&
            p->operands[d.operand].kind == vir::VirParseOperandKindName) {
            const vir::ParseOperandRecord *o = &p->operands[d.operand];
            const vir::ParseNameEntry *e = nullptr;

            vir::parse_operand_type(p, o); /* reports an undefined name */
            e = &p->values.entries[o->id];
            if (e->state == 1) {
                d.value = nconst + e->id;
            } else {
                d.value = cid[e->id];
            }
        }
    /* the values: constants first, then the block instructions in text order */
    for (uint32_t i = 0; i < p->fixups.size(); i++) {
        vir::ParseFixup *x = &p->fixups[i];
        uint32_t v = 0;
        uint32_t *dst = nullptr;

        if (x->kind == vir::VirParseFixupVal) {
            const vir::ParseOperandRecord *o = &p->operands[x->operand];

            if (o->kind == vir::VirParseOperandKindName) {
                const vir::ParseNameEntry *e = &p->values.entries[o->id];

                if (e->state == 1) {
                    v = nconst + e->id;
                } else {
                    v = cid[e->id];
                }
            } else {
                v = pc[i];
            }
        } else {
            v = p->block_records.entries[x->operand].id;
        }
        if (x->field == 3) {
            dst = &f->extra[x->position];
        } else {
            vir::Insn *in = &p->blocks[x->kind_code];

            if (x->field == 0) {
                dst = &in->a;
            } else if (x->field == 1) {
                dst = &in->b;
            } else {
                dst = &in->c;
            }
        }
        *dst = v;
    }
    pc.release();
    free(cid);
    /* br: the arguments are the target's parameters, exactly (the format holds no count) */
    for (uint32_t k = 0; k < p->blocks.size(); k++) {
        const vir::Insn *in = &p->blocks[k];
        const vir::ParsePosition *ps_ = &p->block_parameter_count[k];

        if (in->op == vir::Op::Br && in->a < nb &&
            ps_->count != p->parsed_block[in->a].parameter_count)
            vir::parse_error_at(p, ps_->line, ps_->column,
                                "br passes %u arguments, block b%u takes %u",
                                ps_->count, in->a,
                                p->parsed_block[in->a].parameter_count);
        if (in->op ==
            vir::Op::
                Switch) { /* the case list, now that the operand's type is known */
            vir::Type ty{};
            if (in->a < nconst) {
                ty = f->insns[in->a].type;
            } else {
                ty = p->blocks[in->a - nconst].type;
            }
            uint32_t n = ps_->column_end - ps_->column_start,
                     st = vir::switch_stride(ty);
            uint32_t *w = nullptr;

            if (ty != vir::Type::I32 && ty != vir::Type::I64)
                vir::parse_error_at(p, ps_->line, ps_->column,
                                    "a switch operand is i32 or i64");
            w = static_cast<uint32_t *>(
                malloc((static_cast<size_t>(n) * st + 1) * 4));
            if (!w)
                common::out_of_memory();
            w[0] = n;
            for (uint32_t i = 0; i < n; i++) {
                const vir::ParseSwitchCase *c =
                    &p->switch_cases[ps_->column_start + i];
                uint32_t *q = &w[1 + static_cast<size_t>(i) * st];

                if (ty == vir::Type::I32) {
                    if (static_cast<int64_t>(c->low) < INT32_MIN ||
                        static_cast<int64_t>(c->high) < INT32_MIN ||
                        (c->low > UINT32_MAX &&
                         static_cast<int64_t>(c->low) >= 0) ||
                        (c->high > UINT32_MAX &&
                         static_cast<int64_t>(c->high) >= 0)) {
                        free(w);
                        vir::parse_error_at(p, c->line, c->column,
                                            "case value out of range for i32");
                    }
                    q[0] = static_cast<uint32_t>(c->low);
                    q[1] = static_cast<uint32_t>(c->high);
                } else {
                    q[0] = static_cast<uint32_t>(c->low);
                    q[1] = static_cast<uint32_t>(c->low >> 32);
                    q[2] = static_cast<uint32_t>(c->high);
                    q[3] = static_cast<uint32_t>(c->high >> 32);
                }
                q[st - 1] = p->block_records.entries[c->block].id;
            }
            p->blocks[k].c = vir::extra_add(f, w, n * st + 1);
            free(w);
        }
    }
    if (vir::is_failed() || nconst + p->blocks.size() > vir::MAX_INS)
        vir::parse_error_at(p, close->line, close->column,
                            "function too large");
    if (!p->blocks.empty())
        memcpy(&f->insns[nconst], p->blocks.data(),
               static_cast<size_t>(p->blocks.size()) * sizeof(vir::Insn));
    f->insn_count = nconst + p->blocks.size();
    f->constant_count = nconst;
    for (const auto &d : p->debug_values) {
        uint32_t end = f->insn_count;

        f->insn_count = nconst + d.before; /* (debug_value_add's place) */
        vir::DebugValue *record = vir::debug_value_add(f, d.variable, d.value);
        if (record && d.memory)
            record->constant.flags = vir::VIR_DEBUG_VALUE_MEMORY;
        f->insn_count = end;
    }
    for (uint32_t i = 0; i < nb; i++) {
        vir::block_add(f, 0);
        f->blocks[i].first = nconst + p->parsed_block[i].first;
        f->blocks[i].insn_count = p->parsed_block[i].insn_count;
        f->blocks[i].parameter_count =
            static_cast<uint16_t>(p->parsed_block[i].parameter_count);
        f->blocks[i].flags = static_cast<uint16_t>(p->parsed_block[i].flags);
    }
    if (vir::is_failed())
        vir::parse_error_at(p, close->line, close->column,
                            "function too large");
}

static uint32_t parse_function_signature(vir::ParseState *p,
                                         const vir::ParseToken *t)
{
    bool isnew = false;
    uint32_t e = 0, si = 0;

    if (t->kind != vir::VirParseTokenSig)
        VIR_PARSE_ERROR(p, t, "expected the function's signature (%%name)");
    e = vir::parse_name_get(&p->signature_name, t->string, t->len, &isnew);
    if (isnew || !p->signature_name.entries[e].state)
        VIR_PARSE_ERROR(p, t, "undeclared signature %%%.*s", (int)t->len,
                        t->string);
    si = p->signature_name.entries[e].id;
    if (p->signature_offset[si] == ~0u)
        p->signature_offset[si] = vir::extra_add(
            &p->function,
            &p->unit->signature_words[p->unit->signatures[si].offset],
            p->unit->signatures[si].count);
    return si;
}

static void parse_function(vir::ParseState *p)
{
    vir::ParseToken *st = nullptr, *gt = nullptr;
    uint32_t fl = 0, sym = 0, si = 0, personality = 0;
    bool slots_open = true;

    vir::parse_token_next(p);
    st = vir::parse_token_kind_expect(p, vir::VirParseTokenSym,
                                      "a symbol (@name)");
    vir::parse_symbol_define(p, st, vir::SymbolKind::Function);
    sym = vir::parse_symbol_reference(p, st);
    gt = vir::parse_token_current(p);
    if (gt->kind != vir::VirParseTokenSig)
        VIR_PARSE_ERROR(p, gt, "expected the function's signature (%%name)");
    p->position++;
    for (;;) {
        vir::ParseToken *t = vir::parse_token_current(p);

        if (vir::parse_token_is_identifier(t, "nofp"))
            fl |= vir::VirFunctionFlagNofp;
        else if (vir::parse_token_is_identifier(t, "fenv"))
            fl |= vir::VirFunctionFlagFenv;
        else if (vir::parse_token_is_identifier(t, "nullinvalid"))
            fl |= vir::VirFunctionFlagNullinvalid;
        else if (vir::parse_token_is_identifier(t, "noreturn"))
            fl |= vir::VirFunctionFlagNoreturn;
        else if (vir::parse_token_is_identifier(t, "local"))
            fl |= vir::VirFunctionFlagLocal;
        else if (vir::parse_token_is_identifier(t, "exposure"))
            fl |= vir::VirFunctionFlagExposure;
        else if (vir::parse_token_is_identifier(t, "personality")) {
            p->position++;
            fl |= vir::VirFunctionFlagEh;
            personality = vir::parse_symbol_reference(
                p, vir::parse_token_kind_expect(
                       p, vir::VirParseTokenSym,
                       "the personality routine (@name)"));
            continue;
        } else
            break;
        p->position++;
    }
    vir::parse_punctuation_expect(p, '{');
    vir::parse_newline_expect(p);
    vir::function_begin(&p->function, p->unit->target, sym, fl);
    p->function.version = p->unit->version;
    vir::parse_function_reset(p);
    p->function.personality = personality;
    p->in_function = true;
    si = vir::parse_function_signature(p, gt);
    p->function.signature = p->signature_offset[si];
    if (vir::signature_is_variadic(
            p->unit->signature_words[p->unit->signatures[si].offset]))
        p->function.flags |= vir::VirFunctionFlagVariadic;
    for (;;) {
        vir::ParseToken *t = vir::parse_token_current(p);

        if (t->kind == vir::VirParseTokenNl) {
            p->position++;
            continue;
        }
        if (t->kind == vir::VirParseTokenEof)
            VIR_PARSE_ERROR(p, t, "the function is not closed (`}` expected)");
        if (vir::parse_token_is_punctuation(t, '}')) {
            vir::parse_debug_values_closed(p, t);
            p->position++;
            vir::parse_function_finish(p, t);
            vir::parse_newline_expect(p);
            break;
        }
        if (vir::parse_token_is_identifier(t, "slot")) {
            vir::ParseToken *nt = nullptr, *at = nullptr;
            uint64_t size = 0, al = 0, sfl = 0;
            int64_t hint = INT64_MIN;
            bool isnew = false;
            uint32_t e = 0;

            if (!slots_open)
                VIR_PARSE_ERROR(p, t,
                                "slots are declared before the first block");
            p->position++;
            nt = vir::parse_token_kind_expect(p, vir::VirParseTokenSlot,
                                              "a slot ($N)");
            e = vir::parse_name_get(&p->slot_names, nt->string, nt->len,
                                    &isnew);
            if (!isnew)
                VIR_PARSE_ERROR(p, nt, "slot $%.*s declared twice",
                                (int)nt->len, nt->string);
            vir::parse_keyword_expect(p, "size");
            size = vir::parse_integer_expect(p, false, nullptr);
            vir::parse_keyword_expect(p, "align");
            at = vir::parse_token_current(p);
            al = vir::parse_integer_expect(p, false, nullptr);
            if (al > UINT32_MAX)
                VIR_PARSE_ERROR(p, at, "alignment too large");
            for (;;) {
                if (vir::parse_token_is_identifier(vir::parse_token_current(p),
                                                   "hint")) {
                    bool ng = false;

                    p->position++;
                    hint = static_cast<int64_t>(
                        vir::parse_integer_expect(p, true, &ng));
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "param")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagParam;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "exposed")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagExposed;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "pinned")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagPinned;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "early")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagEarly;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "buffer")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagBuffer;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "array")) {
                    p->position++;
                    sfl |= vir::VirSlotFlagArray;
                } else {
                    break;
                }
            }
            vir::parse_newline_expect(p);
            p->slot_names.entries[e].state = 1;
            p->slot_names.entries[e].id =
                vir::slot_add(&p->function, size, static_cast<uint32_t>(al),
                              static_cast<uint32_t>(sfl), hint);
            if (vir::is_failed())
                VIR_PARSE_ERROR(p, nt, "too many slots");
            continue;
        }
        { /* a block header, or an instruction (with its result) */
            vir::ParseToken *t1 = vir::parse_token_peek(p, 1),
                            *t2 = vir::parse_token_peek(p, 2),
                            *t3 = vir::parse_token_peek(p, 3);
            bool hdr = t->kind == vir::VirParseTokenId &&
                       (vir::parse_token_is_punctuation(t1, '(') ||
                        vir::parse_token_is_identifier(t1, "loop") ||
                        vir::parse_token_is_identifier(t1, "addr") ||
                        vir::parse_token_is_identifier(t1, "cold") ||
                        vir::parse_token_is_identifier(t1, "lpad") ||
                        (vir::parse_token_is_punctuation(t1, ':') &&
                         (t2->kind == vir::VirParseTokenNl ||
                          t2->kind == vir::VirParseTokenEof)));

            if (hdr && t->kind == vir::VirParseTokenId &&
                !vir::parse_token_is_punctuation(t1, '(')) {
                /* `b1 loop:` or `b1:` */
            }
            slots_open = false;
            if (vir::parse_token_is_identifier(t, "dbg") &&
                t1->kind == vir::VirParseTokenInt) {
                vir::ParseDebugValue d = {.before = p->blocks.size(),
                                          .variable = 0,
                                          .operand = ~0u,
                                          .value = 0,
                                          .memory = false};
                uint64_t var = 0;

                if (p->parsed_block.empty())
                    VIR_PARSE_ERROR(p, t, "a debug value is in a block");
                p->position++;
                var = vir::parse_integer_expect(p, false, nullptr);
                if (var > UINT32_MAX)
                    VIR_PARSE_ERROR(p, t1, "variable number too large");
                d.variable = static_cast<uint32_t>(var);
                vir::parse_punctuation_expect(p, '=');
                if (vir::parse_token_is_identifier(vir::parse_token_current(p),
                                                   "none")) {
                    p->position++;
                } else if (vir::parse_token_is_identifier(
                               vir::parse_token_current(p), "mem")) {
                    p->position++;
                    if (vir::parse_token_current(p)->kind !=
                        vir::VirParseTokenSlot)
                        VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                        "expected a slot ($N) after mem");
                    d.memory = true;
                    d.operand = vir::parse_operand_read(p);
                } else {
                    d.operand = vir::parse_operand_read(p);
                }
                vir::parse_newline_expect(p);
                vir::parse_debug_value_push(p, d);
                continue;
            }
            if (hdr) {
                vir::parse_debug_values_closed(p, t);
                vir::parse_block_header(p);
                continue;
            }
            if (t->kind == vir::VirParseTokenId &&
                vir::parse_token_is_punctuation(t1, ':') &&
                vir::parse_token_type(t2) != vir::Type::Void &&
                vir::parse_token_is_punctuation(t3, '=')) { /* vN:T = op ... */
                vir::Type ty = vir::parse_token_type(t2);
                vir::ParseToken *vt = t;
                uint32_t before = p->blocks.size(),
                         cb = p->constant_definitions.size();

                vir::parse_value_name_check(p, vt);
                p->position += 4;
                if (vir::parse_token_current(p)->kind != vir::VirParseTokenId)
                    VIR_PARSE_ERROR(p, vir::parse_token_current(p),
                                    "expected an instruction");
                vir::parse_insn(p, ty);
                if (p->constant_definitions.size() !=
                    cb) { /* a named constant */
                    p->constant_definitions[cb].insn.type = ty;
                    p->constant_definitions[cb].name =
                        static_cast<uint32_t>(vt - p->tokens.data());
                    vir::parse_value_define(p, vt, 2, cb);
                } else if (p->blocks.size() != before) {
                    vir::parse_value_define(p, vt, 1, before);
                }
                continue;
            }
            if (t->kind != vir::VirParseTokenId)
                VIR_PARSE_ERROR(p, t,
                                "expected a block, an instruction or `}`");
            if (vir::parse_token_is_punctuation(t1, ':') &&
                t2->kind == vir::VirParseTokenId &&
                vir::parse_token_is_punctuation(t3, '=') &&
                vir::parse_token_type(t2) == vir::Type::Void)
                VIR_PARSE_ERROR(
                    p, t2, "expected a type (i32, i64, f32, f64, ptr, multi)");
            if (!vir::opcode_find(
                    t->string,
                    static_cast<size_t>(memchr(t->string, '.', t->len)
                                            ? static_cast<const char *>(memchr(
                                                  t->string, '.', t->len)) -
                                                  t->string
                                            : t->len)) &&
                t->string[0] == 'b' &&
                (t1->kind == vir::VirParseTokenNl ||
                 t1->kind == vir::VirParseTokenEof))
                VIR_PARSE_ERROR(p, t1, "expected `:` after the block name");
            vir::parse_insn(p, vir::Type::Void);
            if (!p->constant_definitions.empty() &&
                p->constant_definitions[p->constant_definitions.size() - 1]
                        .name == ~0u)
                VIR_PARSE_ERROR(p, t,
                                "a constant needs a name (vN:type = ...)");
        }
    }
    p->in_function = false;
    if (!p->in_function) {
        if (p->function.block_count >= 1)
            vir::function_save(p->unit, &p->function, sym);
    }
}

static void parse_state_free(vir::ParseState *p)
{
    p->tokens.release();
    p->string_buffer.release();
    vir::parse_names_free(&p->signature_name);
    vir::parse_names_free(&p->asm_name);
    vir::parse_names_free(&p->values);
    vir::parse_names_free(&p->block_records);
    vir::parse_names_free(&p->slot_names);
    p->blocks.release();
    p->block_parameter_count.release();
    p->parsed_block.release();
    p->operands.release();
    p->fixups.release();
    p->switch_cases.release();
    p->constant_definitions.release();
    p->debug_values.release();
    p->signature_offset.release();
    p->scratch.release();
}

bool parse(vir::Unit *u, const char *src, size_t n, vir::ParseError *err)
{
    vir::ParseState p = {};
    vir::ParseToken *t = nullptr;

    p.source = src;
    p.unit = u;
    p.error_record = err;
    memset(err, 0, sizeof(*err));
    if (setjmp(p.join_block)) {
        vir::parse_state_free(&p);
        return false;
    }
    vir::parse_tokens_lex(&p, src, n);
    while (vir::parse_token_current(&p)->kind == vir::VirParseTokenNl)
        p.position++;
    vir::parse_keyword_expect(&p, "vir");
    u->version = 0;
    {
        vir::ParseToken *vt = vir::parse_token_current(&p);
        uint64_t v = vir::parse_integer_expect(&p, false, nullptr);

        if (v > 0xffff)
            VIR_PARSE_ERROR(&p, vt, "version out of range");
        u->version = static_cast<uint32_t>(v);
    }
    vir::parse_newline_expect(&p);
    vir::parse_keyword_expect(&p, "target");
    {
        vir::ParseToken *a = vir::parse_token_current(&p), *b = a;
        vir::Target tg = vir::Target::None;

        while (b->kind != vir::VirParseTokenNl &&
               b->kind != vir::VirParseTokenEof)
            b++;
        if (b == a)
            VIR_PARSE_ERROR(&p, a, "expected a target");
        for (uint32_t i = 1; i < vir::target_count; i++) {
            const char *nm_ = vir::target_name(static_cast<vir::Target>(i));
            auto l =
                static_cast<size_t>((b - 1)->string + (b - 1)->len - a->string);

            if (strlen(nm_) == l && !memcmp(nm_, a->string, l))
                tg = static_cast<vir::Target>(i);
        }
        if (tg == vir::Target::None)
            VIR_PARSE_ERROR(
                &p, a,
                "unknown target (x86_64-linux, arm64-linux, arm64-darwin, "
                "arm64-windows)");
        u->target = tg;
        p.position = static_cast<uint32_t>(b - p.tokens.data());
    }
    vir::parse_newline_expect(&p);
    for (;;) {
        t = vir::parse_token_current(&p);
        if (t->kind == vir::VirParseTokenNl) {
            p.position++;
            continue;
        }
        if (t->kind == vir::VirParseTokenEof)
            break;
        if (t->kind != vir::VirParseTokenId)
            VIR_PARSE_ERROR(
                &p, t,
                "expected a declaration (sig, asm, data, tdata, extern, func)");
        if (vir::parse_token_is_identifier(t, "sig")) {
            vir::parse_signature_declaration(&p);
        } else if (vir::parse_token_is_identifier(t, "asm")) {
            vir::parse_asm_declaration(&p);
        } else if (vir::parse_token_is_identifier(t, "data") ||
                   vir::parse_token_is_identifier(t, "tdata")) {
            vir::parse_data_declaration(&p);
        } else if (vir::parse_token_is_identifier(t, "extern")) {
            vir::ParseToken *s = nullptr;

            p.position++;
            s = vir::parse_token_kind_expect(&p, vir::VirParseTokenSym,
                                             "a symbol (@name)");
            vir::parse_symbol_define(&p, s, vir::SymbolKind::Extern);
            vir::parse_newline_expect(&p);
        } else if (vir::parse_token_is_identifier(t, "func")) {
            vir::parse_function(&p);
        } else {
            VIR_PARSE_ERROR(&p, t, "unknown declaration `%.*s`", (int)t->len,
                            t->string);
        }
    }
    for (const auto &symbol : u->symbols)
        if (symbol.kind == vir::SymbolKind::Undeclared)
            vir::parse_error_at(&p, symbol.line, symbol.column,
                                "undeclared symbol @%s", symbol.name);
    vir::parse_state_free(&p);
    return true;
}

} // namespace vir
