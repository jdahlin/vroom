/*
 * The WebAssembly assembler's instructions: a mnemonic and its operands in
 * LLVM's syntax to the bytes LLVM MC's code emitter writes.  The table is
 * instructions.inc; an operand that names a symbol is a fixup over a padded
 * LEB128 (5 bytes, 10 for a 64-bit address).
 */
#include <algorithm>
#include <array>
#include <limits>
#include <stdlib.h>
#include <string.h>
#include "was.h"

namespace wasm
{

enum class Operands : uint8_t {
    None,
    EndFunction,
    Block,      /* a block type */
    TryTable,   /* a block type and catch clauses */
    Zero,       /* nothing in the text, a zero byte (MC's `select`: no types) */
    Immediates, /* `parameter` unsigned numbers */
    BrTable,    /* {N, ..., DEFAULT} */
    Function,   /* a function symbol */
    CallIndirect, /* [TABLE,] SIGNATURE */
    FunctionType, /* SIGNATURE */
    Global,       /* a global symbol */
    Tag,          /* a tag symbol */
    Table,        /* `parameter` table symbols */
    Memory,       /* OFFSET[:p2align=N] */
    MemoryLane,   /* the same and a lane */
    I32Const,
    I64Const,
    F32Const,
    F64Const,
    Byte, /* no operand: the byte `parameter` follows the opcode */
    Lane,
    Shuffle,
    V128Const,
};

struct Instruction {
    const char *mnemonic;
    uint8_t prefix;
    uint16_t opcode;
    Operands operands;
    uint8_t parameter;
};

constexpr Instruction instruction_row(const char *mnemonic, uint8_t prefix,
                                      uint16_t opcode, Operands operands,
                                      uint8_t parameter)
{
    return {.mnemonic = mnemonic,
            .prefix = prefix,
            .opcode = opcode,
            .operands = operands,
            .parameter = parameter};
}

static const auto instructions = std::to_array<Instruction>({
#include "instructions.inc"
});

static const Instruction *instruction_find(Name mnemonic)
{
    const Instruction *first = instructions.data();
    const Instruction *last = first + instructions.size();
    const Instruction *at = std::lower_bound(
        first, last, mnemonic, [](const Instruction &row, const Name &name) {
            size_t n = strlen(row.mnemonic);
            int order = memcmp(row.mnemonic, name.text,
                               std::min<size_t>(n, name.length));
            return order < 0 || (order == 0 && n < name.length);
        });
    if (at == last || strlen(at->mnemonic) != mnemonic.length ||
        memcmp(at->mnemonic, mnemonic.text, mnemonic.length))
        return nullptr;
    return at;
}

/* an operand that is a number */
static bool number_operand(Module *m, Cursor *c, int64_t *value)
{
    Expression e = {};
    if (!expression_parse(m, c, &e))
        return false;
    if (e.a != none || e.b != none)
        return error(m, "expected a number");
    *value = e.constant;
    return true;
}

/* a symbol operand: a padded index and its fixup; a number is written as it is */
static bool index_operand(Parser *parser, Cursor *c, SymbolKind kind)
{
    Module *m = parser->m;
    Expression e = {};
    if (!expression_parse(m, c, &e))
        return false;
    if (e.a == none) {
        uleb_emit(parser, static_cast<uint64_t>(e.constant));
        return true;
    }
    if (e.b != none)
        return error(m, "expected a symbol");
    Symbol *s = &m->symbols[e.a];
    if (s->kind == SymbolKind::None && kind == SymbolKind::Table) {
        s->kind = SymbolKind::Table;
        s->value_type = type_funcref;
    }
    fixup_emit(parser, FixupKind::Uleb32, e);
    return true;
}

/* nothing, a value type, or a signature */
static bool block_type(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    space_skip(c);
    if (at_end(c)) {
        byte_emit(parser, type_void);
        return true;
    }
    if (*c->p == '(') {
        /* `(catch ...` belongs to try_table */
        Cursor ahead = *c;
        ahead.p++;
        Name word = {};
        uint8_t type = 0;
        if (identifier_parse(&ahead, &word) && !value_type_parse(word, &type)) {
            byte_emit(parser, type_void);
            return true;
        }
        uint32_t signature = 0;
        if (!signature_parse(m, c, &signature))
            return false;
        Expression e = {};
        e.a = type_symbol_make(m, signature);
        e.modifier = static_cast<uint8_t>(Modifier::Typeindex);
        fixup_emit(parser, FixupKind::Uleb32, e);
        return true;
    }
    Name name = {};
    uint8_t type = 0;
    if (!identifier_parse(c, &name) || !value_type_parse(name, &type))
        return error(m, "expected a block type");
    byte_emit(parser, type);
    return true;
}

static bool try_table(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    if (!block_type(parser, c))
        return false;
    /* the clauses are counted before they are written */
    Section *s = section_current(parser);
    common::Buffer saved = s->bytes;
    common::vector<Fixup> saved_fixups = s->fixups;
    s->bytes = {};
    s->fixups = {};
    uint32_t count = 0;
    bool ok = true;
    while (ok && accept(c, '(')) {
        Name word = {};
        if (!identifier_parse(c, &word)) {
            ok = error(m, "expected a catch clause");
            break;
        }
        uint8_t kind = 0;
        bool has_tag = true;
        if (word.length == 5 && !memcmp(word.text, "catch", 5)) {
            kind = 0;
        } else if (word.length == 9 && !memcmp(word.text, "catch_ref", 9)) {
            kind = 1;
        } else if (word.length == 9 && !memcmp(word.text, "catch_all", 9)) {
            kind = 2;
            has_tag = false;
        } else if (word.length == 13 &&
                   !memcmp(word.text, "catch_all_ref", 13)) {
            kind = 3;
            has_tag = false;
        } else {
            ok = error(m, "expected a catch clause");
            break;
        }
        byte_emit(parser, kind);
        if (has_tag)
            ok = index_operand(parser, c, SymbolKind::Tag);
        int64_t depth = 0;
        ok = ok && number_operand(m, c, &depth);
        if (ok)
            uleb_emit(parser, static_cast<uint64_t>(depth));
        if (ok && !accept(c, ')'))
            ok = error(m, "expected ')' after a catch clause");
        count++;
    }
    common::Buffer clauses = s->bytes;
    common::vector<Fixup> clause_fixups = s->fixups;
    s->bytes = saved;
    s->fixups = saved_fixups;
    uleb_emit(parser, count);
    auto base = static_cast<uint32_t>(s->bytes.n);
    for (Fixup f : clause_fixups) {
        f.offset += base;
        s->fixups.push_back(f);
    }
    bytes_emit(parser, clauses.p, clauses.n);
    common::buffer_release(&clauses);
    clause_fixups.release();
    return ok;
}

/* a signature: the index of its type */
static bool type_operand(Parser *parser, Cursor *c)
{
    uint32_t signature = 0;
    if (!signature_parse(parser->m, c, &signature))
        return false;
    Expression type = {};
    type.a = type_symbol_make(parser->m, signature);
    type.modifier = static_cast<uint8_t>(Modifier::Typeindex);
    fixup_emit(parser, FixupKind::Uleb32, type);
    return true;
}

static bool call_indirect(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    space_skip(c);
    uint32_t table = symbol_get(m, "__indirect_function_table", 25);
    if (c->p < c->end && *c->p != '(') {
        Name name = {};
        if (!identifier_parse(c, &name) || !accept(c, ','))
            return error(m, "expected a table and ','");
        table = symbol_get(m, name.text, name.length);
        if (m->symbols[table].kind == SymbolKind::None) {
            m->symbols[table].kind = SymbolKind::Table;
            m->symbols[table].value_type = type_funcref;
        }
    }
    if (!type_operand(parser, c))
        return false;
    if (m->options.mvp_call_indirect) {
        /* no table operand to relocate: the table only has to be there */
        symbol_register(m, table);
        m->symbols[table].no_strip = true;
        byte_emit(parser, 0);
        return true;
    }
    Expression e = {};
    e.a = table;
    fixup_emit(parser, FixupKind::Uleb32, e);
    return true;
}

/* OFFSET[:p2align=N]: the alignment, then the offset */
static bool memory_operand(Parser *parser, Cursor *c, uint8_t natural,
                           bool narrow)
{
    Module *m = parser->m;
    /* MC's matcher takes the 32-bit form of a vector access on wasm64 too:
       its offset is 32 bits and its relocation R_WASM_MEMORY_ADDR_LEB */
    bool wasm32 = m->options.wasm32 || narrow;
    Expression offset = {};
    int64_t alignment = natural;
    if (!expression_parse(m, c, &offset))
        return false;
    if (accept(c, ':')) {
        Name word = {};
        if (!identifier_parse(c, &word) || word.length != 7 ||
            memcmp(word.text, "p2align", 7) || !accept(c, '=') ||
            !integer_parse(m, c, &alignment))
            return error(m, "expected ':p2align=N'");
    }
    uleb_emit(parser, static_cast<uint64_t>(alignment));
    if (offset.a == none) {
        if (wasm32)
            uleb_emit(parser, static_cast<uint32_t>(offset.constant));
        else
            uleb_emit(parser, static_cast<uint64_t>(offset.constant));
        return true;
    }
    if (wasm32)
        fixup_emit(parser, FixupKind::Uleb32, offset);
    else
        fixup_emit(parser, FixupKind::Uleb64, offset);
    return true;
}

/* the operand's text, up to a comma or the end of the statement */
static bool token_copy(Cursor *c, std::array<char, 80> *text)
{
    space_skip(c);
    size_t n = 0;
    while (c->p < c->end && *c->p != ',' && *c->p != ' ' && *c->p != '\t' &&
           *c->p != '\n' && *c->p != '#' && *c->p != '\r') {
        if (n + 1 >= text->size())
            return false;
        (*text)[n++] = *c->p++;
    }
    (*text)[n] = 0;
    return n > 0;
}

/* a floating-point literal as LLVM's parser reads it: a double */
static bool float_parse(Module *m, const char *text, double *value)
{
    bool negative = false;
    if (*text == '-') {
        negative = true;
        text++;
    } else if (*text == '+') {
        text++;
    }
    double v = 0;
    if (!strcmp(text, "infinity") || !strcmp(text, "inf")) {
        v = std::numeric_limits<double>::infinity();
    } else if (!strcmp(text, "nan")) {
        v = std::numeric_limits<double>::quiet_NaN();
    } else if (!strncmp(text, "nan:", 4)) {
        /* a payload: the bits of the double's fraction */
        char *end = nullptr;
        uint64_t payload = strtoull(text + 4, &end, 0);
        if (*end)
            return error(m, "invalid floating-point literal '%s'", text);
        uint64_t bits = 0x7ff0000000000000 | (payload & 0xfffffffffffff);
        memcpy(&v, &bits, 8);
    } else {
        char *end = nullptr;
        v = strtod(text, &end);
        if (end == text || *end)
            return error(m, "invalid floating-point literal '%s'", text);
    }
    if (negative)
        v = -v;
    *value = v;
    return true;
}

static void f32_emit(Parser *parser, double value)
{
    auto narrow = static_cast<float>(value);
    bytes_emit(parser, &narrow, 4);
}

static bool float_operand(Parser *parser, Cursor *c, bool is_double)
{
    Module *m = parser->m;
    std::array<char, 80> text = {};
    double value = 0;
    if (!token_copy(c, &text))
        return error(m, "expected a floating-point literal");
    if (!float_parse(m, text.data(), &value))
        return false;
    if (is_double)
        bytes_emit(parser, &value, 8);
    else
        f32_emit(parser, value);
    return true;
}

static bool token_is_float(const char *text)
{
    if (strstr(text, "nan") || strstr(text, "inf"))
        return true;
    return strchr(text, '.') || strchr(text, 'p') || strchr(text, 'P');
}

/* v128.const: 16, 8, 4 or 2 lanes, integers or floats */
static bool v128_const(Parser *parser, Cursor *c)
{
    Module *m = parser->m;
    std::array<std::array<char, 80>, 16> lanes = {};
    uint32_t count = 0;
    bool any_float = false;
    do {
        if (count == 16 || !token_copy(c, &lanes[count]))
            return error(m, "invalid v128.const");
        any_float = any_float || token_is_float(lanes[count].data());
        count++;
    } while (accept(c, ','));
    if (count != 16 && count != 8 && count != 4 && count != 2)
        return error(m, "v128.const needs 2, 4, 8 or 16 lanes");
    if (any_float && count > 4)
        return error(m, "invalid v128.const");
    uint32_t width = 16 / count;
    for (uint32_t i = 0; i < count; i++) {
        const char *text = lanes[i].data();
        if (any_float) {
            double value = 0;
            if (!float_parse(m, text, &value))
                return false;
            if (width == 8)
                bytes_emit(parser, &value, 8);
            else
                f32_emit(parser, value);
            continue;
        }
        Cursor lane = {.p = text, .end = text + strlen(text)};
        int64_t value = 0;
        if (!number_operand(m, &lane, &value))
            return false;
        bytes_emit(parser, &value, width);
    }
    return true;
}

static bool const_operand(Parser *parser, Cursor *c, bool is_64)
{
    Module *m = parser->m;
    Expression e = {};
    if (!expression_parse(m, c, &e))
        return false;
    if (e.a == none && e.b == none) {
        if (is_64)
            sleb_emit(parser, e.constant);
        else
            sleb_emit(parser, static_cast<int32_t>(e.constant));
        return true;
    }
    if (is_64)
        fixup_emit(parser, FixupKind::Sleb64, e);
    else
        fixup_emit(parser, FixupKind::Sleb32, e);
    return true;
}

bool instruction_assemble(Parser *parser, Name mnemonic, Cursor *c)
{
    Module *m = parser->m;
    const Instruction *row = instruction_find(mnemonic);
    if (!row)
        return error(m, "unknown instruction '%.*s'",
                     static_cast<int>(mnemonic.length), mnemonic.text);
    if (section_current(parser)->kind != SectionKind::Text)
        return error(m, "an instruction outside a text section");
    locals_ensure(parser);
    if (row->prefix) {
        byte_emit(parser, row->prefix);
        uleb_emit(parser, row->opcode);
    } else {
        byte_emit(parser, static_cast<uint8_t>(row->opcode));
    }
    int64_t value = 0;
    switch (row->operands) {
    case Operands::None:
        return true;
    case Operands::EndFunction:
        parser->function = none;
        return true;
    case Operands::Block:
        return block_type(parser, c);
    case Operands::TryTable:
        return try_table(parser, c);
    case Operands::Zero:
        byte_emit(parser, 0);
        return true;
    case Operands::Immediates:
        for (uint8_t i = 0; i < row->parameter; i++) {
            if ((i && !accept(c, ',')) || !number_operand(m, c, &value))
                return error(m, "expected %u operands", row->parameter);
            uleb_emit(parser, static_cast<uint64_t>(value));
        }
        return true;
    case Operands::BrTable: {
        if (!accept(c, '{'))
            return error(m, "expected '{'");
        common::vector<uint64_t> targets = {};
        bool ok = true;
        do {
            ok = number_operand(m, c, &value);
            targets.push_back(static_cast<uint64_t>(value));
        } while (ok && accept(c, ','));
        if (ok && !accept(c, '}'))
            ok = error(m, "expected '}'");
        if (ok) {
            uleb_emit(parser, targets.size() - 1);
            for (uint64_t target : targets)
                uleb_emit(parser, target);
        }
        targets.release();
        return ok;
    }
    case Operands::Function:
        return index_operand(parser, c, SymbolKind::Function);
    case Operands::CallIndirect:
        return call_indirect(parser, c);
    case Operands::FunctionType:
        return type_operand(parser, c);
    case Operands::Global:
        return index_operand(parser, c, SymbolKind::Global);
    case Operands::Tag:
        return index_operand(parser, c, SymbolKind::Tag);
    case Operands::Table:
        if (row->parameter == 2) {
            /* MC registers an instruction's symbols from the last operand
               to the first */
            Cursor ahead = *c;
            Expression first = {};
            Expression second = {};
            if (expression_parse(m, &ahead, &first) && accept(&ahead, ',') &&
                expression_parse(m, &ahead, &second) && second.a != none)
                symbol_register(m, second.a);
        }
        for (uint8_t i = 0; i < row->parameter; i++)
            if ((i && !accept(c, ',')) ||
                !index_operand(parser, c, SymbolKind::Table))
                return error(m, "expected %u tables", row->parameter);
        return true;
    case Operands::Memory:
        return memory_operand(parser, c, row->parameter, row->prefix == 0xfd);
    case Operands::MemoryLane:
        if (!memory_operand(parser, c, row->parameter, row->prefix == 0xfd) ||
            !accept(c, ',') || !number_operand(m, c, &value))
            return error(m, "expected an offset and a lane");
        byte_emit(parser, static_cast<uint8_t>(value));
        return true;
    case Operands::I32Const:
        return const_operand(parser, c, false);
    case Operands::I64Const:
        return const_operand(parser, c, true);
    case Operands::F32Const:
        return float_operand(parser, c, false);
    case Operands::F64Const:
        return float_operand(parser, c, true);
    case Operands::Byte:
        byte_emit(parser, row->parameter);
        return true;
    case Operands::Lane:
        if (!number_operand(m, c, &value))
            return false;
        byte_emit(parser, static_cast<uint8_t>(value));
        return true;
    case Operands::Shuffle:
        for (int i = 0; i < 16; i++) {
            if ((i && !accept(c, ',')) || !number_operand(m, c, &value))
                return error(m, "i8x16.shuffle needs 16 lanes");
            byte_emit(parser, static_cast<uint8_t>(value));
        }
        return true;
    case Operands::V128Const:
        return v128_const(parser, c);
    }
    return true;
}

} // namespace wasm
