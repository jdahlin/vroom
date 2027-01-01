/*
 * The WebAssembly assembler: LLVM's wasm `.s` text to the model of was.h,
 * which platform/wasm/wasm.cpp lays out and writes as an object.
 *
 * This file reads statements (labels, directives, assignments) and keeps what
 * LLVM MC's observable order depends on: the order sections are first
 * switched to and the order symbols are registered in.  Instructions are
 * instructions.cpp.  An operand that names a symbol leaves a fixed-width
 * field and a fixup, as MC does (a relocatable LEB128 is always 5 or 10
 * bytes).
 */
#include <algorithm>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/bytes.h"
#include "common/leb128.h"
#include "port/fd.h"
#include "port/file.h"
#include "was.h"

namespace wasm
{

/* ---------------- errors, names ---------------- */

bool error(Module *m, const char *fmt, ...)
{
    if (m->failed)
        return false;
    m->failed = true;
    if (!m->error_capacity)
        return false;
    int used = 0;
    if (m->line)
        used = snprintf(m->error, m->error_capacity, "line %u: ", m->line);
    if (used < 0 || static_cast<size_t>(used) >= m->error_capacity)
        used = 0;
    va_list ap{};
    va_start(ap, fmt);
    vsnprintf(m->error + used, m->error_capacity - static_cast<size_t>(used),
              fmt, ap);
    va_end(ap);
    return false;
}

Name name_copy(Module *m, const char *text, size_t length)
{
    auto *copy = static_cast<char *>(m->memory.allocate(length + 1));
    if (length)
        memcpy(copy, text, length);
    copy[length] = 0;
    return {.text = copy, .length = static_cast<uint32_t>(length)};
}

static bool name_is(Name name, const char *text)
{
    size_t n = strlen(text);
    return name.length == n && !memcmp(name.text, text, n);
}

static bool name_starts_with(Name name, const char *text)
{
    size_t n = strlen(text);
    return name.length >= n && !memcmp(name.text, text, n);
}

/* ---------------- symbols, signatures, sections ---------------- */

static uint32_t symbol_add(Module *m, Name name)
{
    Symbol s = {};
    s.name = name;
    s.kind = SymbolKind::None;
    s.temporary = name_starts_with(name, ".L");
    s.signature = none;
    s.section = none;
    s.symbol_index = none;
    s.wasm_index = none;
    s.line = m->line;
    m->symbols.push_back(s);
    return m->symbols.size() - 1;
}

uint32_t symbol_get(Module *m, const char *text, size_t length)
{
    common::StringKey key =
        common::string_key(text, static_cast<uint32_t>(length));
    if (auto known = m->symbol_index.find(key); known != m->symbol_index.end())
        return known->second;
    Name name = name_copy(m, text, length);
    uint32_t index = symbol_add(m, name);
    m->symbol_index.try_emplace(common::string_key(name.text, name.length),
                                index);
    return index;
}

void symbol_register(Module *m, uint32_t symbol)
{
    if (m->symbols[symbol].registered)
        return;
    m->symbols[symbol].registered = true;
    m->registered.push_back(symbol);
}

uint32_t type_symbol_make(Module *m, uint32_t signature)
{
    uint32_t index = symbol_add(m, {.text = "", .length = 0});
    Symbol *s = &m->symbols[index];
    s->kind = SymbolKind::Function;
    s->temporary = true;
    s->signature = signature;
    symbol_register(m, index);
    return index;
}

uint32_t signature_intern(Module *m, const uint8_t *params, uint32_t nparams,
                          const uint8_t *results, uint32_t nresults)
{
    for (uint32_t i = 0; i < m->signatures.size(); i++) {
        const Signature &s = m->signatures[i];
        if (s.params != nparams || s.results != nresults)
            continue;
        const uint8_t *types = m->signature_types.data() + s.at;
        if ((!nparams || !memcmp(types, params, nparams)) &&
            (!nresults || !memcmp(types + nparams, results, nresults)))
            return i;
    }
    Signature s = {.at = m->signature_types.size(),
                   .params = nparams,
                   .results = nresults};
    for (uint32_t i = 0; i < nparams; i++)
        m->signature_types.push_back(params[i]);
    for (uint32_t i = 0; i < nresults; i++)
        m->signature_types.push_back(results[i]);
    m->signatures.push_back(s);
    return m->signatures.size() - 1;
}

/* MC's kinds by name (WasmAsmParser::parseSectionDirective) */
static SectionKind section_kind_of(Name name)
{
    if (name_starts_with(name, ".text"))
        return SectionKind::Text;
    if (name_starts_with(name, ".custom_section") ||
        name_starts_with(name, ".debug_"))
        return SectionKind::Metadata;
    return SectionKind::Data;
}

uint32_t section_get(Module *m, Name name, SectionKind kind, uint32_t flags,
                     uint32_t group)
{
    /* a section is its name and its group */
    common::Buffer key_text = {};
    common::buffer_append(&key_text, name.text, name.length);
    common::buffer_append(&key_text, "", 1);
    if (group != none)
        common::buffer_append(&key_text, m->symbols[group].name.text,
                              m->symbols[group].name.length);
    common::StringKey key =
        common::string_key(key_text.p, static_cast<uint32_t>(key_text.n));
    if (auto known = m->section_index.find(key);
        known != m->section_index.end()) {
        common::buffer_release(&key_text);
        return known->second;
    }
    Name kept = name_copy(m, key_text.p, key_text.n);
    common::buffer_release(&key_text);
    Section s = {};
    s.name = name_copy(m, name.text, name.length);
    s.kind = kind;
    s.segment_flags = flags;
    s.group = group;
    s.alignment = 1;
    s.function = none;
    s.init_array = name_starts_with(name, ".init_array");
    /* its begin symbol: the name and a number (MC's createRenamableSymbol) */
    common::Buffer begin = {};
    for (uint32_t suffix = 0;; suffix++) {
        begin.n = 0;
        common::buffer_format_append(
            &begin, "%.*s%u", static_cast<int>(name.length), name.text, suffix);
        common::StringKey begin_key =
            common::string_key(begin.p, static_cast<uint32_t>(begin.n));
        if (!m->symbol_index.contains(begin_key))
            break;
    }
    s.begin_symbol = symbol_get(m, begin.p, begin.n);
    common::buffer_release(&begin);
    uint32_t index = m->sections.size();
    Symbol *b = &m->symbols[s.begin_symbol];
    b->kind = SymbolKind::Section;
    b->temporary = false;
    b->defined = true;
    b->section = index;
    m->sections.push_back(s);
    m->section_index.try_emplace(common::string_key(kept.text, kept.length),
                                 index);
    return index;
}

static void section_switch(Parser *parser, uint32_t section)
{
    parser->section = section;
    /* (MCWasmStreamer::changeSection registers the group, then
       MCStreamer::switchSection the begin symbol) */
    if (parser->m->sections[section].group != none)
        symbol_register(parser->m, parser->m->sections[section].group);
    symbol_register(parser->m, parser->m->sections[section].begin_symbol);
}

Section *section_current(Parser *parser)
{
    return &parser->m->sections[parser->section];
}

/* ---------------- output ---------------- */

/* The last .loc becomes a row where the next bytes or label are
   (MCDwarfLineEntry::make). */
static void loc_flush(Parser *parser)
{
    if (parser->loc_pending) {
        Section *s = section_current(parser);
        parser->loc_pending = false;
        parser->loc.section = parser->section;
        parser->loc.offset = static_cast<uint32_t>(s->bytes.n);
        parser->loc.pieces_before = s->pieces.size();
        parser->m->line_rows.push_back(parser->loc);
    }
}

void bytes_emit(Parser *parser, const void *bytes, size_t n)
{
    loc_flush(parser);
    common::buffer_append(&section_current(parser)->bytes, bytes, n);
}

void byte_emit(Parser *parser, uint8_t byte)
{
    bytes_emit(parser, &byte, 1);
}

void uleb_emit(Parser *parser, uint64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_unsigned_store(scratch.data(), value);
    bytes_emit(parser, scratch.data(), n);
}

void sleb_emit(Parser *parser, int64_t value)
{
    std::array<uint8_t, 10> scratch = {};
    size_t n = common::leb128_signed_store(scratch.data(), value);
    bytes_emit(parser, scratch.data(), n);
}

static uint32_t fixup_size(FixupKind kind)
{
    switch (kind) {
    case FixupKind::Uleb32:
    case FixupKind::Sleb32:
        return 5;
    case FixupKind::Uleb64:
    case FixupKind::Sleb64:
        return 10;
    case FixupKind::Data1:
        return 1;
    case FixupKind::Data2:
        return 2;
    case FixupKind::Data4:
        return 4;
    case FixupKind::Data8:
        return 8;
    }
    return 0;
}

void fixup_emit(Parser *parser, FixupKind kind, const Expression &value)
{
    Module *m = parser->m;
    Section *s = section_current(parser);
    if (value.a != none)
        symbol_register(m, value.a);
    if (value.b != none)
        symbol_register(m, value.b);
    Fixup f = {.offset = static_cast<uint32_t>(s->bytes.n),
               .pieces_before = s->pieces.size(),
               .kind = kind,
               .value = value,
               .line = m->line};
    s->fixups.push_back(f);
    /* a LEB's place holds a padded zero until the relocation's value */
    std::array<uint8_t, 10> bytes = {};
    uint32_t size = fixup_size(kind);
    if (kind == FixupKind::Uleb32 || kind == FixupKind::Sleb32 ||
        kind == FixupKind::Uleb64 || kind == FixupKind::Sleb64)
        for (uint32_t i = 0; i + 1 < size; i++)
            bytes[i] = 0x80;
    bytes_emit(parser, bytes.data(), size);
}

void locals_ensure(Parser *parser)
{
    if (!parser->locals_pending)
        return;
    parser->locals_pending = false;
    uleb_emit(parser, 0);
}

/* ---------------- lexing ---------------- */

void space_skip(Cursor *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\r'))
        c->p++;
}

bool at_end(Cursor *c)
{
    space_skip(c);
    return c->p >= c->end || *c->p == '#' || *c->p == '\n';
}

bool accept(Cursor *c, char ch)
{
    space_skip(c);
    if (c->p < c->end && *c->p == ch) {
        c->p++;
        return true;
    }
    return false;
}

static bool is_identifier_start(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' ||
           ch == '.' || ch == '$';
}

static bool is_identifier_char(char ch)
{
    return is_identifier_start(ch) || (ch >= '0' && ch <= '9');
}

static int hex_digit(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

/* a "..." literal at the cursor, its escapes decoded, into out */
static bool string_parse(Module *m, Cursor *c, common::Buffer *out)
{
    space_skip(c);
    if (c->p >= c->end || *c->p != '"')
        return error(m, "expected a string");
    c->p++;
    while (c->p < c->end && *c->p != '"' && *c->p != '\n') {
        char ch = *c->p++;
        if (ch != '\\') {
            common::buffer_append(out, &ch, 1);
            continue;
        }
        if (c->p >= c->end)
            break;
        ch = *c->p++;
        if (ch >= '0' && ch <= '7') {
            int value = ch - '0';
            for (int i = 0;
                 i < 2 && c->p < c->end && *c->p >= '0' && *c->p <= '7'; i++)
                value = value * 8 + (*c->p++ - '0');
            ch = static_cast<char>(value);
        } else if (ch == 'x' || ch == 'X') {
            int value = 0;
            while (c->p < c->end && hex_digit(*c->p) >= 0)
                value = value * 16 + hex_digit(*c->p++);
            ch = static_cast<char>(value);
        } else if (ch == 'n') {
            ch = '\n';
        } else if (ch == 't') {
            ch = '\t';
        } else if (ch == 'r') {
            ch = '\r';
        } else if (ch == 'b') {
            ch = '\b';
        } else if (ch == 'f') {
            ch = '\f';
        }
        common::buffer_append(out, &ch, 1);
    }
    if (c->p >= c->end || *c->p != '"')
        return error(m, "unterminated string");
    c->p++;
    return true;
}

bool identifier_parse(Cursor *c, Name *name)
{
    space_skip(c);
    if (c->p < c->end && *c->p == '"') {
        /* a quoted name: the bytes between the quotes (names have no escapes
           that clang writes) */
        const char *start = c->p + 1;
        const char *q = start;
        while (q < c->end && *q != '"' && *q != '\n')
            q++;
        if (q >= c->end || *q != '"')
            return false;
        *name = {.text = start, .length = static_cast<uint32_t>(q - start)};
        c->p = q + 1;
        return true;
    }
    if (c->p >= c->end || !is_identifier_start(*c->p))
        return false;
    const char *start = c->p;
    while (c->p < c->end && is_identifier_char(*c->p))
        c->p++;
    *name = {.text = start, .length = static_cast<uint32_t>(c->p - start)};
    return true;
}

bool integer_parse(Module *m, Cursor *c, int64_t *value)
{
    space_skip(c);
    const char *p = c->p;
    if (p >= c->end || *p < '0' || *p > '9')
        return error(m, "expected a number");
    uint64_t v = 0;
    unsigned base = 10;
    if (*p == '0' && p + 1 < c->end && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    } else if (*p == '0' && p + 1 < c->end && (p[1] == 'b' || p[1] == 'B') &&
               p + 2 < c->end && (p[2] == '0' || p[2] == '1')) {
        base = 2;
        p += 2;
    } else if (*p == '0') {
        base = 8;
    }
    const char *digits = p;
    while (p < c->end) {
        int d = hex_digit(*p);
        if (d < 0 || static_cast<unsigned>(d) >= base)
            break;
        v = v * base + static_cast<unsigned>(d);
        p++;
    }
    if (p == digits && base != 8)
        return error(m, "expected digits");
    c->p = p;
    *value = static_cast<int64_t>(v);
    return true;
}

bool value_type_parse(Name name, uint8_t *type)
{
    struct Row {
        const char *text;
        uint8_t type;
    };
    static const std::array<Row, 9> rows = {{
        {.text = "i32", .type = type_i32},
        {.text = "i64", .type = type_i64},
        {.text = "f32", .type = type_f32},
        {.text = "f64", .type = type_f64},
        {.text = "v128", .type = type_v128},
        {.text = "funcref", .type = type_funcref},
        {.text = "externref", .type = type_externref},
        {.text = "exnref", .type = type_exnref},
        {.text = "func", .type = type_funcref},
    }};
    return std::ranges::any_of(rows, [&](const Row &row) {
        if (!name_is(name, row.text))
            return false;
        *type = row.type;
        return true;
    });
}

/* `T, T, ...` up to the closing parenthesis, appended to types */
static bool type_list_parse(Module *m, Cursor *c,
                            common::vector<uint8_t> *types)
{
    if (!accept(c, '('))
        return error(m, "expected '(' in a signature");
    while (!accept(c, ')')) {
        Name name = {};
        uint8_t type = 0;
        if (!identifier_parse(c, &name) || !value_type_parse(name, &type))
            return error(m, "expected a value type");
        types->push_back(type);
        if (!accept(c, ',')) {
            if (!accept(c, ')'))
                return error(m, "expected ',' or ')' in a signature");
            break;
        }
    }
    return true;
}

bool signature_parse(Module *m, Cursor *c, uint32_t *signature)
{
    common::vector<uint8_t> params = {};
    common::vector<uint8_t> results = {};
    bool ok = type_list_parse(m, c, &params);
    if (ok && !(accept(c, '-') && accept(c, '>')))
        ok = error(m, "expected '->' in a signature");
    ok = ok && type_list_parse(m, c, &results);
    if (ok)
        *signature = signature_intern(m, params.data(), params.size(),
                                      results.data(), results.size());
    params.release();
    results.release();
    return ok;
}

/* ---------------- expressions ---------------- */

static bool modifier_parse(Module *m, Cursor *c, Expression *e)
{
    while (c->p < c->end && *c->p == '@') {
        c->p++;
        Name name = {};
        if (!identifier_parse(c, &name))
            return error(m, "expected a relocation specifier after '@'");
        if (name_is(name, "GOT"))
            e->modifier = static_cast<uint8_t>(Modifier::Got);
        else if (name_is(name, "TLS") &&
                 e->modifier == static_cast<uint8_t>(Modifier::Got))
            e->modifier = static_cast<uint8_t>(Modifier::GotTls);
        else if (name_is(name, "TBREL"))
            e->modifier = static_cast<uint8_t>(Modifier::Tbrel);
        else if (name_is(name, "TLSREL"))
            e->modifier = static_cast<uint8_t>(Modifier::Tlsrel);
        else if (name_is(name, "MBREL"))
            e->modifier = static_cast<uint8_t>(Modifier::Mbrel);
        else if (name_is(name, "TYPEINDEX"))
            e->modifier = static_cast<uint8_t>(Modifier::Typeindex);
        else if (name_is(name, "FUNCINDEX"))
            e->modifier = static_cast<uint8_t>(Modifier::Funcindex);
        else
            return error(m, "unknown relocation specifier '@%.*s'",
                         static_cast<int>(name.length), name.text);
    }
    return true;
}

static bool expression_binary(Module *m, Cursor *c, Expression *e, int level);

static bool expression_primary(Module *m, Cursor *c, Expression *e)
{
    space_skip(c);
    *e = {};
    if (c->p >= c->end)
        return error(m, "expected an expression");
    char ch = *c->p;
    if (ch == '(') {
        c->p++;
        if (!expression_binary(m, c, e, 0))
            return false;
        if (!accept(c, ')'))
            return error(m, "expected ')'");
        return true;
    }
    if (ch == '-' || ch == '+' || ch == '~') {
        c->p++;
        if (!expression_primary(m, c, e))
            return false;
        if (ch == '+')
            return true;
        if (e->a != none || e->b != none)
            return error(m, "a symbol cannot be negated");
        if (ch == '-')
            e->constant =
                static_cast<int64_t>(0 - static_cast<uint64_t>(e->constant));
        else
            e->constant = ~e->constant;
        return true;
    }
    if (ch >= '0' && ch <= '9')
        return integer_parse(m, c, &e->constant);
    if (ch == '\'' && c->p + 2 < c->end && c->p[2] == '\'') {
        e->constant = static_cast<unsigned char>(c->p[1]);
        c->p += 3;
        return true;
    }
    Name name = {};
    if (!identifier_parse(c, &name))
        return error(m, "expected an expression");
    e->a = symbol_get(m, name.text, name.length);
    return modifier_parse(m, c, e);
}

/* 0: + -   1: | ^ &   2: * / % << >>   (gas' precedences, as MC's) */
static int operator_level(Cursor *c, char *op)
{
    space_skip(c);
    if (c->p >= c->end)
        return -1;
    char ch = *c->p;
    *op = ch;
    if (ch == '+' || ch == '-')
        return 0;
    if (ch == '|' || ch == '^' || ch == '&')
        return 1;
    if (ch == '*' || ch == '/' || ch == '%')
        return 2;
    if ((ch == '<' || ch == '>') && c->p + 1 < c->end && c->p[1] == ch)
        return 2;
    return -1;
}

static bool expression_combine(Module *m, Expression *left, char op,
                               const Expression &right)
{
    bool left_symbolic = left->a != none || left->b != none;
    bool right_symbolic = right.a != none || right.b != none;
    auto l = static_cast<uint64_t>(left->constant);
    auto r = static_cast<uint64_t>(right.constant);
    if (op == '+') {
        if (right.a != none) {
            if (left->a != none)
                return error(m, "an expression adds two symbols");
            left->a = right.a;
            left->modifier = right.modifier;
        }
        if (right.b != none) {
            if (left->b != none)
                return error(m, "an expression subtracts two symbols");
            left->b = right.b;
        }
        left->constant = static_cast<int64_t>(l + r);
        return true;
    }
    if (op == '-') {
        if (right.a != none) {
            if (left->b != none)
                return error(m, "an expression subtracts two symbols");
            left->b = right.a;
        }
        if (right.b != none) {
            if (left->a != none)
                return error(m, "an expression adds two symbols");
            left->a = right.b;
        }
        left->constant = static_cast<int64_t>(l - r);
        return true;
    }
    if (left_symbolic || right_symbolic)
        return error(m, "operator '%c' needs constants", op);
    switch (op) {
    case '|':
        left->constant = static_cast<int64_t>(l | r);
        break;
    case '^':
        left->constant = static_cast<int64_t>(l ^ r);
        break;
    case '&':
        left->constant = static_cast<int64_t>(l & r);
        break;
    case '*':
        left->constant = static_cast<int64_t>(l * r);
        break;
    case '/':
    case '%':
        if (!r || (left->constant == INT64_MIN && right.constant == -1))
            return error(m, "division by zero in an expression");
        if (op == '/')
            left->constant /= right.constant;
        else
            left->constant %= right.constant;
        break;
    case '<':
        left->constant = 0;
        if (r < 64)
            left->constant = static_cast<int64_t>(l << r);
        break;
    default:
        left->constant = 0;
        if (r < 64)
            left->constant = static_cast<int64_t>(l >> r);
        break;
    }
    return true;
}

static bool expression_binary(Module *m, Cursor *c, Expression *e, int level)
{
    if (level > 2)
        return expression_primary(m, c, e);
    if (!expression_binary(m, c, e, level + 1))
        return false;
    for (;;) {
        char op = 0;
        if (operator_level(c, &op) != level)
            return true;
        c->p++;
        if (op == '<' || op == '>')
            c->p++;
        Expression right = {};
        if (!expression_binary(m, c, &right, level + 1) ||
            !expression_combine(m, e, op, right))
            return false;
    }
}

bool expression_parse(Module *m, Cursor *c, Expression *e)
{
    return expression_binary(m, c, e, 0);
}

/* ---------------- directives ---------------- */

static bool statement_end(Module *m, Cursor *c)
{
    if (!at_end(c))
        return error(m, "unexpected text at the end of a statement: '%.*s'",
                     static_cast<int>(std::min<ptrdiff_t>(c->end - c->p, 20)),
                     c->p);
    return true;
}

static bool symbol_operand(Module *m, Cursor *c, uint32_t *symbol)
{
    Name name = {};
    if (!identifier_parse(c, &name))
        return error(m, "expected a symbol name");
    *symbol = symbol_get(m, name.text, name.length);
    return true;
}

/* .int8 and its kin: values of `size` bytes */
static bool data_values(Parser *parser, Cursor *c, uint32_t size)
{
    Module *m = parser->m;
    if (at_end(c))
        return true;
    do {
        Expression e = {};
        if (!expression_parse(m, c, &e))
            return false;
        if (e.a == none && e.b == none) {
            auto v = static_cast<uint64_t>(e.constant);
            std::array<uint8_t, 8> bytes = {};
            common::bytes_store(bytes.data(), v, static_cast<int>(size));
            bytes_emit(parser, bytes.data(), size);
            continue;
        }
        FixupKind kind = FixupKind::Data1;
        if (size == 2)
            kind = FixupKind::Data2;
        else if (size == 4)
            kind = FixupKind::Data4;
        else if (size == 8)
            kind = FixupKind::Data8;
        fixup_emit(parser, kind, e);
    } while (accept(c, ','));
    return statement_end(m, c);
}

static bool data_strings(Parser *parser, Cursor *c, bool terminated)
{
    Module *m = parser->m;
    common::Buffer text = {};
    bool ok = true;
    do {
        text.n = 0;
        ok = string_parse(m, c, &text);
        if (!ok)
            break;
        /* (an empty string has no storage: the terminator is its own) */
        bytes_emit(parser, text.p, text.n);
        if (terminated)
            bytes_emit(parser, "", 1);
        /* (adjacent literals of one statement are one string) */
    } while (accept(c, ','));
    common::buffer_release(&text);
    return ok && statement_end(m, c);
}

/* .incbin "FILE"[, SKIP[, COUNT]] */
static bool data_file(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    common::Buffer path = {};
    int64_t skip = 0;
    int64_t count = -1;
    bool ok = string_parse(m, c, &path);
    common::buffer_append(&path, "", 1);
    if (ok && accept(c, ','))
        ok = integer_parse(m, c, &skip) &&
             (!accept(c, ',') || integer_parse(m, c, &count));
    if (ok) {
        port::Directory directory;
        port::Dir from = port::CURRENT_DIR;
        if (m->options.directory) {
            directory = port::Directory(m->options.directory);
            from = directory.dir();
        }
        port::FileMapping file = {};
        if (skip < 0) {
            ok = error(m, "skip is negative");
        } else if (!port::file_map_at(from, path.p, &file)) {
            ok = error(m, "Could not find incbin file '%s'", path.p);
        } else {
            const size_t start = std::min(static_cast<size_t>(skip), file.n);
            size_t size = file.n - start;
            if (count >= 0)
                size = std::min(static_cast<size_t>(count), size);
            bytes_emit(parser, file.p + start, size);
            port::file_unmap(&file);
        }
    }
    common::buffer_release(&path);
    return ok && statement_end(m, c);
}

static bool data_leb(Parser *parser, Cursor *c, bool is_signed)
{
    Module *m = parser->m;
    do {
        Expression e = {};
        if (!expression_parse(m, c, &e))
            return false;
        if (e.a == none && e.b == none) {
            if (is_signed)
                sleb_emit(parser, e.constant);
            else
                uleb_emit(parser, static_cast<uint64_t>(e.constant));
            continue;
        }
        Section *s = section_current(parser);
        symbol_register(m, e.a);
        if (e.b != none)
            symbol_register(m, e.b);
        Piece piece = {};
        piece.at = static_cast<uint32_t>(s->bytes.n);
        piece.kind = PieceKind::Uleb;
        if (is_signed)
            piece.kind = PieceKind::Sleb;
        piece.value = e;
        piece.size = 1;
        piece.line = m->line;
        s->pieces.push_back(piece);
    } while (accept(c, ','));
    return statement_end(m, c);
}

/* .p2align N[, fill[, max]] and the byte forms */
static bool data_align(Parser *parser, Cursor *c, bool power_of_two)
{
    Module *m = parser->m;
    Expression amount = {};
    Expression fill = {};
    Expression max = {};
    if (!expression_parse(m, c, &amount))
        return false;
    if (accept(c, ',')) {
        space_skip(c);
        if (c->p < c->end && *c->p != ',' && !expression_parse(m, c, &fill))
            return false;
        if (accept(c, ',') && !expression_parse(m, c, &max))
            return false;
    }
    if (amount.a != none || fill.a != none || max.a != none)
        return error(m, "an alignment needs constants");
    auto alignment = static_cast<uint64_t>(amount.constant);
    if (power_of_two) {
        if (alignment > 31)
            return error(m, "invalid alignment");
        alignment = uint64_t{1} << alignment;
    }
    if (!alignment)
        alignment = 1;
    if (alignment > (uint64_t{1} << 31) || (alignment & (alignment - 1)))
        return error(m, "an alignment must be a power of 2");
    Section *s = section_current(parser);
    s->alignment = std::max(s->alignment, static_cast<uint32_t>(alignment));
    Piece piece = {};
    piece.at = static_cast<uint32_t>(s->bytes.n);
    piece.kind = PieceKind::Align;
    piece.fill = static_cast<uint8_t>(fill.constant);
    piece.alignment = static_cast<uint32_t>(alignment);
    piece.max_bytes = static_cast<uint32_t>(max.constant);
    piece.line = m->line;
    s->pieces.push_back(piece);
    return statement_end(m, c);
}

/* .zero N[, fill], .skip, .space; .fill count[, size[, value]] */
static bool data_fill(Parser *parser, Cursor *c, bool sized)
{
    Module *m = parser->m;
    Expression count = {};
    Expression size = {};
    Expression value = {};
    size.constant = 1;
    if (!expression_parse(m, c, &count))
        return false;
    if (sized && accept(c, ',')) {
        if (!expression_parse(m, c, &size))
            return false;
    }
    if (accept(c, ',') && !expression_parse(m, c, &value))
        return false;
    if (count.a != none || size.a != none || value.a != none)
        return error(m, "a fill needs constants");
    if (count.constant < 0 || count.constant > (int64_t{1} << 30) ||
        size.constant < 0 || size.constant > 8)
        return error(m, "invalid fill");
    std::array<uint8_t, 8> bytes = {};
    common::bytes_store(bytes.data(), static_cast<uint64_t>(value.constant), 8);
    for (int64_t i = 0; i < count.constant; i++)
        bytes_emit(parser, bytes.data(), static_cast<size_t>(size.constant));
    return statement_end(m, c);
}

/* .section NAME,"FLAGS",@[,GROUP,comdat] */
static bool directive_section(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    Name name = {};
    if (!identifier_parse(c, &name))
        return error(m, "expected a section name");
    uint32_t flags = 0;
    bool passive = false;
    bool grouped = false;
    uint32_t group = none;
    if (accept(c, ',')) {
        common::Buffer text = {};
        bool ok = string_parse(m, c, &text);
        for (size_t i = 0; ok && i < text.n; i++) {
            switch (text.p[i]) {
            case 'p':
                passive = true;
                break;
            case 'G':
                grouped = true;
                break;
            case 'T':
                flags |= segment_tls;
                break;
            case 'S':
                flags |= segment_strings;
                break;
            case 'R':
                flags |= segment_retain;
                break;
            default:
                ok = error(m, "unknown section flag '%c'", text.p[i]);
            }
        }
        common::buffer_release(&text);
        if (!ok)
            return false;
        if (!accept(c, ',') || !accept(c, '@'))
            return error(m, "expected ',@' after the section flags");
        /* (the type after '@' is not used) */
        Name type = {};
        identifier_parse(c, &type);
        if (grouped) {
            Name group_name = {};
            Name comdat = {};
            if (!accept(c, ',') || !identifier_parse(c, &group_name) ||
                !accept(c, ',') || !identifier_parse(c, &comdat) ||
                !name_is(comdat, "comdat"))
                return error(m, "expected ',GROUP,comdat'");
            group = symbol_get(m, group_name.text, group_name.length);
            m->symbols[group].comdat = true;
        }
    }
    if (!statement_end(m, c))
        return false;
    SectionKind kind = section_kind_of(name);
    uint32_t index = section_get(m, name, kind, flags, group);
    Section *s = &m->sections[index];
    if (s->segment_flags != flags)
        return error(m, "changed section flags for %.*s",
                     static_cast<int>(name.length), name.text);
    if (passive) {
        if (kind != SectionKind::Data)
            return error(m, "only data sections can be passive");
        s->passive = true;
    }
    section_switch(parser, index);
    return true;
}

static bool directive_type(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    Name type = {};
    if (!symbol_operand(m, c, &symbol))
        return false;
    if (!accept(c, ',') || !(accept(c, '@') || accept(c, '%')) ||
        !identifier_parse(c, &type))
        return error(m, "expected ',@TYPE'");
    Symbol *s = &m->symbols[symbol];
    if (name_is(type, "function")) {
        s->kind = SymbolKind::Function;
        if (section_current(parser)->group != none)
            s->comdat = true;
    } else if (name_is(type, "global")) {
        s->kind = SymbolKind::Global;
    } else if (name_is(type, "object")) {
        s->kind = SymbolKind::Data;
    } else {
        return error(m, "unknown symbol type '%.*s'",
                     static_cast<int>(type.length), type.text);
    }
    return statement_end(m, c);
}

/* .globl and the other attribute directives: a list of symbols */
enum class Attribute : uint8_t { Global, Weak, Hidden, NoStrip, Tls, None };

static bool directive_attribute(Parser *parser, Cursor *c, Attribute attribute)
{
    Module *m = parser->m;
    do {
        uint32_t symbol = 0;
        if (!symbol_operand(m, c, &symbol))
            return false;
        symbol_register(m, symbol);
        Symbol *s = &m->symbols[symbol];
        switch (attribute) {
        case Attribute::Global:
            s->external = true;
            break;
        case Attribute::Weak:
            s->weak = true;
            s->external = true;
            break;
        case Attribute::Hidden:
            s->hidden = true;
            break;
        case Attribute::NoStrip:
            s->no_strip = true;
            break;
        case Attribute::Tls:
            s->tls = true;
            break;
        case Attribute::None:
            break;
        }
    } while (accept(c, ','));
    return statement_end(m, c);
}

/* .functype SYMBOL (T, ...) -> (T, ...) */
static bool directive_functype(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    uint32_t signature = 0;
    if (!symbol_operand(m, c, &symbol) || !signature_parse(m, c, &signature))
        return false;
    Symbol *s = &m->symbols[symbol];
    if (s->defined && m->sections[s->section].kind == SectionKind::Text &&
        s->offset == 0 && parser->function != symbol &&
        s->section == parser->section &&
        section_current(parser)->bytes.n == 0) {
        /* the function's body starts here */
        parser->function = symbol;
        parser->locals_pending = true;
    }
    s->signature = signature;
    s->kind = SymbolKind::Function;
    return statement_end(m, c);
}

/* .local T, ... */
static bool directive_local(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    common::vector<uint8_t> types = {};
    bool ok = true;
    do {
        Name name = {};
        uint8_t type = 0;
        if (!identifier_parse(c, &name) || !value_type_parse(name, &type)) {
            ok = error(m, "expected a value type");
            break;
        }
        types.push_back(type);
    } while (accept(c, ','));
    if (ok) {
        parser->locals_pending = false;
        uint32_t groups = 0;
        for (uint32_t i = 0; i < types.size(); i++)
            if (!i || types[i] != types[i - 1])
                groups++;
        uleb_emit(parser, groups);
        for (uint32_t i = 0; i < types.size();) {
            uint32_t j = i;
            while (j < types.size() && types[j] == types[i])
                j++;
            uleb_emit(parser, j - i);
            uleb_emit(parser, types[i]);
            i = j;
        }
    }
    types.release();
    return ok && statement_end(m, c);
}

/* .globaltype SYMBOL, T[, immutable] */
static bool directive_globaltype(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    Name name = {};
    uint8_t type = 0;
    if (!symbol_operand(m, c, &symbol) || !accept(c, ',') ||
        !identifier_parse(c, &name) || !value_type_parse(name, &type))
        return error(m, "expected '.globaltype SYMBOL, TYPE'");
    Symbol *s = &m->symbols[symbol];
    s->kind = SymbolKind::Global;
    s->value_type = type;
    s->global_mutable = true;
    if (accept(c, ',')) {
        Name mutability = {};
        if (!identifier_parse(c, &mutability))
            return error(m, "expected 'immutable'");
        if (name_is(mutability, "immutable"))
            s->global_mutable = false;
        else if (!name_is(mutability, "mutable"))
            return error(m, "expected 'immutable'");
    }
    return statement_end(m, c);
}

/* .tabletype SYMBOL, T[, MIN[, MAX]] */
static bool directive_tabletype(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    Name name = {};
    uint8_t type = 0;
    if (!symbol_operand(m, c, &symbol) || !accept(c, ',') ||
        !identifier_parse(c, &name) || !value_type_parse(name, &type))
        return error(m, "expected '.tabletype SYMBOL, TYPE'");
    Symbol *s = &m->symbols[symbol];
    s->kind = SymbolKind::Table;
    s->value_type = type;
    s->table_min = 0;
    s->table_has_max = false;
    if (accept(c, ',')) {
        int64_t v = 0;
        if (!integer_parse(m, c, &v))
            return false;
        s->table_min = static_cast<uint64_t>(v);
        if (accept(c, ',')) {
            if (!integer_parse(m, c, &v))
                return false;
            s->table_max = static_cast<uint64_t>(v);
            s->table_has_max = true;
        }
    }
    return statement_end(m, c);
}

/* .tagtype SYMBOL T, ... */
static bool directive_tagtype(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    if (!symbol_operand(m, c, &symbol))
        return false;
    common::vector<uint8_t> types = {};
    bool ok = true;
    while (ok && !at_end(c)) {
        Name name = {};
        uint8_t type = 0;
        if (!identifier_parse(c, &name) || !value_type_parse(name, &type)) {
            ok = error(m, "expected a value type");
            break;
        }
        types.push_back(type);
        if (!accept(c, ','))
            break;
    }
    if (ok) {
        Symbol *s = &m->symbols[symbol];
        s->kind = SymbolKind::Tag;
        s->signature =
            signature_intern(m, types.data(), types.size(), types.data(), 0);
    }
    types.release();
    return ok && statement_end(m, c);
}

/* .import_module, .import_name, .export_name: SYMBOL, NAME */
static bool directive_name(Parser *parser, Cursor *c, int which)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    Name name = {};
    if (!symbol_operand(m, c, &symbol) || !accept(c, ','))
        return error(m, "expected 'SYMBOL, NAME'");
    space_skip(c);
    if (c->p < c->end && *c->p == '"') {
        common::Buffer text = {};
        if (!string_parse(m, c, &text)) {
            common::buffer_release(&text);
            return false;
        }
        name = name_copy(m, text.p, text.n);
        common::buffer_release(&text);
    } else {
        Name raw = {};
        if (!identifier_parse(c, &raw))
            return error(m, "expected a name");
        name = name_copy(m, raw.text, raw.length);
    }
    Symbol *s = &m->symbols[symbol];
    if (which == 0)
        s->import_module = name;
    else if (which == 1)
        s->import_name = name;
    else
        s->export_name = name;
    return statement_end(m, c);
}

static bool directive_size(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    uint32_t symbol = 0;
    Expression e = {};
    if (!symbol_operand(m, c, &symbol) || !accept(c, ',') ||
        !expression_parse(m, c, &e))
        return error(m, "expected '.size SYMBOL, EXPRESSION'");
    m->symbols[symbol].size = e;
    m->symbols[symbol].has_size = true;
    return statement_end(m, c);
}

/* SYMBOL = EXPRESSION, .set SYMBOL, EXPRESSION */
static bool assignment(Parser *parser, uint32_t symbol, Cursor *c)
{
    Module *m = parser->m;
    Expression e = {};
    if (!expression_parse(m, c, &e))
        return false;
    Symbol *s = &m->symbols[symbol];
    if (s->defined && !s->variable)
        return error(m, "symbol '%.*s' is already defined",
                     static_cast<int>(s->name.length), s->name.text);
    symbol_register(m, symbol);
    if (e.a != none)
        symbol_register(m, e.a);
    if (e.b != none)
        symbol_register(m, e.b);
    s = &m->symbols[symbol];
    s->variable = true;
    s->alias = e;
    return statement_end(m, c);
}

/* .file N ["DIR"] "NAME" [md5 0x...] [source "..."]; .file "NAME" is no row */
static bool directive_file(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    space_skip(c);
    if (c->p < c->end && *c->p == '"')
        return true;
    int64_t number = 0;
    if (!integer_parse(m, c, &number))
        return false;
    if (number < 0 || number > 0xffffff)
        return error(m, "invalid file number");
    common::Buffer first = {};
    common::Buffer second = {};
    bool ok = string_parse(m, c, &first);
    bool two = false;
    space_skip(c);
    if (ok && c->p < c->end && *c->p == '"') {
        two = true;
        ok = string_parse(m, c, &second);
    }
    LineFile file = {};
    if (ok) {
        if (two) {
            file.directory_name = name_copy(m, first.p, first.n);
            file.name = name_copy(m, second.p, second.n);
        } else {
            file.directory_name = {.text = "", .length = 0};
            file.name = name_copy(m, first.p, first.n);
        }
        file.used = true;
    }
    common::buffer_release(&first);
    common::buffer_release(&second);
    while (ok && !at_end(c)) {
        Name word = {};
        if (!identifier_parse(c, &word)) {
            ok = error(m, "unexpected text in '.file'");
            break;
        }
        if (name_is(word, "md5")) {
            space_skip(c);
            if (c->end - c->p < 34 || c->p[0] != '0' || c->p[1] != 'x') {
                ok = error(m, "expected a 128-bit md5");
                break;
            }
            for (uint32_t i = 0; i < 16; i++) {
                int high = hex_digit(c->p[2 + 2 * i]);
                int low = hex_digit(c->p[3 + 2 * i]);
                if (high < 0 || low < 0) {
                    ok = error(m, "expected a 128-bit md5");
                    break;
                }
                file.md5[i] = static_cast<uint8_t>(high * 16 + low);
            }
            c->p += 34;
            file.has_md5 = true;
        } else if (name_is(word, "source")) {
            common::Buffer source = {};
            ok = string_parse(m, c, &source);
            if (ok) {
                file.source = name_copy(m, source.p, source.n);
                file.has_source = true;
            }
            common::buffer_release(&source);
        } else {
            ok = error(m, "unexpected text in '.file'");
        }
    }
    if (!ok)
        return false;
    auto index = static_cast<uint32_t>(number);
    if (!index) {
        /* (MC: a root file makes the table DWARF 5's) */
        m->dwarf_version = 5;
        m->root_directory = file.directory_name;
    }
    while (m->line_files.size() <= index)
        m->line_files.push_back({});
    m->line_files[index] = file;
    m->has_line_table = true;
    return true;
}

/* .loc FILE LINE [COLUMN] [options] */
static bool directive_loc(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    int64_t file = 0;
    int64_t line = 0;
    int64_t column = 0;
    if (!integer_parse(m, c, &file) || !integer_parse(m, c, &line))
        return false;
    space_skip(c);
    if (c->p < c->end && *c->p >= '0' && *c->p <= '9' &&
        !integer_parse(m, c, &column))
        return false;
    LineRow row = {};
    row.file = static_cast<uint32_t>(file);
    row.line = static_cast<uint32_t>(line);
    row.column = static_cast<uint32_t>(column);
    row.isa = parser->loc_isa;
    if (parser->loc_is_stmt)
        row.flags = line_is_stmt;
    while (!at_end(c)) {
        Name word = {};
        if (!identifier_parse(c, &word))
            return error(m, "unexpected text in '.loc'");
        int64_t value = 0;
        if (name_is(word, "prologue_end")) {
            row.flags |= line_prologue_end;
        } else if (name_is(word, "epilogue_begin")) {
            row.flags |= line_epilogue_begin;
        } else if (name_is(word, "basic_block")) {
            row.flags |= line_basic_block;
        } else if (name_is(word, "is_stmt")) {
            if (!integer_parse(m, c, &value))
                return false;
            row.flags &= static_cast<uint8_t>(~line_is_stmt);
            if (value)
                row.flags |= line_is_stmt;
        } else if (name_is(word, "isa")) {
            if (!integer_parse(m, c, &value))
                return false;
            row.isa = static_cast<uint32_t>(value);
        } else if (name_is(word, "discriminator")) {
            if (!integer_parse(m, c, &value))
                return false;
            row.discriminator = static_cast<uint32_t>(value);
        } else if (name_is(word, "view")) {
            Name view = {};
            identifier_parse(c, &view);
        } else {
            return error(m, "unknown '.loc' option '%.*s'",
                         static_cast<int>(word.length), word.text);
        }
    }
    parser->loc_isa = row.isa;
    parser->loc_is_stmt = (row.flags & line_is_stmt) != 0;
    /* (MCObjectStreamer::emitDwarfLocDirective: the one before it is a row
       here first) */
    loc_flush(parser);
    parser->loc = row;
    parser->loc_pending = true;
    m->has_line_table = true;
    return true;
}

static bool directive(Parser *parser, Name d, Cursor *c)
{
    Module *m = parser->m;
    struct Sized {
        const char *name;
        uint32_t size;
    };
    static const std::array<Sized, 18> sized = {{
        {.name = ".int8", .size = 1},
        {.name = ".byte", .size = 1},
        {.name = ".int16", .size = 2},
        {.name = ".short", .size = 2},
        {.name = ".2byte", .size = 2},
        {.name = ".hword", .size = 2},
        {.name = ".word", .size = 2},
        {.name = ".int32", .size = 4},
        {.name = ".long", .size = 4},
        {.name = ".4byte", .size = 4},
        {.name = ".int", .size = 4},
        {.name = ".int64", .size = 8},
        {.name = ".quad", .size = 8},
        {.name = ".8byte", .size = 8},
        {.name = ".dc", .size = 2},
        {.name = ".dc.b", .size = 1},
        {.name = ".dc.w", .size = 2},
        {.name = ".dc.l", .size = 4},
    }};
    for (const Sized &row : sized)
        if (name_is(d, row.name))
            return data_values(parser, c, row.size);
    if (name_is(d, ".dc.a") && parser->m->options.wasm32)
        return data_values(parser, c, 4);
    if (name_is(d, ".dc.a"))
        return data_values(parser, c, 8);
    if (name_is(d, ".section"))
        return directive_section(parser, c);
    if (name_is(d, ".functype"))
        return directive_functype(parser, c);
    if (name_is(d, ".local"))
        return directive_local(parser, c);
    if (name_is(d, ".type"))
        return directive_type(parser, c);
    if (name_is(d, ".size"))
        return directive_size(parser, c);
    if (name_is(d, ".globl") || name_is(d, ".global"))
        return directive_attribute(parser, c, Attribute::Global);
    if (name_is(d, ".weak"))
        return directive_attribute(parser, c, Attribute::Weak);
    if (name_is(d, ".hidden") || name_is(d, ".internal") ||
        name_is(d, ".protected"))
        return directive_attribute(parser, c, Attribute::Hidden);
    if (name_is(d, ".no_dead_strip"))
        return directive_attribute(parser, c, Attribute::NoStrip);
    if (name_is(d, ".local_symbol") || name_is(d, ".cold"))
        return directive_attribute(parser, c, Attribute::None);
    if (name_is(d, ".ascii"))
        return data_strings(parser, c, false);
    if (name_is(d, ".asciz") || name_is(d, ".string"))
        return data_strings(parser, c, true);
    if (name_is(d, ".incbin"))
        return data_file(parser, c);
    if (name_is(d, ".p2align"))
        return data_align(parser, c, true);
    if (name_is(d, ".balign") || name_is(d, ".align"))
        return data_align(parser, c, false);
    if (name_is(d, ".zero") || name_is(d, ".skip") || name_is(d, ".space"))
        return data_fill(parser, c, false);
    if (name_is(d, ".fill"))
        return data_fill(parser, c, true);
    if (name_is(d, ".uleb128"))
        return data_leb(parser, c, false);
    if (name_is(d, ".sleb128"))
        return data_leb(parser, c, true);
    if (name_is(d, ".globaltype"))
        return directive_globaltype(parser, c);
    if (name_is(d, ".tabletype"))
        return directive_tabletype(parser, c);
    if (name_is(d, ".tagtype"))
        return directive_tagtype(parser, c);
    if (name_is(d, ".import_module"))
        return directive_name(parser, c, 0);
    if (name_is(d, ".import_name"))
        return directive_name(parser, c, 1);
    if (name_is(d, ".export_name"))
        return directive_name(parser, c, 2);
    if (name_is(d, ".set") || name_is(d, ".equ")) {
        uint32_t symbol = 0;
        if (!symbol_operand(m, c, &symbol) || !accept(c, ','))
            return error(m, "expected '.set SYMBOL, EXPRESSION'");
        return assignment(parser, symbol, c);
    }
    if (name_is(d, ".file"))
        return directive_file(parser, c);
    if (name_is(d, ".loc"))
        return directive_loc(parser, c);
    if (name_is(d, ".text") || name_is(d, ".data")) {
        Name name = {.text = d.text, .length = d.length};
        section_switch(parser,
                       section_get(m, name, section_kind_of(name), 0, none));
        return statement_end(m, c);
    }
    if (name_is(d, ".ident") || name_is(d, ".addrsig") ||
        name_is(d, ".addrsig_sym") || name_is(d, ".cfi_sections"))
        return true;
    return error(m, "unknown directive '%.*s'", static_cast<int>(d.length),
                 d.text);
}

/* ---------------- statements ---------------- */

static bool label_define(Parser *parser, Name name)
{
    Module *m = parser->m;
    uint32_t symbol = symbol_get(m, name.text, name.length);
    Symbol *s = &m->symbols[symbol];
    if (s->defined || s->variable)
        return error(m, "symbol '%.*s' is already defined",
                     static_cast<int>(name.length), name.text);
    if (section_current(parser)->kind == SectionKind::Text) {
        if (s->kind == SymbolKind::Data)
            return error(m,
                         "Wasm doesn't support data symbols in text sections");
        if (!s->temporary) {
            /* each function has its own section, whatever the text says
               (WebAssemblyAsmParser::doBeforeLabelEmit) */
            common::Buffer section_name = {};
            common::buffer_format_append(&section_name, ".text.%.*s",
                                         static_cast<int>(name.length),
                                         name.text);
            uint32_t group = section_current(parser)->group;
            if (group != none)
                m->symbols[symbol].comdat = true;
            uint32_t section =
                section_get(m,
                            {.text = section_name.p,
                             .length = static_cast<uint32_t>(section_name.n)},
                            SectionKind::Text, 0, group);
            common::buffer_release(&section_name);
            section_switch(parser, section);
            parser->function = none;
            parser->locals_pending = false;
        }
    }
    loc_flush(parser);
    Section *section = section_current(parser);
    s = &m->symbols[symbol];
    s->defined = true;
    s->section = parser->section;
    s->offset = static_cast<uint32_t>(section->bytes.n);
    s->pieces_before = section->pieces.size();
    if (section->segment_flags & segment_tls)
        s->tls = true;
    symbol_register(m, symbol);
    parser->last_label = symbol;
    return true;
}

static bool statement(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    for (;;) {
        if (at_end(c))
            return true;
        Name word = {};
        const char *start = c->p;
        if (!identifier_parse(c, &word))
            return error(
                m, "unexpected text: '%.*s'",
                static_cast<int>(std::min<ptrdiff_t>(c->end - c->p, 20)), c->p);
        if (c->p < c->end && *c->p == ':') {
            c->p++;
            if (!label_define(parser, word))
                return false;
            continue;
        }
        const char *after = c->p;
        space_skip(c);
        if (c->p < c->end && *c->p == '=' &&
            !(c->p + 1 < c->end && c->p[1] == '=')) {
            c->p++;
            return assignment(parser, symbol_get(m, word.text, word.length), c);
        }
        c->p = after;
        if (*start == '.')
            return directive(parser, word, c);
        if (*start == '"')
            return error(m, "unexpected quoted name");
        return instruction_assemble(parser, word, c) && statement_end(m, c);
    }
}

/* ---------------- the entry point ---------------- */

static void module_release(Module *m)
{
    for (Section &s : m->sections) {
        common::buffer_release(&s.bytes);
        common::buffer_release(&s.contents);
        s.fixups.release();
        s.pieces.release();
        s.relocations.release();
    }
    m->symbols.release();
    m->symbol_index.release();
    m->registered.release();
    m->sections.release();
    m->section_index.release();
    m->signatures.release();
    m->signature_types.release();
    m->line_rows.release();
    m->line_files.release();
    m->line_directories.release();
    m->memory.release();
}

int assemble_with(const char *text, size_t len, const AssembleOptions &options,
                  uint8_t **out, size_t *outlen, char *err, size_t errcap)
{
    Module module = {};
    Module *m = &module;
    m->options = options;
    m->error = err;
    m->error_capacity = errcap;
    m->dwarf_version = 4;
    if (errcap)
        err[0] = 0;
    Parser parser = {};
    parser.m = m;
    parser.function = none;
    parser.last_label = none;
    parser.loc_is_stmt = true;
    /* MC's initial section, and the table every object may name */
    Name text_name = {.text = ".text", .length = 5};
    section_switch(&parser,
                   section_get(m, text_name, SectionKind::Text, 0, none));
    uint32_t table = symbol_get(m, "__indirect_function_table", 25);
    m->symbols[table].kind = SymbolKind::Table;
    m->symbols[table].value_type = type_funcref;
    if (options.mvp_call_indirect)
        m->symbols[table].omit_from_linking = true;

    Cursor c = {.p = text, .end = text + len};
    while (c.p < c.end && !m->failed) {
        m->line++;
        const char *line_end = static_cast<const char *>(
            memchr(c.p, '\n', static_cast<size_t>(c.end - c.p)));
        if (!line_end)
            line_end = c.end;
        Cursor line = {.p = c.p, .end = line_end};
        statement(&parser, &line);
        c.p = line_end;
        if (c.p < c.end)
            c.p++;
    }
    m->line = 0;
    common::Buffer object = {};
    if (!m->failed && m->has_line_table)
        line_table_emit(m);
    if (!m->failed)
        object_write(m, &object);
    int status = 0;
    if (m->failed) {
        common::buffer_release(&object);
        status = -1;
    } else {
        *out = static_cast<uint8_t *>(static_cast<void *>(object.p));
        *outlen = object.n;
    }
    module_release(m);
    return status;
}

int assemble(const char *text, size_t len, bool wasm32, uint8_t **out,
             size_t *outlen, char *err, size_t errcap)
{
    AssembleOptions options = {};
    options.wasm32 = wasm32;
    return assemble_with(text, len, options, out, outlen, err, errcap);
}

} // namespace wasm
