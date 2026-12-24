/*
 * parse-expressions.cpp: the parser's expressions, statements and the macros
 * the compiler has built in (reference.expressions, .statements).
 */
#include <array>

#include "parser.h"

namespace rust
{

/* reference.expressions.precedence, the loosest first */
namespace precedence
{
constexpr uint32_t Assign = 1, Range = 2, LogicalOr = 3, LogicalAnd = 4,
                   Compare = 5, Or = 6, Xor = 7, And = 8, Shift = 9, Sum = 10,
                   Product = 11, Cast = 12;
} // namespace precedence

struct BinaryRow {
    TokenKind token;
    uint32_t precedence;
    Expression::Kind kind;
    Operator op;
};

static constexpr auto binary_rows = std::to_array<BinaryRow>({
    {.token = TokenKind::OrOr,
     .precedence = precedence::LogicalOr,
     .kind = Expression::Kind::LogicalOr,
     .op = {}},
    {.token = TokenKind::AndAnd,
     .precedence = precedence::LogicalAnd,
     .kind = Expression::Kind::LogicalAnd,
     .op = {}},
    {.token = TokenKind::EqualEqual,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::Equal},
    {.token = TokenKind::NotEqual,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::NotEqual},
    {.token = TokenKind::Less,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::Less},
    {.token = TokenKind::LessEqual,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::LessEqual},
    {.token = TokenKind::Greater,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::Greater},
    {.token = TokenKind::GreaterEqual,
     .precedence = precedence::Compare,
     .kind = Expression::Kind::Binary,
     .op = Operator::GreaterEqual},
    {.token = TokenKind::Or,
     .precedence = precedence::Or,
     .kind = Expression::Kind::Binary,
     .op = Operator::Or},
    {.token = TokenKind::Caret,
     .precedence = precedence::Xor,
     .kind = Expression::Kind::Binary,
     .op = Operator::Xor},
    {.token = TokenKind::And,
     .precedence = precedence::And,
     .kind = Expression::Kind::Binary,
     .op = Operator::And},
    {.token = TokenKind::ShiftLeft,
     .precedence = precedence::Shift,
     .kind = Expression::Kind::Binary,
     .op = Operator::ShiftLeft},
    {.token = TokenKind::ShiftRight,
     .precedence = precedence::Shift,
     .kind = Expression::Kind::Binary,
     .op = Operator::ShiftRight},
    {.token = TokenKind::Plus,
     .precedence = precedence::Sum,
     .kind = Expression::Kind::Binary,
     .op = Operator::Add},
    {.token = TokenKind::Minus,
     .precedence = precedence::Sum,
     .kind = Expression::Kind::Binary,
     .op = Operator::Subtract},
    {.token = TokenKind::Star,
     .precedence = precedence::Product,
     .kind = Expression::Kind::Binary,
     .op = Operator::Multiply},
    {.token = TokenKind::Slash,
     .precedence = precedence::Product,
     .kind = Expression::Kind::Binary,
     .op = Operator::Divide},
    {.token = TokenKind::Percent,
     .precedence = precedence::Product,
     .kind = Expression::Kind::Binary,
     .op = Operator::Remainder},
    {.token = TokenKind::Equal,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::Assign,
     .op = {}},
    {.token = TokenKind::PlusEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Add},
    {.token = TokenKind::MinusEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Subtract},
    {.token = TokenKind::StarEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Multiply},
    {.token = TokenKind::SlashEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Divide},
    {.token = TokenKind::PercentEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Remainder},
    {.token = TokenKind::CaretEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Xor},
    {.token = TokenKind::AndEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::And},
    {.token = TokenKind::OrEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::Or},
    {.token = TokenKind::ShiftLeftEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::ShiftLeft},
    {.token = TokenKind::ShiftRightEqual,
     .precedence = precedence::Assign,
     .kind = Expression::Kind::CompoundAssign,
     .op = Operator::ShiftRight},
});

static const BinaryRow *binary_row(TokenKind token)
{
    for (const BinaryRow &row : binary_rows)
        if (row.token == token)
            return &row;
    return nullptr;
}

/* by Operator */
static constexpr auto operator_spellings =
    std::to_array<const char *>({"+", "-", "*", "/", "%", "&", "|", "^", "<<",
                                 ">>", "==", "!=", "<", "<=", ">", ">="});

const char *operator_spelling(Operator op)
{
    return operator_spellings[static_cast<size_t>(op)];
}

bool operator_compares(Operator op)
{
    return op >= Operator::Equal;
}

bool operator_shifts(Operator op)
{
    return op == Operator::ShiftLeft || op == Operator::ShiftRight;
}

Expression *Parser::make(Expression::Kind kind, Location where)
{
    auto *e = unit.pool.make<Expression>();
    e->kind = kind;
    e->at = where;
    return e;
}

Expression *Parser::expression()
{
    bool saved = no_struct;
    no_struct = false;
    Expression *e = binary(precedence::Assign);
    no_struct = saved;
    return e;
}

Expression *Parser::expression_before_block()
{
    bool saved = no_struct;
    no_struct = true;
    Expression *e = binary(precedence::Assign);
    no_struct = saved;
    return e;
}

/* whether a token may start the end of a range: `a..` otherwise */
static bool ends_range(TokenKind kind, bool no_struct)
{
    switch (kind) {
    case TokenKind::RightParenthesis:
    case TokenKind::RightBracket:
    case TokenKind::RightBrace:
    case TokenKind::Comma:
    case TokenKind::Semicolon:
    case TokenKind::FatArrow:
    case TokenKind::End:
        return true;
    case TokenKind::LeftBrace:
        return no_struct;
    default:
        return false;
    }
}

Expression *Parser::binary(uint32_t least)
{
    if (depth > deepest_nesting) {
        unsupported("an expression nested this deep");
        return make(Expression::Kind::Tuple, current.at);
    }
    depth++;
    Expression *left = nullptr;
    if (!at(TokenKind::DotDot) && !at(TokenKind::DotDotEqual))
        left = unary();
    for (;;) {
        Location where = current.at;
        if ((at(TokenKind::DotDot) || at(TokenKind::DotDotEqual)) &&
            least <= precedence::Range) {
            Expression *range = make(Expression::Kind::Range, where);
            range->is_inclusive = at(TokenKind::DotDotEqual);
            advance();
            range->left = left;
            if (!ends_range(current.kind, no_struct))
                range->right = binary(precedence::Range + 1);
            left = range;
            continue;
        }
        if (at(TokenKind::As) && least <= precedence::Cast) {
            Expression *cast = make(Expression::Kind::Cast, where);
            advance();
            cast->left = left;
            cast->annotation = type();
            left = cast;
            continue;
        }
        const BinaryRow *row = binary_row(current.kind);
        if (!row || row->precedence < least)
            break;
        Expression *made = make(row->kind, where);
        made->op = row->op;
        advance();
        made->left = left;
        /* (an assignment is right associative) */
        if (row->precedence == precedence::Assign)
            made->right = binary(precedence::Assign);
        else
            made->right = binary(row->precedence + 1);
        left = made;
        /* reference.expressions.precedence: a < b < c needs parentheses */
        const BinaryRow *next = binary_row(current.kind);
        if (row->precedence == precedence::Compare && next &&
            next->precedence == precedence::Compare)
            fail("parentheses around a comparison");
    }
    depth--;
    return left;
}

Expression *Parser::unary()
{
    Location where = current.at;
    if (at(TokenKind::Minus) || at(TokenKind::Not) || at(TokenKind::Star)) {
        Expression::Kind kind = Expression::Kind::Negate;
        if (at(TokenKind::Not))
            kind = Expression::Kind::Not;
        else if (at(TokenKind::Star))
            kind = Expression::Kind::Dereference;
        advance();
        Expression *e = make(kind, where);
        e->left = binary(precedence::Cast + 1);
        return e;
    }
    if (at(TokenKind::And) || at(TokenKind::AndAnd)) {
        Expression *e = make(Expression::Kind::Borrow, where);
        if (at(TokenKind::AndAnd)) {
            split(TokenKind::And);
        } else {
            advance();
            e->is_mutable = take(TokenKind::Mut);
        }
        e->left = binary(precedence::Cast + 1);
        return e;
    }
    if (at(TokenKind::Let)) {
        Expression *e = make(Expression::Kind::Let, where);
        advance();
        e->pattern = pattern();
        expect(TokenKind::Equal);
        e->left = binary(precedence::LogicalAnd + 1);
        return e;
    }
    return postfix(primary());
}

Expression *Parser::postfix(Expression *e)
{
    for (;;) {
        Location where = current.at;
        if (take(TokenKind::Question)) {
            Expression *made = make(Expression::Kind::Try, where);
            made->left = e;
            e = made;
        } else if (take(TokenKind::LeftParenthesis)) {
            Expression *made = make(Expression::Kind::Call, e->at);
            OwnedArray<Expression *> items;
            while (!at(TokenKind::RightParenthesis)) {
                items.append(expression());
                if (!take(TokenKind::Comma))
                    break;
            }
            expect(TokenKind::RightParenthesis);
            made->left = e;
            made->items = unit.pool.list(items);
            e = made;
        } else if (take(TokenKind::LeftBracket)) {
            Expression *made = make(Expression::Kind::Index, e->at);
            made->left = e;
            made->right = expression();
            expect(TokenKind::RightBracket);
            e = made;
        } else if (take(TokenKind::Dot)) {
            Expression *made = make(Expression::Kind::Field, current.at);
            made->left = e;
            if (at(TokenKind::Integer)) {
                made->value = current.value;
                advance();
            } else if (at(TokenKind::Float)) {
                /* t.0.1: lexed as a number */
                unsupported("`.0.1` without parentheses");
            } else if (at(TokenKind::Await)) {
                unsupported("`.await`");
            } else {
                PathSegment s = segment(true);
                made->name = s.name;
                if (take(TokenKind::LeftParenthesis)) {
                    made->kind = Expression::Kind::MethodCall;
                    made->method = unit.pool.make<PathSegment>();
                    *made->method = s;
                    OwnedArray<Expression *> items;
                    while (!at(TokenKind::RightParenthesis)) {
                        items.append(expression());
                        if (!take(TokenKind::Comma))
                            break;
                    }
                    expect(TokenKind::RightParenthesis);
                    made->items = unit.pool.list(items);
                }
            }
            e = made;
        } else {
            return e;
        }
    }
}

Expression *Parser::struct_literal(Path *of)
{
    Expression *e = make(Expression::Kind::Struct, of->at);
    e->path = of;
    OwnedArray<FieldValue> fields;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        if (take(TokenKind::DotDot)) {
            e->left = expression(); /* the fields not named are its */
            break;
        }
        FieldValue f;
        f.at = current.at;
        f.name = identifier();
        if (take(TokenKind::Colon)) {
            f.value = expression();
        } else {
            f.value = make(Expression::Kind::Path, f.at);
            f.value->path = unit.pool.make<Path>();
            f.value->path->at = f.at;
            f.value->path->scope = scope;
            PathSegment s{.name = f.name, .at = f.at};
            f.value->path->segments = unit.pool.list(&s, 1);
        }
        fields.append(f);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightBrace);
    e->fields = unit.pool.list(fields);
    return e;
}

Expression *Parser::path_expression()
{
    Path *p = path(true);
    if (at(TokenKind::Not) && !p->of && p->segments.count == 1)
        return macro_call(p);
    if (!no_struct && take(TokenKind::LeftBrace))
        return struct_literal(p);
    Expression *e = make(Expression::Kind::Path, p->at);
    e->path = p;
    return e;
}

/* (), (e), (a, b) */
Expression *Parser::parenthesized()
{
    Location where = current.at;
    advance();
    OwnedArray<Expression *> items;
    bool comma = true;
    while (comma && !at(TokenKind::RightParenthesis)) {
        items.append(expression());
        comma = take(TokenKind::Comma);
    }
    expect(TokenKind::RightParenthesis);
    if (items.size() == 1 && !comma) {
        items[0]->is_parenthesized = true;
        return items[0];
    }
    Expression *e = make(Expression::Kind::Tuple, where);
    e->items = unit.pool.list(items);
    return e;
}

Expression *Parser::array()
{
    Expression *e = make(Expression::Kind::Array, current.at);
    advance();
    OwnedArray<Expression *> items;
    while (!at(TokenKind::RightBracket)) {
        items.append(expression());
        if (items.size() == 1 && take(TokenKind::Semicolon)) {
            e->kind = Expression::Kind::Repeat;
            e->left = items[0];
            e->right = expression();
            break;
        }
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightBracket);
    e->items = unit.pool.list(items);
    return e;
}

/* a condition: an expression in which `let p = e` may be an operand of &&
   (unary parses it; the checker refuses it anywhere else) */
Expression *Parser::condition()
{
    return expression_before_block();
}

Expression *Parser::if_expression()
{
    Expression *e = make(Expression::Kind::If, current.at);
    if (depth > deepest_nesting) {
        unsupported("an `else if` chain this long");
        e->kind = Expression::Kind::Tuple;
        return e;
    }
    depth++;
    advance();
    e->left = condition();
    e->third = block_expression();
    if (take(TokenKind::Else)) {
        if (at(TokenKind::If))
            e->right = if_expression();
        else
            e->right = block_expression();
    }
    depth--;
    return e;
}

Expression *Parser::loop_expression(Name label)
{
    Expression *e = make(Expression::Kind::Loop, current.at);
    if (take(TokenKind::While)) {
        e->kind = Expression::Kind::While;
        e->left = condition();
    } else if (take(TokenKind::For)) {
        e->kind = Expression::Kind::For;
        e->pattern = pattern();
        expect(TokenKind::In);
        e->left = expression_before_block();
    } else if (at(TokenKind::LeftBrace)) {
        unsupported("a labeled block");
    } else {
        expect(TokenKind::Loop);
    }
    e->name = label;
    e->block = block();
    return e;
}

Expression *Parser::match_expression()
{
    Expression *e = make(Expression::Kind::Match, current.at);
    advance();
    e->left = expression_before_block();
    expect(TokenKind::LeftBrace);
    OwnedArray<Arm> arms;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        Attributes given = attributes();
        Arm arm;
        arm.pattern = pattern();
        if (take(TokenKind::If))
            arm.guard = condition();
        expect(TokenKind::FatArrow);
        bool braced = at(TokenKind::LeftBrace);
        if (braced) {
            arm.body = block_expression();
            braced = at(TokenKind::Comma) || at(TokenKind::RightBrace) ||
                     (!at(TokenKind::Dot) && !at(TokenKind::Question));
            if (!braced)
                arm.body = postfix(arm.body);
        } else {
            arm.body = expression();
        }
        if (!given.is_left_out)
            arms.append(arm);
        if (!take(TokenKind::Comma) && !braced && !at(TokenKind::RightBrace))
            fail(",");
    }
    expect(TokenKind::RightBrace);
    e->arms = unit.pool.list(arms);
    return e;
}

Expression *Parser::block_expression()
{
    Expression *e = make(Expression::Kind::Block, current.at);
    e->is_unsafe = take(TokenKind::Unsafe);
    e->block = block();
    return e;
}

/* return, break and continue */
Expression *Parser::jump()
{
    Expression *e = make(Expression::Kind::Return, current.at);
    if (at(TokenKind::Break))
        e->kind = Expression::Kind::Break;
    else if (at(TokenKind::Continue))
        e->kind = Expression::Kind::Continue;
    advance();
    if (e->kind != Expression::Kind::Return && at(TokenKind::Lifetime)) {
        e->name = current.name;
        advance();
    }
    if (e->kind != Expression::Kind::Continue &&
        !ends_range(current.kind, no_struct))
        e->left = binary(precedence::Assign);
    return e;
}

Expression *Parser::primary()
{
    Expression *e = make(Expression::Kind::Integer, current.at);
    switch (current.kind) {
    case TokenKind::Integer:
    case TokenKind::Byte:
    case TokenKind::Character:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::CString:
    case TokenKind::True:
    case TokenKind::False:
        break;
    case TokenKind::LeftParenthesis:
        return parenthesized();
    case TokenKind::LeftBracket:
        return array();
    case TokenKind::LeftBrace:
    case TokenKind::Unsafe:
        return block_expression();
    case TokenKind::If:
        return if_expression();
    case TokenKind::Match:
        return match_expression();
    case TokenKind::While:
    case TokenKind::For:
    case TokenKind::Loop:
        return loop_expression({});
    case TokenKind::Lifetime: {
        Name label = current.name;
        advance();
        expect(TokenKind::Colon);
        return loop_expression(label);
    }
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue:
        return jump();
    case TokenKind::Or:
    case TokenKind::OrOr:
    case TokenKind::Move:
        unsupported("a closure");
        return e;
    case TokenKind::Identifier:
    case TokenKind::PathSeparator:
    case TokenKind::Crate:
    case TokenKind::SelfValue:
    case TokenKind::SelfType:
    case TokenKind::Super:
    case TokenKind::Less:
    case TokenKind::ShiftLeft:
        return path_expression();
    default:
        fail("an expression");
        return e;
    }
    e->value = current.value;
    e->floating = current.floating;
    e->text = current.text;
    e->suffix = current.suffix;
    switch (current.kind) {
    case TokenKind::Byte:
        e->suffix = unit.intern("u8");
        break;
    case TokenKind::Character:
        e->kind = Expression::Kind::Character;
        break;
    case TokenKind::Float:
        e->kind = Expression::Kind::Float;
        break;
    case TokenKind::String:
        e->kind = Expression::Kind::String;
        break;
    case TokenKind::ByteString:
        e->kind = Expression::Kind::ByteString;
        break;
    case TokenKind::CString:
        e->kind = Expression::Kind::CString;
        break;
    case TokenKind::True:
    case TokenKind::False:
        e->kind = Expression::Kind::Bool;
        e->value = static_cast<uint64_t>(at(TokenKind::True));
        break;
    default:
        break;
    }
    advance();
    return e;
}

/* ---- macros ---- */

struct MacroRow {
    const char *name;
    Macro macro;
    /* a panic's message before the arguments', and without any */
    const char *prefix;
    const char *alone;
};

static constexpr auto macro_rows = std::to_array<MacroRow>({
    {.name = "print",
     .macro = Macro::Print,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "println",
     .macro = Macro::PrintLine,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "eprint",
     .macro = Macro::ErrorPrint,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "eprintln",
     .macro = Macro::ErrorPrintLine,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "panic",
     .macro = Macro::Panic,
     .prefix = "",
     .alone = "explicit panic"},
    {.name = "unreachable",
     .macro = Macro::Panic,
     .prefix = "internal error: entered unreachable code: ",
     .alone = "internal error: entered unreachable code"},
    {.name = "todo",
     .macro = Macro::Panic,
     .prefix = "not yet implemented: ",
     .alone = "not yet implemented"},
    {.name = "unimplemented",
     .macro = Macro::Panic,
     .prefix = "not implemented: ",
     .alone = "not implemented"},
    {.name = "assert",
     .macro = Macro::Assert,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "assert_eq",
     .macro = Macro::AssertEqual,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "assert_ne",
     .macro = Macro::AssertNotEqual,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "debug_assert",
     .macro = Macro::Assert,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "write",
     .macro = Macro::Write,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "writeln",
     .macro = Macro::WriteLine,
     .prefix = nullptr,
     .alone = nullptr},
});

static FormatPiece text_piece(Unit &unit, const char *text, size_t length)
{
    FormatPiece piece;
    piece.text = unit.pool.list(
        static_cast<const uint8_t *>(static_cast<const void *>(text)),
        static_cast<uint32_t>(length));
    return piece;
}

Expression *Parser::panic_with(Expression *call, const char *text)
{
    FormatPiece piece = text_piece(unit, text, strlen(text));
    call->format = unit.pool.list(&piece, 1);
    return call;
}

/* "format", arguments: the pieces and items of call */
Expression *Parser::format_arguments(Expression *call)
{
    Token string = current;
    if (!at(TokenKind::String)) {
        fail("a format string");
        return call;
    }
    advance();
    OwnedArray<Expression *> arguments;
    OwnedArray<Name> names;
    while (take(TokenKind::Comma) && !at(TokenKind::RightParenthesis) &&
           !at(TokenKind::RightBracket) && !at(TokenKind::RightBrace)) {
        Name name;
        if (at(TokenKind::Identifier) && ahead(1).kind == TokenKind::Equal) {
            name = identifier();
            advance();
        }
        names.append(name);
        arguments.append(expression());
    }
    call->format = parse_format(unit, scope, string, names, arguments);
    call->items = unit.pool.list(arguments);
    return call;
}

Expression *Parser::macro_call(Path *name)
{
    Name macro = name->last().name;
    Expression *call = make(Expression::Kind::Macro, name->at);
    advance();
    TokenKind end = TokenKind::RightParenthesis;
    if (at(TokenKind::LeftBracket))
        end = TokenKind::RightBracket;
    else if (at(TokenKind::LeftBrace))
        end = TokenKind::RightBrace;
    else if (!at(TokenKind::LeftParenthesis))
        fail("(");
    advance();
    if (unit.is_named(macro, "cfg")) {
        call->kind = Expression::Kind::Bool;
        call->value = static_cast<uint64_t>(configuration());
        take(TokenKind::Comma);
        expect(end);
        return call;
    }
    /* matches!(e, p): match e { p => true, _ => false } */
    if (unit.is_named(macro, "matches")) {
        call->kind = Expression::Kind::Match;
        call->left = expression();
        expect(TokenKind::Comma);
        std::array<Arm, 2> arms;
        arms[0].pattern = pattern();
        if (take(TokenKind::If))
            arms[0].guard = expression();
        arms[0].body = make(Expression::Kind::Bool, call->at);
        arms[0].body->value = 1;
        arms[1].pattern = unit.pool.make<Pattern>();
        arms[1].pattern->at = call->at;
        arms[1].body = make(Expression::Kind::Bool, call->at);
        take(TokenKind::Comma);
        expect(end);
        call->arms = unit.pool.list(arms.data(), 2);
        return call;
    }
    const MacroRow *row = nullptr;
    for (const MacroRow &r : macro_rows)
        if (unit.is_named(macro, r.name))
            row = &r;
    if (!row) {
        if (!failed)
            unit.error(name->at, nullptr,
                       "the macro `%.*s!` is not supported yet",
                       unit.length_of(macro), unit.text_of(macro));
        failed = true;
        fail("");
        return call;
    }
    call->macro = row->macro;
    switch (row->macro) {
    case Macro::Panic:
        if (at(end)) {
            panic_with(call, row->alone);
        } else {
            format_arguments(call);
            FormatPiece prefix =
                text_piece(unit, row->prefix, strlen(row->prefix));
            OwnedArray<FormatPiece> pieces;
            pieces.append(prefix);
            for (const FormatPiece &p : call->format)
                pieces.append(p);
            call->format = unit.pool.list(pieces);
        }
        break;
    case Macro::Assert: {
        Location from = current.at;
        call->left = expression();
        const SourceText &written = unit.sources[source];
        const Token &last = tokens[position - 1];
        OwnedArray<char> text;
        for (const char *c = "assertion failed: "; *c; c++)
            text.append(*c);
        uint32_t end_at = last.at.at + last.length - written.base;
        for (uint32_t i = from.at - written.base; i < end_at; i++)
            text.append(written.text[i]);
        FormatPiece piece = text_piece(unit, text.data(), text.size());
        call->format = unit.pool.list(&piece, 1);
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    }
    case Macro::AssertEqual:
    case Macro::AssertNotEqual:
        call->left = expression();
        expect(TokenKind::Comma);
        call->right = expression();
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    case Macro::Write:
    case Macro::WriteLine:
        call->left = expression();
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    default:
        if (!at(end))
            format_arguments(call);
        break;
    }
    expect(end);
    return call;
}

/* ---- statements ---- */

Block *Parser::block()
{
    auto *b = unit.pool.make<Block>();
    b->at = current.at;
    if (depth > deepest_nesting) {
        unsupported("a block nested this deep");
        return b;
    }
    depth++;
    b->scope = unit.pool.make<Module>();
    b->scope->at = current.at;
    b->scope->parent = scope;
    b->scope->in_core = scope->in_core;
    b->scope->is_block = true;
    scope = b->scope;
    bool saved = no_struct;
    no_struct = false;
    expect(TokenKind::LeftBrace);
    OwnedArray<Statement> statements;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End))
        statement(statements, b->tail);
    expect(TokenKind::RightBrace);
    no_struct = saved;
    scope = scope->parent;
    b->statements = unit.pool.list(statements);
    depth--;
    return b;
}

void Parser::let_statement(OwnedArray<Statement> &out)
{
    Statement s;
    s.at = current.at;
    advance();
    s.pattern = pattern();
    if (take(TokenKind::Colon))
        s.annotation = type();
    if (take(TokenKind::Equal))
        s.value = expression();
    else
        unsupported("a `let` without a value");
    if (take(TokenKind::Else))
        s.otherwise = block();
    s.has_semicolon = true;
    expect(TokenKind::Semicolon);
    out.append(s);
}

/* an expression that ends a statement without a semicolon */
static bool is_block_like(const Expression &e)
{
    if (e.is_parenthesized)
        return false;
    switch (e.kind) {
    case Expression::Kind::Block:
    case Expression::Kind::If:
    case Expression::Kind::While:
    case Expression::Kind::Loop:
    case Expression::Kind::For:
    case Expression::Kind::Match:
        return true;
    default:
        return false;
    }
}

void Parser::statement(OwnedArray<Statement> &out, Expression *&tail)
{
    if (take(TokenKind::Semicolon))
        return;
    Attributes given = attributes();
    if (at_item()) {
        if (!scope->number)
            scope->number = ++unit.blocks_numbered;
        item(given);
        return;
    }
    size_t before = out.size();
    if (at(TokenKind::Let))
        let_statement(out);
    else
        expression_statement(out, tail);
    if (given.is_left_out) {
        out.resize(before);
        tail = nullptr;
    }
}

void Parser::expression_statement(OwnedArray<Statement> &out, Expression *&tail)
{
    Statement s;
    s.at = current.at;
    bool starts_block = false;
    switch (current.kind) {
    case TokenKind::LeftBrace:
    case TokenKind::Unsafe:
    case TokenKind::If:
    case TokenKind::While:
    case TokenKind::Loop:
    case TokenKind::For:
    case TokenKind::Match:
    case TokenKind::Lifetime:
        starts_block = true;
        break;
    default:
        break;
    }
    /* reference.statements.expression: a block-like expression is a statement
       of its own, `*x` after it another one; only a . or ? goes on with it */
    if (starts_block) {
        s.value = primary();
        if (at(TokenKind::Dot) || at(TokenKind::Question))
            s.value = postfix(s.value);
    } else {
        s.value = expression();
    }
    if (at(TokenKind::RightBrace)) {
        tail = s.value;
        return;
    }
    s.has_semicolon = take(TokenKind::Semicolon);
    if (!s.has_semicolon && !(starts_block && is_block_like(*s.value)))
        fail(";");
    out.append(s);
}

} // namespace rust
