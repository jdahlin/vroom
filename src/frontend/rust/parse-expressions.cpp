/*
 * parse-expressions.cpp: the parser's expressions, statements and the macros
 * the compiler has built in (reference.expressions, .statements).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* reference.expressions.precedence, the loosest first */
namespace precedence
{
static constexpr uint32_t Assign = 1, Range = 2, LogicalOr = 3, LogicalAnd = 4,
                          Compare = 5, Or = 6, Xor = 7, And = 8, Shift = 9,
                          Sum = 10, Product = 11, Cast = 12;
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
    case Expression::Kind::Constant:
        return true;
    default:
        return false;
    }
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
    case TokenKind::CloseGroup:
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
    if (is_too_deep()) {
        unsupported("an expression nested this deep");
        return make(Expression::Kind::Tuple, current.at);
    }
    depth++;
    Expression *left = nullptr;
    if (!at(TokenKind::DotDot) && !at(TokenKind::DotDotEqual))
        left = unary();
    left = operators(left, least);
    depth--;
    return left;
}

/* what goes on with left, by operators that bind as tightly as least */
Expression *Parser::operators(Expression *left, uint32_t least)
{
    for (;;) {
        Location where = current.at;
        if ((at(TokenKind::DotDot) || at(TokenKind::DotDotEqual)) &&
            (least <= precedence::Range || !left)) {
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
            cast->annotation = type_in("cast expression types", false);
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
        const uint32_t before = constant_blocks, from = position;
        /* (an assignment is right associative) */
        if (row->precedence == precedence::Assign) {
            made->right = binary(precedence::Assign);
            check_parentheses(from, made->right, Enclosed::Assigned);
        } else {
            made->right = binary(row->precedence + 1);
        }
        if (row->kind == Expression::Kind::LogicalAnd ||
            row->kind == Expression::Kind::LogicalOr)
            made->left->ends_temporaries = made->right->ends_temporaries = true;
        made->has_constant_block = constant_blocks != before;
        left = assignment(made);
        /* reference.expressions.precedence: a < b < c needs parentheses */
        const BinaryRow *next = binary_row(current.kind);
        if (row->precedence == precedence::Compare && next &&
            next->precedence == precedence::Compare)
            fail("parentheses around a comparison");
    }
    return left;
}

/* box value */
bool Parser::at_box() const
{
    if (!at_word("box") || !unit.is_in_core(current.at))
        return false;
    const TokenKind after = ahead(1).kind;
    return after == TokenKind::Identifier || after == TokenKind::LeftBracket ||
           after == TokenKind::Integer || after == TokenKind::OpenGroup;
}

void Parser::cannot_remove(Location where)
{
    unit.error(where, nullptr,
               "removing an expression is not supported in this position");
}

/* what follows the attributes given, which are at `at`, is an expression */
void Parser::track_next(const Attributes &given, Location at)
{
    is_tracked_next = given.is_tracked;
    if (given.is_tracked)
        gate(at, "closure_track_caller",
             "`#[track_caller]` on closures is currently unstable");
}

Expression *Parser::unary()
{
    Location where = current.at;
    /* (`#[allow(..)] f()`: a condition may leave out only a whole element or
       statement, which read their attributes themselves) */
    if (at(TokenKind::Hash)) {
        const bool begins_fragment =
            position && tokens[position - 1].kind == TokenKind::OpenGroup;
        const Attributes given = attributes(Around::Expression);
        if (!begins_fragment && !at(TokenKind::LeftBrace))
            gate(where, "stmt_expr_attributes",
                 "attributes on expressions are experimental");
        track_next(given, where);
        if (given.is_left_out && !matching)
            cannot_remove(where);
    }
    if (at_box()) {
        advance();
        Expression *e = make(Expression::Kind::Box, where);
        e->left = binary(precedence::Cast + 1);
        return e;
    }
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
            const TokenKind after = ahead(1).kind;
            if (at_word("raw") &&
                (after == TokenKind::Const || after == TokenKind::Mut)) {
                advance();
                e->is_raw = true;
                e->is_mutable = at(TokenKind::Mut);
                advance();
            } else {
                e->is_mutable = take(TokenKind::Mut);
            }
        }
        e->left = binary(precedence::Cast + 1);
        return e;
    }
    if (at(TokenKind::Let)) {
        Expression *e = make(Expression::Kind::Let, where);
        advance();
        e->pattern = pattern();
        expect(TokenKind::Equal);
        const uint32_t from = position;
        e->left = binary(precedence::LogicalAnd + 1);
        check_parentheses(from, e->left, Enclosed::LetValue);
        return e;
    }
    return postfix(primary());
}

Expression *Parser::postfix(Expression *e)
{
    bool is_behind_dot = false; /* `t.0.`, lexed as `t` `.` `0.` */
    for (;;) {
        Location where = current.at;
        if (take(TokenKind::Question)) {
            Expression *made = make(Expression::Kind::Try, where);
            made->left = e;
            e = made;
        } else if (at(TokenKind::LeftParenthesis)) {
            const Stream open = here();
            advance();
            Expression *made = make(Expression::Kind::Call, e->at);
            OwnedArray<Expression *> items;
            while (!at(TokenKind::RightParenthesis)) {
                argument(items, Enclosed::Argument);
                if (!list_goes_on(TokenKind::RightParenthesis))
                    break;
            }
            expect(TokenKind::RightParenthesis);
            made->left = e;
            made->items = unit.pool.list(items);
            e = made;
            if (resume(open)) {
                e = wrong_expression(e->at);
                advance();
            }
        } else if (at(TokenKind::LeftBracket)) {
            const Location bracket = current.at;
            advance();
            Expression *made = make(Expression::Kind::Index, e->at);
            made->name_at = bracket;
            made->left = e;
            const uint32_t from = position;
            made->right = expression();
            check_parentheses(from, made->right, Enclosed::Index);
            expect(TokenKind::RightBracket);
            e = made;
        } else if (std::exchange(is_behind_dot, false) ||
                   take(TokenKind::Dot)) {
            Expression *made = make(Expression::Kind::Field, current.at);
            made->left = e;
            if (current.suffix &&
                (at(TokenKind::Integer) || at(TokenKind::Float)))
                unit.error(current.at, nullptr,
                           "suffixes on a tuple index are invalid");
            if (at(TokenKind::Integer)) {
                made->value = current.literal->value;
                advance();
            } else if (at(TokenKind::Float)) {
                /* t.0.1: lexed as a number */
                const std::string_view digits = unit.text_at(current);
                Expression *inner = make(Expression::Kind::Field, current.at);
                inner->left = e;
                made->left = inner;
                Expression *written = inner;
                for (char c : digits) {
                    if (c == '.') {
                        written = made;
                    } else if (c >= '0' && c <= '9') {
                        written->value = written->value * 10 +
                                         static_cast<unsigned char>(c - '0');
                    } else {
                        unsupported("this number of a field");
                        break;
                    }
                }
                advance();
                if (digits.back() == '.') {
                    made = inner;
                    is_behind_dot = true;
                }
            } else if (at(TokenKind::Match)) {
                gate(current.at, "postfix_match",
                     "postfix match is experimental");
                made = match_expression(e);
            } else if (at(TokenKind::Await)) {
                made->kind = Expression::Kind::Await;
                advance();
            } else if (at_word("yield")) {
                gate(current.at, "yield_expr", "yield syntax is experimental");
                made->kind = Expression::Kind::Yield;
                has_yield = true;
                advance();
            } else {
                PathSegment s = segment(true);
                made->name = s.name;
                if (take(TokenKind::LeftParenthesis)) {
                    made->kind = Expression::Kind::MethodCall;
                    made->method = unit.pool.make<PathSegment>();
                    *made->method = s;
                    OwnedArray<Expression *> items;
                    while (!at(TokenKind::RightParenthesis)) {
                        argument(items, Enclosed::MethodArgument);
                        if (!list_goes_on(TokenKind::RightParenthesis))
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
            e->has_rest = at(TokenKind::RightBrace);
            if (!e->has_rest)
                e->left = expression(); /* the fields not named are its */
            break;
        }
        const bool is_left_out = attributes(Around::Field).is_left_out;
        const bool was_matching = matching;
        matching = matching || is_left_out;
        FieldValue f;
        f.at = current.at;
        f.name = field_name();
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
        matching = was_matching;
        if (!is_left_out)
            fields.push_back(f);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightBrace);
    e->fields = unit.pool.list(fields);
    return e;
}

/* $crate::a::b of core's */
Path *Parser::library_path(Location at,
                           common::VspanRange<const char *const> names)
{
    auto *p = unit.pool.make<Path>();
    p->at = at;
    p->scope = scope;
    p->macro_crate = unit.core;
    p->is_made = true;
    OwnedArray<PathSegment> segments;
    segments.push_back({.name = unit.intern("crate"), .at = at});
    for (const char *name : names)
        segments.push_back({.name = unit.intern(name), .at = at});
    p->segments = unit.pool.list(segments);
    return p;
}

/* do yeet e: return FromResidual::from_residual(Yeet(e)) */
Expression *Parser::yeet()
{
    static constexpr auto maker =
        std::to_array<const char *>({"ops", "FromResidual", "from_residual"});
    static constexpr auto residual =
        std::to_array<const char *>({"ops", "Yeet"});
    Expression *leaves = make(Expression::Kind::Return, current.at);
    advance();
    advance();
    Expression *value = nullptr;
    if (ends_range(current.kind, no_struct))
        value = make(Expression::Kind::Tuple, leaves->at);
    else
        value = binary(precedence::Assign);
    for (const auto &names :
         {common::VspanRange<const char *const>(
              residual.data(), residual.data() + residual.size()),
          common::VspanRange<const char *const>(maker.data(),
                                                maker.data() + maker.size())}) {
        Expression *call = make(Expression::Kind::Call, leaves->at);
        call->left = make(Expression::Kind::Path, leaves->at);
        call->left->path = library_path(leaves->at, names);
        call->items = unit.pool.list(&value, 1);
        value = call;
    }
    leaves->left = value;
    return leaves;
}

/* try { e }, as a labeled block that a `?` in it leaves:
   core::ops::Try::from_output({ e }) */
/* `try` with what is behind it */
bool Parser::at_try_block(TokenKind behind) const
{
    return scope->edition > 2015 && at_word("try") && ahead(1).kind == behind;
}

Expression *Parser::try_block()
{
    Expression *e = make(Expression::Kind::Call, current.at);
    Expression *f = make(Expression::Kind::Path, e->at);
    auto maker = std::to_array<const char *>({"ops", "Try", "from_ok"});
    if (unit.has_newer_library)
        maker[2] = "from_output";
    f->path = library_path(e->at, {maker.data(), maker.data() + maker.size()});
    e->left = f;
    Expression *value = block_expression();
    e->items = unit.pool.list(&value, 1);
    Expression *leaves = make(Expression::Kind::Break, e->at);
    leaves->left = e;
    leaves->is_try_block = true;
    Expression *made = make(Expression::Kind::Loop, e->at);
    made->is_labeled_block = made->is_try_block = true;
    made->block = unit.pool.make<Block>();
    made->block->at = e->at;
    made->block->scope = value->block->scope;
    made->block->tail = leaves;
    return made;
}

Expression *Parser::path_expression()
{
    if (at_try_block(TokenKind::LeftBrace) ||
        (at_try_block(TokenKind::OpenGroup) &&
         ahead(1).fragment == Fragment::Block)) {
        gate(current.at, "try_blocks", "`try` expression is experimental");
        advance();
        return try_block();
    }
    if (at_try_block(TokenKind::Identifier) && at_word_token(1, "bikeshed")) {
        /* try bikeshed T { } */
        gate(current.at, "try_blocks_heterogeneous",
             "`try bikeshed` expression is experimental");
        advance();
        advance();
        TypeSyntax *of = type();
        return ascribed(try_block(), of);
    }
    if (at_word("become")) {
        gate(current.at, "explicit_tail_calls",
             "`become` expression is experimental");
        /* (a call whose frame takes the place of this one's) */
        Expression *leaves = make(Expression::Kind::Return, current.at);
        advance();
        leaves->is_tail = true;
        leaves->left = binary(precedence::Assign);
        return leaves;
    }
    if (at_word("yield")) {
        gate(current.at, "yield_expr", "yield syntax is experimental");
        return yield_expression();
    }
    if (at_coroutine_block())
        return coroutine_expression();
    if (at_word("do") && unit.is_named(ahead(1).name, "yeet")) {
        gate(current.at, "yeet_expr", "`do yeet` expression is experimental");
        return yeet();
    }
    /* (`$p { x: 1 }` of a $p:path is no expression) */
    bool is_group = at(TokenKind::OpenGroup);
    Path *p = path(true);
    if (at_bang(0) && !p->of)
        return macro_expression(p);
    if (!no_struct && !is_group && at(TokenKind::LeftBrace))
        gate_qualified(*p);
    if (!no_struct && !is_group && take(TokenKind::LeftBrace))
        return struct_literal(p);
    Expression *e = make(Expression::Kind::Path, p->at);
    e->path = p;
    return e;
}

/* (), (e), (a, b) */
Expression *Parser::parenthesized()
{
    Location where = current.at;
    const Stream open = here();
    advance();
    OwnedArray<Expression *> items;
    const bool is_empty = at(TokenKind::RightParenthesis);
    /* (one behind an element that #[cfg] leaves out makes a tuple too) */
    bool comma = true, is_tuple = is_empty;
    while (comma && !at(TokenKind::RightParenthesis)) {
        element(items);
        comma = list_goes_on(TokenKind::RightParenthesis);
        is_tuple = is_tuple || comma;
    }
    expect(TokenKind::RightParenthesis);
    if (resume(open)) {
        advance();
        return wrong_expression(where);
    }
    if (items.empty() && !is_tuple && !failed)
        cannot_remove(where);
    if (items.size() == 1 && !is_tuple) {
        items[0]->is_parenthesized = true;
        items[0]->opened = where;
        return items[0];
    }
    Expression *e = make(Expression::Kind::Tuple, where);
    e->items = unit.pool.list(items);
    return e;
}

void Parser::argument(OwnedArray<Expression *> &items, Enclosed as)
{
    const uint32_t from = position;
    const size_t before = items.size();
    element(items);
    if (items.size() != before)
        check_parentheses(from, items[before], as);
}

/* one of a call's, a tuple's or an array's; #[cfg] may leave it out */
void Parser::element(OwnedArray<Expression *> &items)
{
    const Location where = current.at;
    const Attributes given = attributes(Around::Expression);
    bool is_left_out = given.is_left_out;
    track_next(given, where);
    /* ($e:expr, if it is all of the element: with the attributes in it) */
    if (at(TokenKind::OpenGroup) && ahead(1).kind == TokenKind::Hash) {
        const Stream before = here();
        skip_tree();
        const bool is_all =
            at(TokenKind::Comma) || at(TokenKind::End) || closes(current.kind);
        go_back(before);
        if (is_all) {
            advance();
            is_left_out =
                attributes(Around::Expression).is_left_out || is_left_out;
            go_back(before);
        }
    }
    /* (what it declares is left out too) */
    const bool was_matching = matching;
    matching = matching || is_left_out;
    Expression *e = expression();
    matching = was_matching;
    if (!is_left_out)
        items.push_back(e);
}

Expression *Parser::array()
{
    Expression *e = make(Expression::Kind::Array, current.at);
    advance();
    OwnedArray<Expression *> items;
    bool is_first = true;
    while (!at(TokenKind::RightBracket)) {
        element(items);
        const bool may_repeat = is_first && !items.empty();
        is_first = false;
        if (may_repeat && take(TokenKind::Semicolon)) {
            e->kind = Expression::Kind::Repeat;
            e->left = items[0];
            e->right = constant_argument(false);
            break;
        }
        if (!list_goes_on(TokenKind::RightBracket))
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
    Expression *e = expression_before_block();
    e->ends_temporaries = true;
    return e;
}

/* `if let p = v { a } else { b }` as `match v { p => a, _ => b }`: until 2024
   v's temporaries live as long */
void Parser::match_of_if(Expression &e)
{
    if (!e.right)
        e.right = make(Expression::Kind::Tuple, e.at);
    auto *any = unit.pool.make<Pattern>();
    any->at = e.at;
    OwnedArray<Arm> arms;
    arms.push_back({.pattern = e.left->pattern, .body = e.third});
    arms.push_back({.pattern = any, .body = e.right});
    e.kind = Expression::Kind::Match;
    e.is_if = true;
    e.arms = unit.pool.list(arms);
    e.left = e.left->left;
    e.third = e.right = nullptr;
}

Expression *Parser::if_expression()
{
    Expression *e = make(Expression::Kind::If, current.at);
    if (is_too_deep()) {
        unsupported("an `else if` chain this long");
        e->kind = Expression::Kind::Tuple;
        return e;
    }
    depth++;
    advance();
    const uint32_t from = position;
    e->left = condition();
    check_parentheses(from, e->left, Enclosed::Condition);
    const uint32_t before = constant_blocks;
    e->third = block_expression();
    if (take(TokenKind::Else)) {
        if (at(TokenKind::If))
            e->right = if_expression();
        else
            e->right = block_expression();
    }
    e->has_constant_block = constant_blocks != before;
    depth--;
    if (unit.edition_at(e->at, *scope) < 2024 && e->left &&
        e->left->kind == Expression::Kind::Let)
        match_of_if(*e);
    return e;
}

Expression *Parser::loop_expression(const Token &label)
{
    Expression *e = make(Expression::Kind::Loop, current.at);
    if (take(TokenKind::While)) {
        e->kind = Expression::Kind::While;
        const uint32_t from = position;
        e->left = condition();
        check_parentheses(from, e->left, Enclosed::WhileCondition);
        if (e->left && e->left->kind == Expression::Kind::Bool &&
            e->left->value)
            unit.lint(Lint::WhileTrue, e->at,
                      "denote infinite loops with `loop { ... }`");
    } else if (take(TokenKind::For)) {
        if (at(TokenKind::Await))
            gate(e->at, "async_for_loop", "`for await` loops are experimental");
        if (take(TokenKind::Await))
            return for_await(e, label);
        e->kind = Expression::Kind::For;
        e->pattern = pattern();
        expect(TokenKind::In);
        const uint32_t from = position;
        e->left = expression_before_block();
        check_parentheses(from, e->left, Enclosed::Iterated);
    } else if (at(TokenKind::LeftBrace)) {
        /* 'a: { v }, as 'a: loop { break 'a { v } } that only a jump which
           names it leaves */
        Expression *leaves = make(Expression::Kind::Break, current.at);
        leaves->name = label.name;
        leaves->name_at = label.at;
        leaves->left = make(Expression::Kind::Block, current.at);
        leaves->is_labeled_block = true;
        leaves->left->block = block();
        leaves->left->block->is_labeled = true;
        e->is_labeled_block = true;
        e->block = unit.pool.make<Block>();
        e->block->at = e->at;
        e->block->scope = leaves->left->block->scope;
        e->block->tail = leaves;
        e->name = label.name;
        e->name_at = label.at;
        return e;
    } else {
        expect(TokenKind::Loop);
    }
    e->name = label.name;
    e->name_at = label.at;
    e->block = block();
    if (at(TokenKind::Else)) {
        const char *word = "loop";
        if (e->kind == Expression::Kind::While)
            word = "while";
        else if (e->kind == Expression::Kind::For)
            word = "for";
        unit.error(current.at, nullptr, "`%s...else` loops are not supported",
                   word);
        advance();
        block();
    }
    return e;
}

/* of: `of.match { ... }` */
/* loop {}: what is behind a pattern that nothing matches */
Expression *Parser::endless(Location where)
{
    Expression *e = make(Expression::Kind::Loop, where);
    e->block = unit.pool.make<Block>();
    e->block->at = where;
    e->block->scope = scope;
    return e;
}

Expression *Parser::match_expression(Expression *of)
{
    Expression *e = make(Expression::Kind::Match, current.at);
    advance();
    e->left = of;
    const uint32_t from = position;
    if (!of) {
        e->left = expression_before_block();
        check_parentheses(from, e->left, Enclosed::Matched);
    }
    if (matching && at(TokenKind::LeftBrace)) {
        skip_tree();
        return e;
    }
    const Stream open = here();
    expect(TokenKind::LeftBrace);
    const bool is_open = !failed;
    Attributes own;
    inner_attributes(own);
    OwnedArray<Arm> arms;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        Attributes given = attributes(Around::Arm);
        const bool was_matching = matching;
        matching = matching || given.is_left_out;
        Arm arm;
        arm.pattern = pattern();
        if (take(TokenKind::If)) {
            arm.guard = expression();
            arm.guard->ends_temporaries = true;
        }
        bool is_complete = false;
        if (!at(TokenKind::FatArrow) && matches_nothing(*arm.pattern)) {
            arm.body = endless(arm.pattern->at);
        } else {
            expect(TokenKind::FatArrow);
            const uint32_t start = position;
            arm.body = statement_expression(is_complete);
            arm.body->is_arm = true;
            check_parentheses(start, arm.body, Enclosed::ArmValue);
        }
        matching = was_matching;
        if (!given.is_left_out)
            arms.push_back(arm);
        if (!take(TokenKind::Comma) && !is_complete &&
            !at(TokenKind::RightBrace))
            fail(",");
    }
    expect(TokenKind::RightBrace);
    if (is_open && resume(open)) {
        advance();
        return wrong_expression(e->at);
    }
    e->arms = unit.pool.list(arms);
    return e;
}

Expression *Parser::block_expression()
{
    Expression *e = make(Expression::Kind::Block, current.at);
    e->is_unsafe = take(TokenKind::Unsafe);
    if (e->is_unsafe)
        unit.lint(Lint::UnsafeCode, e->at, "usage of an `unsafe` block");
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
        e->name_at = current.at;
        advance();
    }
    /* (`if return { }` lacks its block: the braces are what is returned) */
    const bool ends_at_brace = no_struct && e->kind != Expression::Kind::Return;
    if (e->kind != Expression::Kind::Continue &&
        !ends_range(current.kind, ends_at_brace)) {
        const uint32_t from = position;
        e->left = binary(precedence::Assign);
        if (e->kind == Expression::Kind::Return)
            check_parentheses(from, e->left, Enclosed::Returned);
        else if (!e->name)
            check_parentheses(from, e->left, Enclosed::Broken);
    }
    return e;
}

Expression *Parser::yield_expression()
{
    Expression *e = make(Expression::Kind::Yield, current.at);
    advance();
    has_yield = true;
    if (!ends_range(current.kind, no_struct))
        e->left = binary(precedence::Assign);
    return e;
}

/* reference.expressions.closure */
Expression *Parser::closure()
{
    Expression *e = make(Expression::Kind::Closure, current.at);
    if (is_too_deep()) {
        unsupported("a closure nested this deep");
        return e;
    }
    depth++;
    const bool is_coroutine = is_coroutine_next, had_yield = has_yield;
    is_coroutine_next = has_yield = false;
    e->is_tracked = std::exchange(is_tracked_next, false);
    /* for<'a> |x: &'a u8| -> ...; `use ||`, whose captures are its own too */
    if (at(TokenKind::For))
        gate(current.at, "closure_lifetime_binder",
             "`for<...>` binders for closures are experimental");
    const bool has_binder = at(TokenKind::For);
    higher_ranked();
    if (has_binder) {
        e->add_more(unit.pool).has_binder = true;
        e->add_more(unit.pool).binder = last_binder;
    }
    /* for<'a> async |x: &'a u8| */
    Expression *coroutine = nullptr;
    if (has_binder && at(TokenKind::Async)) {
        coroutine = make(Expression::Kind::Closure, current.at);
        coroutine->coroutine = coroutine_word();
    }
    if (at(TokenKind::Use))
        gate(current.at, "ergonomic_clones",
             "ergonomic clones are experimental");
    e->is_move = take(TokenKind::Move) || take(TokenKind::Use);
    OwnedArray<Parameter> parameters;
    /* (`move(a)` is one to a macro only) */
    if (e->is_move && matching && at(TokenKind::LeftParenthesis)) {
        skip_tree();
        depth--;
        return e;
    }
    if (!take(TokenKind::OrOr)) {
        expect(TokenKind::Or);
        while (!at(TokenKind::Or) && !at(TokenKind::End)) {
            const bool is_left_out = attributes(Around::Parameter).is_left_out;
            Parameter p;
            pattern_place.keeps_alternatives = true;
            p.pattern = pattern_alternative();
            if (take(TokenKind::Colon))
                p.type = type_in("closure parameters");
            if (!is_left_out)
                parameters.push_back(p);
            if (!take(TokenKind::Comma))
                break;
        }
        /* |a: i32|| b */
        if (at(TokenKind::OrOr))
            split(TokenKind::Or);
        else
            expect(TokenKind::Or);
    }
    if (!parameters.empty())
        e->add_more(unit.pool).parameters = unit.pool.list(parameters);
    MovedIn moved{.outer = moved_in, .made = {}};
    moved_in = &moved;
    if (take(TokenKind::Arrow)) {
        e->annotation = type_in("closure return types", false);
        e->left = block_expression();
    } else {
        const uint32_t from = position;
        e->left = binary(precedence::Assign);
        check_parentheses(from, e->left, Enclosed::ClosureBody);
    }
    e->left->ends_temporaries = true;
    if (is_coroutine || has_yield)
        e->coroutine = Coroutine::Yielding;
    has_yield = had_yield;
    depth--;
    moved_in = moved.outer;
    if (coroutine)
        calls_make(e, coroutine);
    return behind_moved(e, moved);
}

/* move(value) in a closure: the variable that value goes to where the closure
   is made */
Expression *Parser::moved_expression()
{
    const Location at_word = current.at;
    gate(at_word, "move_expr", "`move(expr)` syntax is experimental");
    advance();
    MovedIn *own = moved_in;
    if (own)
        moved_in = own->outer;
    expect(TokenKind::LeftParenthesis);
    Expression *value = expression();
    expect(TokenKind::RightParenthesis);
    moved_in = own;
    if (!own) {
        if (!matching && !failed)
            unit.error(at_word, nullptr,
                       "`move(expr)` is only supported in closures");
        return value;
    }
    std::array<char, 24> name{};
    snprintf(name.data(), name.size(), "move#%u", ++moved_numbered);
    const Name kept = unit.intern(name.data());
    Pattern *variable = binding_of(kept, at_word);
    variable->is_moved_in = true;
    own->made.push_back({.pattern = variable,
                         .value = value,
                         .has_semicolon = true,
                         .at = at_word});
    /* (a value, though it is behind an &: it is moved out of the closure) */
    auto *block = unit.pool.make<Block>();
    block->at = at_word;
    block->scope = scope;
    block->tail = path_to(kept, at_word);
    Expression *made = make(Expression::Kind::Block, at_word);
    made->block = block;
    return made;
}

/* { let moved = value; closure } */
Expression *Parser::behind_moved(Expression *closure, const MovedIn &moved)
{
    if (moved.made.empty() || matching)
        return closure;
    auto *block = unit.pool.make<Block>();
    block->at = closure->at;
    block->scope = scope;
    block->statements = unit.pool.list(moved.made);
    block->tail = closure;
    Expression *made = make(Expression::Kind::Block, closure->at);
    made->block = block;
    return made;
}

/* what a macro's fragment matched, as one operand */
Expression *Parser::group()
{
    switch (current.fragment) {
    case Fragment::Path:
        return path_expression();
    case Fragment::Block:
        return block_expression();
    case Fragment::Expression:
    case Fragment::Literal:
        break;
    default:
        fail("an expression");
        break;
    }
    Location where = current.at;
    advance();
    if (failed)
        return make(Expression::Kind::Tuple, where);
    Expression *e = expression();
    expect(TokenKind::CloseGroup);
    /* (`if $c` is not `if let`; one that is a block needs no ; after it) */
    e->is_parenthesized = !is_block_like(*e);
    return e;
}

/* a number's digits without its suffix, for concat! */
static List<uint8_t> float_text(Unit &unit, const Token &t)
{
    std::string_view spelled = unit.text_at(t);
    if (t.suffix)
        spelled.remove_suffix(static_cast<size_t>(unit.length_of(t.suffix)));
    OwnedArray<uint8_t> digits;
    for (char c : spelled)
        digits.push_back(static_cast<uint8_t>(c));
    return unit.pool.list(digits);
}

Expression *Parser::primary()
{
    Expression *e = make(Expression::Kind::Integer, current.at);
    e->may_overflow = allows_overflow;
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
    case TokenKind::OpenGroup:
        return group();
    case TokenKind::LeftParenthesis:
        return parenthesized();
    case TokenKind::LeftBracket:
        return array();
    case TokenKind::LeftBrace:
    case TokenKind::Unsafe:
        return block_expression();
    case TokenKind::Const: {
        /* (one that a constant may call) */
        const TokenKind after = ahead(1).kind;
        if (after == TokenKind::Move || after == TokenKind::Or ||
            after == TokenKind::OrOr || after == TokenKind::Use) {
            gate(current.at, "const_closures",
                 "const closures are experimental");
            advance();
            gate(current.at, "const_closures",
                 "const closures are experimental");
            Expression *made = closure();
            made->is_constant = true;
            return made;
        }
        Expression *constant = make(Expression::Kind::Constant, current.at);
        advance();
        constant_blocks++;
        constant->left = block_expression();
        return constant;
    }
    case TokenKind::If:
        return if_expression();
    case TokenKind::Match:
        return match_expression(nullptr);
    case TokenKind::For:
        if (at_closure_binder())
            return closure();
        return loop_expression({});
    case TokenKind::While:
    case TokenKind::Loop:
        return loop_expression({});
    case TokenKind::Lifetime: {
        Token label = current;
        advance();
        expect(TokenKind::Colon);
        return loop_expression(label);
    }
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue:
        return jump();
    case TokenKind::Move:
        if (ahead(1).kind == TokenKind::LeftParenthesis && !matching)
            return moved_expression();
        return closure();
    case TokenKind::Or:
    case TokenKind::OrOr:
    case TokenKind::Use:
        return closure();
    case TokenKind::Async:
        return coroutine_expression();
    case TokenKind::Static: {
        advance();
        Expression *made = closure();
        made->is_static = true;
        return made;
    }
    case TokenKind::Identifier:
    case TokenKind::PathSeparator:
    case TokenKind::Crate:
    case TokenKind::DollarCrate:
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
    e->value = current.literal->value;
    e->floating = current.literal->floating;
    e->single = current.literal->single;
    e->text = current.literal->text;
    e->suffix = current.suffix;
    e->is_wrong = current.is_wrong;
    e->is_too_large = current.is_too_large;
    switch (current.kind) {
    case TokenKind::Byte:
        if (e->suffix)
            unit.error(e->at, nullptr, "suffixes on byte literals are invalid");
        e->suffix = unit.intern("u8");
        break;
    case TokenKind::Character:
        e->kind = Expression::Kind::Character;
        break;
    case TokenKind::Float:
        e->kind = Expression::Kind::Float;
        e->text = float_text(unit, current);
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

/* ---- statements ---- */

Block *Parser::block()
{
    auto *b = unit.pool.make<Block>();
    if (at(TokenKind::OpenGroup) && current.fragment == Fragment::Block) {
        advance();
        b = block();
        expect(TokenKind::CloseGroup);
        return b;
    }
    b->at = current.at;
    if (matching && at(TokenKind::LeftBrace)) {
        skip_tree();
        return b;
    }
    if (is_too_deep()) {
        unsupported("a block nested this deep");
        return b;
    }
    depth++;
    b->scope = unit.pool.make<Module>();
    b->scope->at = current.at;
    b->scope->parent = scope;
    b->scope->in_core = scope->in_core;
    b->scope->is_block = true;
    b->scope->block = b;
    b->scope->edition = scope->edition;
    b->scope->function = body_of;
    body_of = nullptr;
    scope = b->scope;
    const MacroRules *outside = textual;
    bool saved = no_struct;
    no_struct = false;
    const Stream open = here();
    expect(TokenKind::LeftBrace);
    const bool is_open = !failed;
    Attributes given;
    inner_attributes(given);
    OwnedArray<Statement> statements;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        const size_t before = statements.size();
        statement(statements, b->tail);
        if (failed)
            statements.resize(before);
    }
    if (is_open && resume(open))
        b->tail = wrong_expression(b->at);
    expect(TokenKind::RightBrace);
    b->ends_tail = unit.edition_at(b->at, *scope) >= 2024;
    if (b->tail && b->ends_tail)
        b->tail->ends_temporaries = true;
    no_struct = saved;
    scope = scope->parent;
    textual = outside;
    b->statements = unit.pool.list(statements);
    depth--;
    return b;
}

void Parser::let_statement(OwnedArray<Statement> &out)
{
    Statement s;
    s.at = current.at;
    advance();
    pattern_place.keeps_alternatives = true;
    s.pattern = pattern();
    if (take(TokenKind::Colon)) {
        const char *where = "the type of variable bindings";
        if (!matching &&
            unit.has_feature(*scope->root(), "impl_trait_in_bindings"))
            where = nullptr;
        const bool was_variable = std::exchange(is_variable_type, true);
        s.annotation = type_in(where);
        is_variable_type = was_variable;
    }
    if (take(TokenKind::Equal)) {
        const uint32_t from = position;
        s.value = expression();
        Enclosed as = Enclosed::Assigned;
        if (at(TokenKind::Else))
            as = Enclosed::AssignedOrElse;
        check_parentheses(from, s.value, as);
    }
    if (s.value && at(TokenKind::Else)) {
        if (position && tokens[position - 1].kind == TokenKind::RightBrace)
            unit.error(tokens[position - 1].at, nullptr,
                       "right curly brace `}` before `else` in a `let...else` "
                       "statement not allowed");
        advance();
        s.otherwise = block();
    }
    s.has_semicolon = true;
    expect(TokenKind::Semicolon);
    out.push_back(s);
    if (matches_nothing(*s.pattern))
        out.push_back(
            {.value = endless(s.at), .has_semicolon = true, .at = s.at});
}

/* `{ 1 } #[cfg(...)] { 2 }`: behind what is left out, the block's end is that
   of the statement before */
void Parser::last_is_tail(OwnedArray<Statement> &out, Expression *&tail)
{
    if (out.empty() || (!at(TokenKind::RightBrace) && !at(TokenKind::End)))
        return;
    const Statement &last = out[out.size() - 1];
    if (last.has_semicolon || last.pattern || !last.value)
        return;
    tail = last.value;
    out.pop_back();
}

void Parser::statement(OwnedArray<Statement> &out, Expression *&tail)
{
    const List<Name> outside = helpers;
    attributed_statement(out, tail);
    helpers = outside;
}

void Parser::attributed_statement(OwnedArray<Statement> &out, Expression *&tail)
{
    if (at(TokenKind::Semicolon)) {
        unit.lint(Lint::RedundantSemicolons, current.at,
                  "unnecessary trailing semicolon");
        while (take(TokenKind::Semicolon)) {
        }
        return;
    }
    const uint32_t gated = unit.gated.size();
    Attributes given = attributes(Around::Block);
    /* (what a macro is given is only looked at) */
    if (matching && at(TokenKind::OpenGroup) &&
        (current.fragment == Fragment::Item ||
         current.fragment == Fragment::Statement)) {
        skip_tree();
        return;
    }
    /* `$e;` of a macro's call is that call's statement: it may become items */
    if (!matching && at(TokenKind::OpenGroup) &&
        ahead(1).kind == TokenKind::Identifier &&
        ahead(2).kind == TokenKind::Not && opens(ahead(3).kind) &&
        given.begins == position) {
        const uint32_t end = closing(position);
        if (closing(position + 3) + 1 == end &&
            tokens[end + 1].kind == TokenKind::Semicolon) {
            const Stream outside = here();
            OwnedArray<Token> call;
            for (uint32_t i = position + 1; i < end; i++)
                call.push_back(tokens[i]);
            call.push_back(tokens[end + 1]);
            call.push_back(tokens[end]);
            call.back().kind = TokenKind::End;
            tokens = unit.pool.list(call);
            go_to(0);
            statement(out, tail);
            go_back(outside);
            if (!failed) {
                skip_tree();
                advance();
            }
            return;
        }
    }
    /* (what an empty statement has goes with it) */
    const bool is_fragment = at(TokenKind::OpenGroup) &&
                             ahead(1).kind == TokenKind::Semicolon &&
                             ahead(2).kind == TokenKind::CloseGroup;
    if (is_fragment)
        skip_tree();
    if (is_fragment || (given.begins != position && !given.macro.macro &&
                        take(TokenKind::Semicolon))) {
        unit.gated.resize(gated);
        return;
    }
    size_t before = out.size();
    if (at(TokenKind::Super) && ahead(1).kind == TokenKind::Let) {
        gate(current.at, "super_let", "`super let` is experimental");
        advance();
        let_statement(out);
        if (!out.empty() && !failed)
            out[out.size() - 1].is_super = true;
        if (given.is_left_out)
            out.resize(before);
        return;
    }
    if (given.macro.macro && !given.is_left_out && !matching) {
        Stream outside;
        if (!enter_attribute(given, given.macro, outside))
            return;
        while (!at(TokenKind::End))
            statement(out, tail);
        leave(outside);
        return;
    }
    if (at_item()) {
        if (!scope->number)
            scope->number = unit.block_number(*scope, body_place);
        Statement s;
        s.at = current.at;
        bool defines = at_word("macro_rules") && !given.is_left_out;
        item(given);
        s.defines = textual;
        if (defines && !failed)
            out.push_back(s);
        if (given.is_left_out)
            last_is_tail(out, tail);
        for (const AttributeMacro &by : given.derived_by) {
            Stream outside;
            if (given.is_left_out || matching ||
                !enter_attribute(given, by, outside))
                return;
            while (!at(TokenKind::End))
                statement(out, tail);
            leave(outside);
        }
        return;
    }
    bool was_matching = matching;
    matching = matching || given.is_left_out;
    if (at(TokenKind::Let))
        let_statement(out);
    else if (!macro_statement(out, tail))
        expression_statement(out, tail);
    matching = was_matching;
    if (given.is_left_out) {
        out.resize(before);
        tail = nullptr;
        last_is_tail(out, tail);
    }
}

static bool starts_with_block(TokenKind first)
{
    switch (first) {
    case TokenKind::LeftBrace:
    case TokenKind::Unsafe:
    case TokenKind::If:
    case TokenKind::While:
    case TokenKind::Loop:
    case TokenKind::For:
    case TokenKind::Match:
    case TokenKind::Lifetime:
    case TokenKind::Const:
        return true;
    default:
        return false;
    }
}

/* for<'a>, whose names are a closure's */
bool Parser::at_closure_binder() const
{
    const TokenKind behind = ahead(2).kind;
    return at(TokenKind::For) && ahead(1).kind == TokenKind::Less &&
           (behind == TokenKind::Lifetime || behind == TokenKind::Greater);
}

/* whether the group here has no more in it than what a primary() reads */
bool Parser::is_one_primary()
{
    const Stream before = here();
    bool was_matching = matching;
    matching = true;
    advance();
    primary();
    bool is_all = at(TokenKind::CloseGroup);
    matching = was_matching;
    go_back(before);
    return is_all;
}

/* a statement's expression or a match arm's; it is complete, nothing has to
   be behind it, if it is block-like */
Expression *Parser::statement_expression(bool &is_complete)
{
    bool starts_block =
        starts_with_block(current.kind) || at_try_block(TokenKind::LeftBrace);
    /* ($e:expr too, if a block is all it is) */
    if (at(TokenKind::OpenGroup) && (current.fragment == Fragment::Block ||
                                     current.fragment == Fragment::Expression))
        starts_block = starts_with_block(ahead(1).kind) && is_one_primary();
    /* reference.statements.expression: a block-like expression is a statement
       of its own, `*x` after it another one; only a . or ? goes on with it */
    if (starts_block) {
        Expression *made = primary();
        if (at(TokenKind::Dot) || at(TokenKind::Question))
            made = postfix(made);
        is_complete = is_block_like(*made);
        if (is_complete)
            return made;
        return operators(made, precedence::Assign);
    }
    return expression();
}

void Parser::expression_statement(OwnedArray<Statement> &out, Expression *&tail)
{
    Statement s;
    s.at = current.at;
    bool is_complete = false;
    const uint32_t from = position;
    s.value = statement_expression(is_complete);
    /* (a contract's condition is in parentheses) */
    if (closes(current.kind) || at(TokenKind::End)) {
        tail = s.value;
        if (at(TokenKind::RightBrace))
            check_parentheses(from, s.value, Enclosed::BlockValue);
        return;
    }
    s.has_semicolon = take(TokenKind::Semicolon);
    if (!s.has_semicolon && !is_complete) {
        expect(TokenKind::Semicolon);
        s.has_semicolon = true;
    }
    out.push_back(s);
}

} // namespace rust

} // extern "C++"
