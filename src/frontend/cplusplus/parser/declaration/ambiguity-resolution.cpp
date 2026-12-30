/*
 * ambiguity-resolution.cpp: [dcl.ambig.res] Ambiguity resolution: a type-id
 * against an expression.  ([dcl.ambig.res]/1 and /3, a declaration against
 * a function-style cast, are with the declarators they concern:
 * declarator.cpp, parameter-declaration-clause.cpp.)
 *
 * [dcl.ambig.res]/2: "An ambiguity can arise from the similarity between a
 * function-style cast and a type-id. The resolution is that any construct
 * that could possibly be a type-id in its syntactic context shall be
 * considered a type-id."
 */
module;

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * Whether a cast-expression can start at the current token: what makes
 * ( type-id ) before it the cast notation of [expr.cast].  The tokens that
 * begin a primary-expression, a postfix-expression or a unary-expression.
 */
bool Parser::cast_expression_follows()
{
    const Token &t = peek();
    if (t.kind == TokenKind::Identifier || t.literal != LiteralKind::None)
        return true;
    if (t.kind == TokenKind::Keyword) {
        switch (keyword_of(t)) {
        case StandardKeyword::This:
        case StandardKeyword::Sizeof:
        case StandardKeyword::Alignof:
        case StandardKeyword::Noexcept:
        case StandardKeyword::New:
        case StandardKeyword::Delete:
        case StandardKeyword::Typeid:
        case StandardKeyword::DynamicCast:
        case StandardKeyword::StaticCast:
        case StandardKeyword::ReinterpretCast:
        case StandardKeyword::ConstCast:
        case StandardKeyword::Operator:
        case StandardKeyword::Decltype:
        case StandardKeyword::Typename:
        case StandardKeyword::Requires:
        case StandardKeyword::CoAwait:
        case StandardKeyword::Auto:
        case StandardKeyword::Char:
        case StandardKeyword::Char8T:
        case StandardKeyword::Char16T:
        case StandardKeyword::Char32T:
        case StandardKeyword::WcharT:
        case StandardKeyword::Bool:
        case StandardKeyword::Short:
        case StandardKeyword::Int:
        case StandardKeyword::Long:
        case StandardKeyword::Signed:
        case StandardKeyword::Unsigned:
        case StandardKeyword::Float:
        case StandardKeyword::Double:
        case StandardKeyword::Void:
        /* an extension's keyword may be an operand (__func__, a builtin) */
        case StandardKeyword::Extension:
            return true;
        default:
            return false;
        }
    }
    /* [ext:gnu_labels_as_values]: (char *)&&label */
    if (at(PreprocessingOpOrPunc::AmpersandAmpersand))
        return at_identifier(1) &&
               tokens.files.behavior.has(Extension::GnuLabelsAsValues);
    /* (() is no expression: (T::max)() calls what the parentheses name,
       whatever T::max is) */
    if (at(PreprocessingOpOrPunc::LeftParenthesis) &&
        at(PreprocessingOpOrPunc::RightParenthesis, 1))
        return false;
    return at(PreprocessingOpOrPunc::LeftParenthesis) ||
           at(PreprocessingOpOrPunc::LeftBracket) ||
           at(PreprocessingOpOrPunc::ColonColon) ||
           at(PreprocessingOpOrPunc::Tilde) ||
           at(PreprocessingOpOrPunc::Exclamation) ||
           at(PreprocessingOpOrPunc::Plus) ||
           at(PreprocessingOpOrPunc::Minus) ||
           at(PreprocessingOpOrPunc::Star) ||
           at(PreprocessingOpOrPunc::Ampersand) ||
           /* ((T())++; has a postfix operator, no operand after it) */
           ((at(PreprocessingOpOrPunc::PlusPlus) ||
             at(PreprocessingOpOrPunc::MinusMinus)) &&
            !at(PreprocessingOpOrPunc::Semicolon, 1) &&
            !at(PreprocessingOpOrPunc::RightParenthesis, 1) &&
            !at(PreprocessingOpOrPunc::RightBracket, 1) &&
            !at(PreprocessingOpOrPunc::RightBrace, 1) &&
            !at(PreprocessingOpOrPunc::Comma, 1));
}

/*
 * ( type-id ) at the current '(', where the grammar has it beside a
 * parenthesized expression: the cast notation ([expr.cast]), and the
 * operands of sizeof ([expr.sizeof]), typeid ([expr.typeid]) and new
 * ([expr.new]).
 *
 * [dcl.ambig.res]/2's "could possibly be a type-id in its syntactic
 * context" is a tentative parse: the tokens are a type-id when they parse
 * as one up to the ')', and, for a cast (its syntactic context is
 * ( type-id ) cast-expression), when a cast-expression can start after it.
 * Then (int())+1 is a cast and (int()) alone an expression.
 *
 * When the type-id does not parse because of a name the parser cannot
 * classify (declared in a class or a template: P5, P7), the tokens are
 * read once more with every such name taken for a type-name.  If they are
 * no type-id even then, they are an expression whatever the names are
 * (sizeof(f(x, 0)) with x a variable: no parameter-declaration starts with
 * x).  Otherwise what they are depends on the names, and the parse fails
 * as a later step's.
 */
bool Parser::parenthesized_type_id(bool cast, bool sized_operand)
{
    /* [ext:gnu_extension_keyword] __extension__ begins a unary-expression,
       never a type-id: ( __extension__ ... ) is a parenthesized expression
       (glibc's CPU_ISSET_S) */
    if (at(ExtensionKeyword::Extension, 1))
        return false;
    /* [ext:gnu_complex]: __real__ and __imag__ likewise */
    if (at(ExtensionKeyword::Real, 1) || at(ExtensionKeyword::Imag, 1))
        return false;
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    FailureState failed_with;
    bool compound_literal = false;
    bool as_types = unknown_names_are_types;
    {
        TentativeParse attempt(*this);
        unknown_names_are_types = false;
        add_token();
        type_id();
        if (!failed() && at(PreprocessingOpOrPunc::RightParenthesis)) {
            add_token();
            if (!cast || cast_expression_follows()) {
                attempt.commit();
                return true;
            }
            compound_literal = at(PreprocessingOpOrPunc::LeftBrace);
            /* [ext:gnu_compound_literals] (ext/gnu/compound-literal.cpp) */
            if (compound_literal &&
                tokens.files.behavior.has(Extension::GnuCompoundLiterals)) {
                attempt.commit();
                return true;
            }
        }
        failed_with = failure;
    }
    unknown_names_are_types = as_types;
    if (compound_literal) {
        /* ( type-id ) braced-init-list without the extension */
        beyond_this_step();
        return false;
    }
    if (failed_with.failed && failed_with.beyond_step) {
        bool possible = false;
        {
            TentativeParse attempt(*this);
            unknown_names_are_types = true;
            add_token();
            const TokenIndex inside = position;
            type_id();
            if (failed()) {
                /* not for a name: a later step's grammar in the type-id */
                possible = failure.beyond_step;
            } else if (at(PreprocessingOpOrPunc::RightParenthesis)) {
                position++;
                possible = !cast || cast_expression_follows();
                /* a qualified-id alone, sizeof(A::x): the same tokens as a
                   type-id and as an expression.  It is parsed as the
                   expression, and analysis, which knows what the name is,
                   takes a type's for the type-id (size_of) */
                if (sized_operand &&
                    tokens[position - 2].kind == TokenKind::Identifier &&
                    is_operator(tokens[position - 3],
                                PreprocessingOpOrPunc::ColonColon) &&
                    tokens[inside].kind != TokenKind::Keyword)
                    possible = false;
            }
        }
        unknown_names_are_types = as_types;
        if (possible)
            beyond_this_step();
    }
    return false;
}

} // namespace cplusplus

} // extern "C++"
