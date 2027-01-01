/*
 * parse-assembly.cpp: asm!, global_asm! and naked_asm!
 * (reference.inline-assembly), each as a call of a function of core's that
 * lowering knows, with the template beside it (Expression::assembly):
 *
 *     asm!("mov {}, {}", out(reg) a, in(reg) b)
 *     (a,) = __asm((b,))
 *
 * An operand that is read and written is in both tuples.  What a `label { }`
 * has is done behind the call, which says to which of them it went:
 *
 *     { let (v0, n) = __asm((b,)); a = v0; match n { 1 => { ... } _ => () } }
 */
module;

#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

namespace
{

struct OptionRow {
    std::string_view name;
    uint32_t flag = 0;
};
constexpr auto option_rows = std::to_array<OptionRow>({
    {.name = "pure", .flag = assembly_option::Pure},
    {.name = "nomem", .flag = assembly_option::NoMemory},
    {.name = "readonly", .flag = assembly_option::ReadOnly},
    {.name = "preserves_flags", .flag = assembly_option::PreservesFlags},
    {.name = "noreturn", .flag = assembly_option::NoReturn},
    {.name = "nostack", .flag = assembly_option::NoStack},
    {.name = "att_syntax", .flag = assembly_option::AttSyntax},
    {.name = "raw", .flag = assembly_option::Raw},
    {.name = "may_unwind", .flag = assembly_option::MayUnwind},
});

struct OperandRow {
    std::string_view name;
    AssemblyOperand::Kind kind = AssemblyOperand::Kind::In;
    bool is_late = false;
};
constexpr auto operand_rows = std::to_array<OperandRow>({
    {.name = "in", .kind = AssemblyOperand::Kind::In},
    {.name = "out", .kind = AssemblyOperand::Kind::Out},
    {.name = "lateout", .kind = AssemblyOperand::Kind::Out, .is_late = true},
    {.name = "inout", .kind = AssemblyOperand::Kind::InOut},
    {.name = "inlateout",
     .kind = AssemblyOperand::Kind::InOut,
     .is_late = true},
});

/* whether the place e may be read and then written as it is written: nothing
   in it does anything */
bool may_be_repeated(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Path:
    case Expression::Kind::Integer:
        return true;
    case Expression::Kind::Field:
    case Expression::Kind::Dereference:
        return may_be_repeated(*e.left);
    case Expression::Kind::Index:
        return may_be_repeated(*e.left) && may_be_repeated(*e.right);
    default:
        return false;
    }
}

} // namespace

class AssemblyParser
{
  public:
    AssemblyParser(Parser &of, Assembly &to)
        : parser(of), unit(of.unit), made(to),
          is_arm(unit.architecture() == "aarch64")
    {
    }
    /* up to `end`, which is taken; false: an error was reported */
    bool run(TokenKind end);
    Expression *expression();

  private:
    static constexpr uint32_t none = AssemblyOperand::none;

    void fail(Location at, const char *why);
    bool at_argument() const;
    bool argument();
    bool text_argument();
    void options();
    void abi();
    bool where(AssemblyOperand &operand);
    bool values(AssemblyOperand &operand);
    Expression *dereferenced(Name pointer, Location at);
    Expression *block_of(const OwnedArray<Statement> &statements,
                         Expression *tail);
    Expression *whole();
    void output(AssemblyOperand &operand);
    bool constant(AssemblyOperand &operand);
    void symbol(AssemblyOperand &operand);
    bool text(std::string_view &out);
    void pieces(const Expression &from, bool is_first);
    void flush(uint32_t operand, char modifier);
    uint32_t reference(std::string_view name, Location at);
    void check();
    void check_registers();
    void check_labels(const Expression &from);
    Expression *call_of(std::string_view function);
    Expression *branches();

    Parser &parser;
    Unit &unit;
    Assembly &made;
    const bool is_arm;
    OwnedArray<const Expression *> templates;
    OwnedArray<AssemblyOperand> operands;
    OwnedArray<Expression *> inputs, outputs, blocks;
    /* the addresses of places that are read and written, taken before */
    OwnedArray<Statement> addresses;
    OwnedArray<AssemblyPiece> found;
    OwnedArray<uint8_t> written;
    uint32_t next = 0;
    bool has_abi = false;
    bool has_failed = false;
};

void AssemblyParser::fail(Location at, const char *why)
{
    if (!has_failed && !parser.failed)
        unit.error(at, nullptr, "%s", why);
    has_failed = true;
}

/* what is next is no template */
bool AssemblyParser::at_argument() const
{
    if (parser.at(TokenKind::In) || parser.at(TokenKind::Const) ||
        parser.ahead(1).kind == TokenKind::Equal)
        return true;
    if (!parser.at(TokenKind::Identifier))
        return false;
    return parser.ahead(1).kind == TokenKind::LeftParenthesis ||
           parser.at_word("sym") || parser.at_word("label");
}

/* a string literal, which a macro may have given */
bool AssemblyParser::text(std::string_view &out)
{
    const bool is_group = parser.take(TokenKind::OpenGroup);
    if (!parser.at(TokenKind::String)) {
        parser.fail("string literal");
        return false;
    }
    out = Unit::string_of(parser.current);
    parser.advance();
    if (is_group)
        parser.expect(TokenKind::CloseGroup);
    return true;
}

void AssemblyParser::options()
{
    parser.expect(TokenKind::LeftParenthesis);
    while (!parser.at(TokenKind::RightParenthesis) && !parser.failed) {
        const Location at = parser.current.at;
        uint32_t flag = 0;
        for (const OptionRow &row : option_rows)
            if (parser.at(TokenKind::Identifier) &&
                unit.is_named(parser.current.name, row.name.data()))
                flag = row.flag;
        if (!flag) {
            parser.fail("one of the options of `asm!`");
            return;
        }
        constexpr uint32_t of_items =
            assembly_option::AttSyntax | assembly_option::Raw;
        if (made.kind != Assembly::Kind::Inline && !(flag & of_items))
            fail(at, "this option cannot be used with this macro: it is not "
                     "meaningful for assembly outside a function's body");
        if (flag == assembly_option::MayUnwind)
            parser.gate(at, "asm_unwind",
                        "the `may_unwind` option is unstable");
        if (made.options & flag)
            fail(at, "this option was already provided");
        made.options |= flag;
        parser.advance();
        if (!parser.take(TokenKind::Comma))
            break;
    }
    parser.expect(TokenKind::RightParenthesis);
}

void AssemblyParser::abi()
{
    has_abi = true;
    parser.expect(TokenKind::LeftParenthesis);
    if (parser.at(TokenKind::RightParenthesis))
        fail(parser.current.at, "at least one abi must be provided as an "
                                "argument to `clobber_abi`");
    while (!parser.at(TokenKind::RightParenthesis) && !parser.failed) {
        const Location at = parser.current.at;
        std::string_view name;
        if (!text(name))
            return;
        if (!clobbered_by(name, is_arm, unit.target == pp::PpWin64, made))
            fail(at, "invalid ABI for `clobber_abi`");
        if (!parser.take(TokenKind::Comma))
            break;
    }
    parser.expect(TokenKind::RightParenthesis);
}

/* (reg) or ("rax") */
bool AssemblyParser::where(AssemblyOperand &operand)
{
    parser.expect(TokenKind::LeftParenthesis);
    const Location at = parser.current.at;
    std::optional<AssemblyRegisterClass> of;
    std::string_view name;
    if (parser.at(TokenKind::Identifier)) {
        name = {unit.text_of(parser.current.name),
                static_cast<size_t>(unit.length_of(parser.current.name))};
        of = register_class(name, is_arm);
        parser.advance();
        if (!of && !parser.failed) {
            unit.error(at, nullptr, "invalid register class `%.*s`",
                       static_cast<int>(name.size()), name.data());
            has_failed = true;
        }
    } else {
        if (!text(name))
            return false;
        of = explicit_register(name, is_arm);
        if (const char *why = refused_register(name, is_arm)) {
            if (!has_failed)
                unit.error(at, nullptr, "invalid register `%.*s`: %s",
                           static_cast<int>(name.size()), name.data(), why);
            has_failed = true;
        } else if (!of && !parser.failed) {
            unit.error(at, nullptr, "invalid register `%.*s`: unknown register",
                       static_cast<int>(name.size()), name.data());
            has_failed = true;
        }
    }
    if (of)
        operand.where = *of;
    parser.expect(TokenKind::RightParenthesis);
    return !parser.failed;
}

/* the place an operand is written to, or `_` */
void AssemblyParser::output(AssemblyOperand &operand)
{
    if (parser.at(TokenKind::Identifier) &&
        unit.is_named(parser.current.name, "_")) {
        parser.advance();
        return;
    }
    operand.output = outputs.size();
    outputs.push_back(parser.expression());
}

Expression *AssemblyParser::dereferenced(Name pointer, Location at)
{
    Expression *place = parser.make(Expression::Kind::Dereference, at);
    place->left = parser.name_expression(pointer, at);
    return place;
}

bool AssemblyParser::values(AssemblyOperand &operand)
{
    if (operand.kind == AssemblyOperand::Kind::Out) {
        output(operand);
        return !parser.failed;
    }
    if (parser.at(TokenKind::Identifier) &&
        unit.is_named(parser.current.name, "_")) {
        fail(parser.current.at, "_ cannot be used for input operands");
        parser.advance();
        return true;
    }
    const Stream before = parser.here();
    Expression *value = parser.expression();
    operand.input = inputs.size();
    inputs.push_back(value);
    if (operand.kind == AssemblyOperand::Kind::In || parser.failed)
        return !parser.failed;
    if (parser.take(TokenKind::FatArrow)) {
        output(operand);
        return !parser.failed;
    }
    if (!may_be_repeated(*value)) {
        /* let p = &raw mut PLACE; asm!(inout(reg) *p) */
        std::array<char, 24> name{};
        const int length = snprintf(name.data(), name.size(), "asm place %u",
                                    addresses.size());
        const Name kept =
            unit.intern(name.data(), static_cast<uint32_t>(length));
        Expression *address = parser.make(Expression::Kind::Borrow, value->at);
        address->left = value;
        address->is_raw = address->is_mutable = true;
        Statement let;
        let.at = value->at;
        let.has_semicolon = true;
        let.value = address;
        let.pattern = unit.pool.make<Pattern>();
        let.pattern->kind = Pattern::Kind::Binding;
        let.pattern->at = let.pattern->name_at = value->at;
        let.pattern->name = kept;
        addresses.push_back(let);
        inputs[operand.input] = dereferenced(kept, value->at);
        operand.output = outputs.size();
        outputs.push_back(dereferenced(kept, value->at));
        return true;
    }
    parser.go_back(before);
    output(operand);
    return !parser.failed;
}

/* const E: as const { E } is */
bool AssemblyParser::constant(AssemblyOperand &operand)
{
    operand.kind = AssemblyOperand::Kind::Constant;
    operand.input = inputs.size();
    const Location at = parser.current.at;
    Expression *block = block_of({}, nullptr);
    Module *const outside = parser.scope;
    parser.scope = block->block->scope;
    parser.constant_blocks++;
    block->block->tail = parser.expression();
    parser.scope = outside;
    Expression *value = parser.make(Expression::Kind::Constant, at);
    value->left = block;
    inputs.push_back(value);
    return !parser.failed;
}

/* sym PATH: its address, which is not taken */
void AssemblyParser::symbol(AssemblyOperand &operand)
{
    operand.kind = AssemblyOperand::Kind::Symbol;
    operand.input = inputs.size();
    const Location at = parser.current.at;
    Expression *of = parser.expression();
    if (of->kind != Expression::Kind::Path)
        fail(at, "expected a path for argument to `sym`");
    Expression *address = parser.make(Expression::Kind::Borrow, at);
    address->left = of;
    address->is_raw = address->is_symbol = true;
    inputs.push_back(address);
}

/* false: a syntax error */
bool AssemblyParser::argument()
{
    const Location at = parser.current.at;
    const TokenKind behind = parser.ahead(1).kind;
    const bool opens = behind == TokenKind::LeftParenthesis;
    if (opens && parser.at_word("options")) {
        parser.advance();
        options();
        return !parser.failed;
    }
    if (opens && parser.at_word("clobber_abi")) {
        parser.advance();
        abi();
        return !parser.failed;
    }
    AssemblyOperand operand;
    operand.at = at;
    /* (it may be a keyword) */
    if (parser.current.name && behind == TokenKind::Equal) {
        operand.name = parser.current.name;
        for (const AssemblyOperand &other : operands)
            if (other.name == operand.name)
                fail(at, "duplicate argument in `asm!`");
        parser.advance();
        parser.advance();
    }
    bool is_good = false;
    if (parser.take(TokenKind::Const)) {
        is_good = constant(operand);
    } else if (parser.at_word("sym")) {
        parser.advance();
        symbol(operand);
        is_good = !parser.failed;
    } else if (parser.at_word("label")) {
        if (made.kind != Assembly::Kind::Inline)
            fail(at, "the `label` operand cannot be used here: there is no "
                     "function to go to");
        parser.advance();
        operand.kind = AssemblyOperand::Kind::Label;
        operand.output = ++made.labels;
        blocks.push_back(parser.block_expression());
        is_good = !parser.failed;
    } else {
        const OperandRow *is = nullptr;
        for (const OperandRow &row : operand_rows)
            if ((row.name == "in" && parser.at(TokenKind::In)) ||
                parser.at_word(row.name.data()))
                is = &row;
        if (!is) {
            parser.fail("an operand, `options` or `clobber_abi`");
            return false;
        }
        if (made.kind != Assembly::Kind::Inline)
            fail(at, "only `const` and `sym` operands can be used here: there "
                     "is no function whose values these are");
        operand.kind = is->kind;
        operand.is_late = is->is_late;
        parser.advance();
        is_good = where(operand) && values(operand);
    }
    if (operand.where.is_explicit && operand.name)
        fail(at, "explicit register arguments cannot have names");
    if (!operand.where.is_explicit && !operand.name)
        for (const AssemblyOperand &other : operands)
            if (other.name || other.where.is_explicit)
                fail(at, "positional arguments cannot follow named arguments "
                         "or explicit register arguments");
    if (operand.name)
        for (const AssemblyOperand &other : operands)
            if (other.where.is_explicit)
                fail(at, "named arguments cannot follow explicit register "
                         "arguments");
    operands.push_back(operand);
    return is_good;
}

bool AssemblyParser::text_argument()
{
    const Expression *given = parser.expression();
    if (parser.failed)
        return false;
    if (given->kind != Expression::Kind::String) {
        fail(given->at, "asm template must be a string literal");
        return true;
    }
    templates.push_back(given);
    return true;
}

bool AssemblyParser::run(TokenKind end)
{
    made.at = parser.current.at;
    if (parser.at(end))
        fail(made.at, "requires at least a template string argument");
    bool has_arguments = false;
    while (!parser.at(end) && !parser.failed) {
        const Attributes given = parser.attributes(Around::Expression);
        if (given.is_left_out) {
            while (!parser.at(end) && !parser.at(TokenKind::Comma) &&
                   !parser.at(TokenKind::End))
                parser.skip_tree();
            if (!parser.take(TokenKind::Comma))
                break;
            continue;
        }
        const Location at = parser.current.at;
        const bool is_argument = at_argument();
        if (!is_argument && has_arguments)
            fail(at, "the template has to come before the operands");
        has_arguments = has_arguments || is_argument;
        bool is_good = false;
        if (is_argument)
            is_good = argument();
        else
            is_good = text_argument();
        if (!is_good)
            return false;
        if (!parser.take(TokenKind::Comma))
            break;
    }
    parser.expect(end);
    if (parser.failed)
        return false;
    if (templates.empty())
        fail(made.at, "requires at least a template string argument");
    if (!has_failed)
        for (size_t i = 0; i < templates.size(); i++)
            pieces(*templates[i], i == 0);
    flush(none, 0);
    if (!has_failed)
        check();
    if (!has_failed && made.kind == Assembly::Kind::Inline)
        for (const Expression *from : templates)
            check_labels(*from);
    made.pieces = unit.pool.list(found);
    made.operands = unit.pool.list(operands);
    return !has_failed;
}

void AssemblyParser::flush(uint32_t operand, char modifier)
{
    found.push_back({.text = unit.pool.list(written),
                     .operand = operand,
                     .modifier = modifier});
    written.clear();
}

/* what `{name}`, `{0}` or `{}` is; none: an error */
uint32_t AssemblyParser::reference(std::string_view name, Location at)
{
    uint32_t number = 0;
    if (name.empty()) {
        number = next++;
    } else if (name[0] >= '0' && name[0] <= '9') {
        constexpr uint32_t base = 10, most = 1000;
        for (const char c : name) {
            if (c < '0' || c > '9' || number > most) {
                fail(at, "invalid asm template string");
                return none;
            }
            number = number * base + static_cast<uint32_t>(c - '0');
        }
    } else {
        const Name wanted =
            unit.intern(name.data(), static_cast<uint32_t>(name.size()));
        for (uint32_t i = 0; i < operands.size(); i++)
            if (operands[i].name == wanted)
                return i;
        if (!has_failed)
            unit.error(at, nullptr, "there is no argument named `%.*s`",
                       static_cast<int>(name.size()), name.data());
        has_failed = true;
        return none;
    }
    if (number >= operands.size() || operands[number].where.is_explicit) {
        fail(at, "invalid reference to asm argument");
        return none;
    }
    return number;
}

/* each template is a line of its own */
void AssemblyParser::pieces(const Expression &from, bool is_first)
{
    if (!is_first)
        written.push_back('\n');
    const std::string_view all{
        static_cast<const char *>(static_cast<const void *>(from.text.items)),
        from.text.count};
    for (size_t i = 0; i < all.size() && !has_failed; i++) {
        const char c = all[i];
        const bool is_twice = i + 1 < all.size() && all[i + 1] == c;
        if ((c != '{' && c != '}') || (made.options & assembly_option::Raw)) {
            written.push_back(static_cast<uint8_t>(c));
            continue;
        }
        if (is_twice) {
            written.push_back(static_cast<uint8_t>(c));
            i++;
            continue;
        }
        const size_t end = all.find('}', i);
        if (c == '}' || end == std::string_view::npos) {
            fail(from.at, "invalid asm template string");
            return;
        }
        std::string_view inside{all.data() + i + 1, end - i - 1};
        std::string_view modifier;
        if (const size_t colon = inside.find(':');
            colon != std::string_view::npos) {
            modifier = inside;
            modifier.remove_prefix(colon + 1);
            inside.remove_suffix(inside.size() - colon);
        }
        while (inside.ends_with(' '))
            inside.remove_suffix(1);
        while (inside.starts_with(' '))
            inside.remove_prefix(1);
        while (modifier.ends_with(' '))
            modifier.remove_suffix(1);
        if (modifier.size() > 1)
            fail(from.at, "asm template modifier must be a single character");
        const uint32_t operand = reference(inside, from.at);
        if (operand == none || has_failed)
            return;
        operands[operand].is_used = true;
        char letter = 0;
        if (!modifier.empty())
            letter = modifier[0];
        const AssemblyOperand &of = operands[operand];
        const bool is_value = of.kind == AssemblyOperand::Kind::Constant ||
                              of.kind == AssemblyOperand::Kind::Symbol ||
                              of.kind == AssemblyOperand::Kind::Label;
        if (letter && is_value)
            fail(from.at, "asm template modifiers are not allowed for `const` "
                          "and `sym` arguments");
        else if (letter && !of.where.modifiers.contains(letter))
            fail(from.at,
                 "invalid asm template modifier for this register class");
        flush(operand, letter);
        i = end;
    }
}

/* whether `label` may be one, as a program writes it: 2f, .Lnext, a_{} */
static bool is_label(std::string_view label)
{
    bool is_inside = false;
    for (size_t i = 0; i < label.size(); i++) {
        const char c = label[i];
        const bool is_letter = (c >= 'a' && c <= 'z') ||
                               (c >= 'A' && c <= 'Z') || c == '_' || c == '.';
        const bool is_digit = c >= '0' && c <= '9';
        if (c == '{')
            is_inside = true;
        const bool is_good =
            is_letter || is_inside || (i && (is_digit || c == '$'));
        if (c == '}')
            is_inside = false;
        if (!is_good)
            return false;
    }
    return !label.empty();
}

static bool is_binary(std::string_view label)
{
    for (const char c : label)
        if (c != '0' && c != '1')
            return false;
    return !label.empty();
}

/* a copy of the code would have a second label of the name, and Intel's syntax
   reads 0b and 1f as numbers */
void AssemblyParser::check_labels(const Expression &from)
{
    std::string_view rest{
        static_cast<const char *>(static_cast<const void *>(from.text.items)),
        from.text.count};
    const bool is_intel =
        !is_arm && !(made.options & assembly_option::AttSyntax);
    while (!rest.empty()) {
        std::string_view statement = rest;
        const size_t end = rest.find_first_of("\n;");
        if (end == std::string_view::npos) {
            rest = {};
        } else {
            statement.remove_suffix(rest.size() - end);
            rest.remove_prefix(end + 1);
        }
        if (const size_t comment = statement.find("//");
            comment != std::string_view::npos)
            statement.remove_suffix(statement.size() - comment);
        for (size_t colon = statement.find(':');
             colon != std::string_view::npos; colon = statement.find(':')) {
            std::string_view label = statement;
            label.remove_suffix(statement.size() - colon);
            statement.remove_prefix(colon + 1);
            while (!label.empty() && (label[0] == ' ' || label[0] == '\t'))
                label.remove_prefix(1);
            while (label.ends_with(' ') || label.ends_with('\t'))
                label.remove_suffix(1);
            if (is_intel && is_binary(label))
                unit.lint(Lint::BinaryAsmLabels, from.at,
                          "avoid using labels containing only the digits `0` "
                          "and `1` in inline assembly");
            if (!is_label(label))
                break;
            unit.lint(Lint::NamedAsmLabels, from.at,
                      "avoid using named labels in inline assembly");
        }
    }
}

/* two operands in one register */
void AssemblyParser::check_registers()
{
    using Kind = AssemblyOperand::Kind;
    for (uint32_t i = 0; i < operands.size(); i++)
        for (uint32_t j = 0; j < i; j++) {
            const AssemblyOperand &a = operands[i], &c = operands[j];
            if (!a.where.is_explicit || !c.where.is_explicit ||
                a.where.file != c.where.file ||
                !(a.where.allowed & c.where.allowed))
                continue;
            const bool are_apart =
                (a.kind == Kind::In && c.kind == Kind::Out && c.is_late) ||
                (c.kind == Kind::In && a.kind == Kind::Out && a.is_late);
            if (!are_apart)
                fail(a.at, "register conflicts with another operand's");
        }
}

void AssemblyParser::check()
{
    using Kind = AssemblyOperand::Kind;
    const uint32_t given = made.options;
    const bool is_pure = given & assembly_option::Pure,
               reads = given & assembly_option::ReadOnly,
               is_apart = given & assembly_option::NoMemory;
    bool has_output = false, has_free = false;
    for (const AssemblyOperand &o : operands) {
        if (!o.is_used && !o.where.is_explicit) {
            if (o.name)
                fail(o.at, "named argument never used");
            else
                fail(o.at, "argument never used");
        }
        has_output = has_output || (o.output != none && o.kind != Kind::Label);
        const bool is_out = o.kind == Kind::Out || o.kind == Kind::InOut;
        has_free = has_free || (is_out && !o.where.is_explicit);
        if (o.where.file == RegisterFile::Other &&
            (o.input != none || o.output != none))
            fail(o.at, "this register can only be used as a clobber, not as "
                       "an input or output");
    }
    check_registers();
    if (is_apart && reads)
        fail(made.at, "the `nomem` and `readonly` options are mutually "
                      "exclusive");
    if (is_pure && given & assembly_option::NoReturn)
        fail(made.at, "the `pure` and `noreturn` options are mutually "
                      "exclusive");
    if (is_pure && !is_apart && !reads)
        fail(made.at, "the `pure` option must be combined with either "
                      "`nomem` or `readonly`");
    if (is_pure && !has_output)
        fail(made.at, "asm with the `pure` option must have at least one "
                      "output");
    if (given & assembly_option::NoReturn && has_output && !made.labels)
        fail(made.at, "asm outputs are not allowed with the `noreturn` "
                      "option");
    if (made.labels && has_output)
        parser.gate(made.at, "asm_goto_with_outputs",
                    "using both label and output operands for inline "
                    "assembly is unstable");
    if (is_pure && made.labels)
        fail(made.at, "asm labels are not allowed with the `pure` option");
    if (has_abi && has_free)
        fail(made.at, "asm with `clobber_abi` must specify explicit registers "
                      "for outputs");
}

Expression *AssemblyParser::call_of(std::string_view function)
{
    Expression *given = parser.make(Expression::Kind::Tuple, made.at);
    given->items = unit.pool.list(inputs);
    OwnedArray<Expression *> arguments;
    arguments.push_back(given);
    Expression *call = parser.library_call(function, made.at, arguments);
    call->add_more(unit.pool).assembly = &made;
    return call;
}

/* one with labels.  One that does not come to its end goes to the last if to
   no other */
Expression *AssemblyParser::branches()
{
    const Location at = made.at;
    const Name name = unit.intern("asm label");
    const bool is_last = made.options & assembly_option::NoReturn;
    Expression *places = parser.make(Expression::Kind::Tuple, at);
    places->items = unit.pool.list(outputs);
    OwnedArray<Statement> assignments, statements;
    Statement let;
    let.at = at;
    let.has_semicolon = true;
    let.pattern = parser.assigned_pattern(places, assignments);
    OwnedArray<FieldPattern> fields;
    for (const FieldPattern &field : let.pattern->fields)
        fields.push_back(field);
    auto *which = unit.pool.make<Pattern>();
    which->kind = Pattern::Kind::Binding;
    which->at = which->name_at = at;
    which->name = name;
    fields.push_back({.position = static_cast<uint32_t>(fields.size()),
                      .at = at,
                      .pattern = which});
    let.pattern->fields = unit.pool.list(fields);
    let.value = call_of("__library::__asm");
    statements.push_back(let);
    for (const Statement &s : assignments)
        statements.push_back(s);
    OwnedArray<Arm> arms;
    for (uint32_t i = 0; i < blocks.size(); i++) {
        auto *number = unit.pool.make<Pattern>();
        number->at = at;
        if (!is_last || i + 1 < blocks.size()) {
            number->kind = Pattern::Kind::Literal;
            number->first = parser.number_expression(i + 1, at);
        }
        arms.push_back({.pattern = number, .body = blocks[i]});
    }
    if (!is_last) {
        auto *any = unit.pool.make<Pattern>();
        any->at = at;
        arms.push_back(
            {.pattern = any, .body = parser.make(Expression::Kind::Tuple, at)});
    }
    Expression *match = parser.make(Expression::Kind::Match, at);
    match->left = parser.ascribed(parser.name_expression(name, at),
                                  parser.named_type(unit.intern("u32"), at));
    match->arms = unit.pool.list(arms);
    return block_of(statements, match);
}

Expression *AssemblyParser::block_of(const OwnedArray<Statement> &statements,
                                     Expression *tail)
{
    Expression *all = parser.make(Expression::Kind::Block, made.at);
    all->block = unit.pool.make<Block>();
    all->block->at = made.at;
    all->block->scope = unit.pool.make<Module>();
    all->block->scope->at = made.at;
    all->block->scope->parent = parser.scope;
    all->block->scope->in_core = parser.scope->in_core;
    all->block->scope->is_block = true;
    all->block->scope->edition = parser.scope->edition;
    all->block->statements = unit.pool.list(statements);
    all->block->tail = tail;
    return all;
}

Expression *AssemblyParser::expression()
{
    Expression *all = whole();
    if (!addresses.empty())
        all = block_of(addresses, all);
    return all;
}

Expression *AssemblyParser::whole()
{
    std::string_view called = "__library::__asm";
    if (made.labels)
        return branches();
    const bool is_last = made.options & assembly_option::NoReturn ||
                         made.kind == Assembly::Kind::Naked;
    if (is_last)
        called = "__library::__asm_never";
    else if (outputs.empty())
        called = "__library::__asm_only";
    Expression *call = call_of(called);
    if (outputs.empty())
        return call;
    Expression *places = parser.make(Expression::Kind::Tuple, made.at);
    places->items = unit.pool.list(outputs);
    Expression *assigned = parser.make(Expression::Kind::Assign, made.at);
    assigned->left = places;
    assigned->right = call;
    Expression *all = parser.assignment(assigned);
    /* (a macro's call needs no ; where it is a statement of its own) */
    all->is_parenthesized = false;
    return all;
}

/* asm!(...), global_asm!(...), naked_asm!(...) after its ( */
Expression *Parser::assembly(Expression *call, Name macro, TokenKind end)
{
    auto *made = unit.pool.make<Assembly>();
    if (unit.is_named(macro, "global_asm"))
        made->kind = Assembly::Kind::Global;
    else if (unit.is_named(macro, "naked_asm"))
        made->kind = Assembly::Kind::Naked;
    AssemblyParser of(*this, *made);
    if (!of.run(end)) {
        if (!failed)
            stop();
        return call;
    }
    made->at = call->at;
    return of.expression();
}

/* global_asm!(...) as an item: the body of a function that is no more than
   its text */
void Parser::global_assembly(Path *name)
{
    auto *f = unit.pool.make<Function>();
    f->at = f->starts = name->at;
    f->name = unit.intern("global_asm");
    f->module = scope;
    f->is_text = f->is_live = true;
    f->body = unit.pool.make<Block>();
    f->body->at = name->at;
    f->body->scope = scope;
    f->body->tail = built_in_macro(name);
    if (!failed && f->body->tail->more().assembly)
        unit.functions.push_back(f);
}

} // namespace rust

} // extern "C++"
