/*
 * statement.cpp: [stmt.pre] Statements: preamble.
 *
 *     statement:
 *         labeled-statement
 *         attribute-specifier-seq_opt expression-statement
 *         attribute-specifier-seq_opt compound-statement
 *         attribute-specifier-seq_opt selection-statement
 *         attribute-specifier-seq_opt iteration-statement
 *         attribute-specifier-seq_opt jump-statement
 *         declaration-statement
 *         attribute-specifier-seq_opt try-block
 *
 *     init-statement:
 *         expression-statement
 *         simple-declaration
 *
 *     condition:
 *         expression
 *         attribute-specifier-seq_opt decl-specifier-seq declarator brace-or-equal-initializer
 *
 * [stmt.pre]/1: "The optional attribute-specifier-seq appertains to the
 * respective statement": with one, the statement is a statement node of
 * the attributes and the alternative; without, the alternative passes
 * through.  try-block is try-block.cpp's.
 */
#include <bit>
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/*
 * [stmt.pre]/1: one statement of a function body.  A statement whose rules
 * are not written is unsupported, and the statements after it are still
 * analysed: the names an unsupported declaration declares are held
 * (hold_names), so that nothing after it rests on what it would have
 * declared.
 */
analysis_result semantic_analysis::statement(SyntaxElement s, uint32_t &built)
{
    /* [temp.res]/6: whether a statement's construct names a template
       argument is its own, not its enclosing statement's */
    scoped_value<bool> named(argument_named, false);
    built = 0;
    if (s.is_token())
        return not_supported_because(current_declaration, "stmt.pre",
                                     "a statement that is a single token");
    /* [stmt.dcl]/1: a block-declaration that declares no object: no code */
    auto declares_nothing = [&](SyntaxRef d) {
        /* (an alias of a variable length array type: its declaration
           statement evaluates the bound) */
        size_t first = block_variables.size();
        analysis_result r = declaration_by_kind(d);
        built = declaration_statements(first, d.first_token());
        if (r != analysis_result::well_formed)
            hold_names(d);
        return r;
    };
    auto view = s.statement();
    if (!view)
        /* a node the grammar does not place in a statement */
        return not_supported_because(
            s, syntax_kind_subclause(SyntaxRef(s.index()).kind()),
            "a node that is no statement");
    return view.visit(Overloaded{
        [&](GnuExtensionDeclaration x) {
            /* [ext:gnu_extension_keyword]: __extension__ changes no meaning */
            return statement(x[1], built);
        },
        [&](CompoundStatement c) { return compound_statement(c, 0, built); },
        [&](ExpressionStatement e) { return expression_statement(e, built); },
        [&](SelectionStatement c) { return selection_statement(c, built); },
        [&](IterationStatement c) { return iteration_statement(c, built); },
        [&](TryBlock c) { return try_block(c, built); },
        /* (jump-statement's sum also has these two kinds: the sum's case
           would take them, and report their own subclauses elsewhere) */
        [&](CoroutineReturnStatement c) {
            return not_supported_because(c, syntax_kind_subclause(c.kind()),
                                         "a coroutine return statement");
        },
        [&](GnuComputedGoto c) { return gnu_computed_goto(c, built); },
        [&](GnuAsmStatement c) { return gnu_asm_statement(c, built); },
        [&](JumpStatement c) { return jump_statement(c, built); },
        [&](LabeledStatement c) { return labeled_statement(c, built); },
        [&](SimpleDeclaration d) {
            /* [stmt.dcl]/1: "A declaration statement introduces one or more
               new names into a block" */
            size_t first = block_variables.size();
            analysis_result r = simple_declaration(d);
            /* (a variable whose initializer named a template argument,
               auto x = t: its uses are dependent) */
            if (argument_named)
                for (size_t i = first; i < block_variables.size(); i++)
                    entity_table[block_variables[i]].argument_bound =
                        argument_bound_type(
                            entity_table[block_variables[i]].type);
            built = declaration_statements(first, d.first_token());
            if (r != analysis_result::well_formed)
                hold_names(d);
            return r;
        },
        [&](StaticAssertDeclaration d) { return declares_nothing(d); },
        [&](AliasDeclaration d) { return declares_nothing(d); },
        [&](UsingDirective d) { return declares_nothing(d); },
        [&](NamespaceAliasDefinition d) { return declares_nothing(d); },
        [&](UsingDeclaration d) { return declares_nothing(d); },
        [&](UsingEnumDeclaration d) { return declares_nothing(d); },
        /* [dcl.enum]/3: an opaque-enum-declaration is a block-declaration */
        [&](OpaqueEnumDeclaration d) { return declares_nothing(d); },
        [&](Statement other) {
            if (other.is(syntax_kind::statement))
                return attributed_statement(other, built);
            return not_supported_because(other,
                                         syntax_kind_subclause(other.kind()),
                                         "a statement of this kind");
        }});
}

/* a statement that is a fallthrough statement: an attributed null
   statement with a fallthrough attribute ([dcl.attr.fallthrough]/1) */
bool semantic_analysis::fallthrough_statement(SyntaxElement s) const
{
    if (!s.is(syntax_kind::statement) || s.size() < 2)
        return false;
    SyntaxElement inner = s[s.size() - 1];
    if (!inner.is(syntax_kind::expression_statement) || inner.size() != 1)
        return false;
    for (token_index t = s.first_token(); t < inner.first_token(); t++) {
        if (tokens[t].kind == token_kind::operator_or_punctuator)
            continue;
        if (statement_attribute_at(t) == StatementAttribute::fallthrough)
            return true;
    }
    return false;
}

/* a labeled-statement whose label is a case label or default label */
bool semantic_analysis::case_or_default_label(SyntaxElement s) const
{
    if (!s.is(syntax_kind::labeled_statement) || !s.size())
        return false;
    /* (the label's attribute-specifier-seq, [[likely]] case 2:) */
    uint32_t at = 0;
    while (at < s.size() && !s[at].is_token() &&
           s[at].is(syntax_kind::attribute_specifier_seq,
                    syntax_kind::attribute_specifier))
        at++;
    if (at == s.size() || !s[at].is_token())
        return false;
    standard_keyword k = s[at].keyword();
    return k == standard_keyword::case_ || k == standard_keyword::default_;
}

/* code_align's argument at the tokens from `at`: ( integer ), a power of
   two from 1 to 4096 ("'code_align' attribute requires an integer
   argument which is a power of two between 1 and 4096") */
bool semantic_analysis::code_align_argument(token_index at) const
{
    if (!is_operator(tokens[at], preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
        !is_operator(tokens[at + 2],
                     preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return false;
    owned_buffer digits;
    tokens.spelling(at + 1, digits.get());
    uint64_t value = 0;
    for (size_t i = 0; i < digits.size(); i++) {
        auto ch = static_cast<unsigned char>(digits.data()[i]);
        if (ch < '0' || ch > '9')
            return false;
        value = value * 10 + (ch - '0');
        if (value > 4096)
            return false;
    }
    return digits.size() && std::has_single_bit(value);
}

/* the attribute-argument-clause of c that starts at token at, if any */
static SyntaxElement argument_clause_at(SyntaxElement c, token_index at)
{
    if (c.is_token())
        return {};
    if (c.is(syntax_kind::attribute_argument_clause) && c.first_token() == at)
        return c;
    for (auto child : c.elements()) {
        SyntaxElement found = argument_clause_at(child, at);
        if (found)
            return found;
    }
    return {};
}

/*
 * [ext:clang_later_edition_features] (C++23's dcl.attr.assume/1): the argument of assume at the
 * attribute-token t of c, "an expression ... contextually converted to
 * bool"; "The expression is not evaluated" (/2).  t is left at the
 * clause's last token.  The GNU spelling, __attribute__((assume(...))),
 * has no expression node: its tokens are skipped balanced.
 */
analysis_result semantic_analysis::assume_argument(Statement n, SyntaxElement c,
                                                   token_index &t,
                                                   uint32_t &condition)
{
    SyntaxElement clause = argument_clause_at(c, t + 1);
    if (!clause) {
        if (!is_operator(tokens[t + 1],
                         preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return not_supported_because(n, "dcl.attr.assume",
                                         "assume without an argument");
        unsigned depth = 0;
        for (token_index u = t + 1; u < c.end_token(); u++) {
            if (is_operator(tokens[u],
                            preprocessing_op_or_punc::LEFT_PARENTHESIS))
                depth++;
            if (is_operator(tokens[u],
                            preprocessing_op_or_punc::RIGHT_PARENTHESIS) &&
                !--depth) {
                t = u;
                return analysis_result::well_formed;
            }
        }
        return not_supported_because(n, "dcl.attr.assume",
                                     "an unclosed assume argument");
    }
    t = clause.end_token() - 1;
    if (clause.size() != 3)
        return not_supported_because(n, "dcl.attr.assume",
                                     "an assume argument that is not one "
                                     "expression");
    /* (clang odr-uses what the expression names: a lambda captures it) */
    expression_meaning m;
    analysis_result r = expression(clause[1], m);
    if (r == analysis_result::well_formed)
        r = contextual_bool(n, m);
    condition = m.node;
    return r;
}

/*
 * [stmt.pre]/1: "The optional attribute-specifier-seq appertains to the
 * respective statement."  [dcl.attr.likelihood]/1: "The attribute-token
 * likely and unlikely may be applied to labels or statements"; /2 they are
 * hints for the path of execution, which change nothing vcc generates.
 * [ext:gnu_attributes] clang's always_inline and noinline on a statement
 * choose how its calls are inlined, an optimization vcc does not take.
 * Other attributes of a statement have no rules here.
 */
analysis_result semantic_analysis::attributed_statement(Statement n,
                                                        uint32_t &built)
{
    /* the attribute-specifiers, then the statement */
    if (n.size() < 2)
        return not_supported_because(
            n, "stmt.pre", "an attributed statement with too few parts");
    SyntaxElement inner = n[n.size() - 1];
    bool musttail = false;
    uint32_t assumed = 0;
    bool declaration = inner.is(syntax_kind::simple_declaration);
    for (uint32_t i = 0; i + 1 < n.size(); i++) {
        SyntaxElement c = n[i];
        if (!c.is(syntax_kind::attribute_specifier,
                  syntax_kind::attribute_specifier_seq,
                  syntax_kind::gnu_attribute_specifier))
            return not_supported_because(
                n, "dcl.attr",
                "an unexpected part before an attributed statement");
        /* [dcl.attr.grammar]/6: the attributes that change nothing vcc
           generates, and those clang does not know (it ignores them), may
           stand before any statement [impl.clang] */
        if (c.is(syntax_kind::attribute_specifier,
                 syntax_kind::attribute_specifier_seq) &&
            attributes_without_effect(c))
            continue;
        if (declaration)
            return not_supported_because(
                n, "dcl.attr", "attributes of a declaration statement");
        for (token_index t = c.first_token(); t < c.end_token(); t++) {
            if (tokens[t].kind == token_kind::operator_or_punctuator)
                continue;
            StatementAttribute a = statement_attribute_at(t);
            /* [dcl.attr.fallthrough]/1: "The attribute-token fallthrough
               may be applied to a null statement; such a statement is a
               fallthrough statement.  ... A fallthrough statement may only
               appear within an enclosing switch statement.  The next
               statement that would be executed after a fallthrough
               statement shall be a labeled statement whose label is a case
               label or default label for the same switch statement": the
               label is not checked (clang's warning, GCC's), which
               changes no code.  [ext:gnu_attributes]
               __attribute__((fallthrough)) and clang's and GCC's
               [[clang::fallthrough]] and [[gnu::fallthrough]] are the same
               statement */
            owned_buffer spelling;
            tokens.spelling(t, spelling.get());
            /* (the attribute's own scope and the keyword spelling) */
            bool scope = ((spelling.size() == 5 &&
                           !memcmp(spelling.data(), "clang", 5)) ||
                          (spelling.size() == 3 &&
                           !memcmp(spelling.data(), "gnu", 3))) &&
                         is_operator(tokens[t + 1],
                                     preprocessing_op_or_punc::COLON_COLON);
            bool wrapper =
                scope || (spelling.size() == 13 &&
                          !memcmp(spelling.data(), "__attribute__", 13));
            /* clang's code_align(N) on a loop: "The code_align attribute
               ... specifies the alignment of the loop's first instruction,
               an integer power of two between 1 and 4096": a hint for the
               position of code, which vcc does not give (the tokens after
               it are its argument) */
            if (a == StatementAttribute::code_align) {
                if (!inner.is(syntax_kind::iteration_statement) ||
                    !code_align_argument(t + 1))
                    return not_supported_because(n, "dcl.attr",
                                                 "a code_align attribute not "
                                                 "on a loop with an argument");
                /* (past the argument's three tokens) */
                t += 3;
            } else if (a == StatementAttribute::musttail) {
                if (!inner.is(syntax_kind::jump_statement) ||
                    !inner[0].is_token() ||
                    inner[0].keyword() != standard_keyword::return_)
                    return ill_formed(n,
                                      "'musttail' attribute only applies to "
                                      "return statements",
                                      "stmt.return");
                musttail = true;
            } else if (a == StatementAttribute::assume && !wrapper) {
                /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/1): "The
                   expression is contextually converted to bool ... is not
                   evaluated"; /2: "the attribute may be ignored" for code
                   generation: only the argument is analysed, as an
                   odr-used operand */
                if (assumed)
                    return not_supported_because(
                        n, "dcl.attr.assume",
                        "more than one assume on a statement");
                analysis_result r = assume_argument(n, c, t, assumed);
                if (r != analysis_result::well_formed)
                    return r;
            } else if (a == StatementAttribute::fallthrough) {
                if (!inner.is(syntax_kind::expression_statement) ||
                    inner.size() != 1 || function_state.switches.empty())
                    return not_supported_because(
                        n, "dcl.attr.fallthrough",
                        "a fallthrough attribute not on an empty statement in "
                        "a switch");
            } else if (a != StatementAttribute::likely &&
                       a != StatementAttribute::unlikely &&
                       a != StatementAttribute::inlining && !wrapper) {
                return not_supported_because(
                    n, "dcl.attr", "an attribute that changes the program");
            }
        }
    }
    analysis_result r = statement(inner, built);
    if (assumed) {
        /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/1): "The attribute-token assume may be applied
           to a null statement" */
        if (!built ||
            semantics[built].kind != semantic_node::Kind::null_statement)
            return not_supported_because(n, "dcl.attr.assume",
                                         "an assume attribute on a statement "
                                         "that is not a null statement");
        built = statement_node(semantic_node::Kind::assume_statement,
                               n.first_token(), assumed);
    }
    if (musttail && r == analysis_result::well_formed)
        return musttail_return(n, built);
    return r;
}

/* clang's hasSimilarType as it matters here: qualifiers aside at every
   level of pointer */
bool semantic_analysis::musttail_similar(qualified_type a,
                                         qualified_type b) const
{
    if (a.unqualified() == b.unqualified())
        return true;
    const struct type &x = type_table[a.unqualified()];
    const struct type &y = type_table[b.unqualified()];
    return x.kind == type::Kind::pointer && y.kind == type::Kind::pointer &&
           musttail_similar(x.operand, y.operand);
}

/* [ext:clang_musttail] clang's musttail: "the return value is the result
   of a function call" whose function type is the caller's, with nothing to
   destroy after it.  What needs the lowered code (temporaries) is refused
   there */
analysis_result semantic_analysis::musttail_return(Statement n, uint32_t built)
{
    if (!built ||
        semantics[built].kind != semantic_node::Kind::return_statement)
        return not_supported_because(n, "stmt.return",
                                     "a musttail return of this shape");
    semantics[built].op = 1;
    uint32_t value = semantics[built].a;
    while (value &&
           (semantics[value].kind == semantic_node::Kind::conversion ||
            semantics[value].kind == semantic_node::Kind::bind_reference))
        value = semantics[value].a;
    qualified_type caller = entity_table[function_state.function].type;
    if (depends_on_template_parameter(caller))
        return analysis_result::well_formed;
    if (!value || semantics[value].kind != semantic_node::Kind::call)
        return ill_formed(n,
                          "'musttail' attribute requires that the return value "
                          "is the result of a function call",
                          "stmt.return");
    const semantic_node &call = semantics[value];
    qualified_type callee = semantics[call.a].type;
    if (type_table[callee.unqualified()].kind == type::Kind::pointer)
        callee = type_table[callee.unqualified()].operand;
    const struct type &x = type_table[caller.unqualified()];
    const struct type &y = type_table[callee.unqualified()];
    if (x.kind != type::Kind::function || y.kind != type::Kind::function ||
        depends_on_template_parameter(callee))
        return not_supported_because(n, "stmt.return",
                                     "a musttail call of this callee");
    if (x.variadic || y.variadic)
        return ill_formed(n,
                          "'musttail' attribute may not be used with variadic "
                          "functions",
                          "stmt.return");
    bool member = entity_table[function_state.function].nonstatic_member;
    bool member_call = call.b || semantics[call.a].kind ==
                                     semantic_node::Kind::member_pointer_access;
    if (member && !member_call)
        return ill_formed(n,
                          "non-static member function cannot perform a tail "
                          "call to non-member or static member function",
                          "stmt.return");
    if (!member && member_call)
        return ill_formed(n,
                          "non-member or static member function cannot perform "
                          "a tail call to non-static member function",
                          "stmt.return");
    uint32_t named = call.a;
    while (semantics[named].kind == semantic_node::Kind::conversion)
        named = semantics[named].a;
    if (member && semantics[named].kind == semantic_node::Kind::entity &&
        entity_table[semantics[named].entity_a()].enclosing !=
            entity_table[function_state.function].enclosing)
        return ill_formed(n,
                          "member function cannot perform a tail call to a "
                          "member of a different class",
                          "stmt.return");
    /* clang refuses a [[noreturn]] callee, not a GNU noreturn one; the
       entity keeps one flag for both */
    if (semantics[named].kind == semantic_node::Kind::entity &&
        entity_table[semantics[named].entity_a()].gnu_flags.has(
            GnuFlag::noreturn))
        return not_supported_because(n, "dcl.attr",
                                     "a musttail call of a noreturn function");
    if (!musttail_similar(x.operand, y.operand))
        return ill_formed(n,
                          "cannot perform a tail call because the signature is "
                          "incompatible with the calling function: target "
                          "function has different return type",
                          "stmt.return");
    if (x.parameter_count != y.parameter_count)
        return ill_formed(n,
                          "cannot perform a tail call because the signature is "
                          "incompatible with the calling function: target "
                          "function has different number of parameters",
                          "stmt.return");
    checked_span<const qualified_type> mine =
        type_table.parameters(caller.unqualified());
    checked_span<const qualified_type> theirs =
        type_table.parameters(callee.unqualified());
    auto destroyed_class = [&](qualified_type t) {
        const struct type &k = type_table[t.unqualified()];
        return k.kind == type::Kind::class_type && destroys(k.entity);
    };
    for (uint32_t i = 0; i < x.parameter_count; i++) {
        if (!musttail_similar(mine[i], theirs[i]))
            return ill_formed(n,
                              "cannot perform a tail call because the "
                              "signature is incompatible with the calling "
                              "function: target function has a parameter type "
                              "mismatch",
                              "stmt.return");
        if (destroyed_class(mine[i]))
            return ill_formed(n,
                              "tail call requires that the return value, all "
                              "parameters, and any temporaries created by the "
                              "expression are trivially destructible",
                              "stmt.return");
    }
    if (destroyed_class(x.operand))
        return ill_formed(n,
                          "tail call requires that the return value, all "
                          "parameters, and any temporaries created by the "
                          "expression are trivially destructible",
                          "stmt.return");
    jump_point here;
    here.scope = current_scope;
    here.at = n.first_token();
    for (const jump_point &v : function_state.destroyed)
        if (in_scope(v, here))
            return ill_formed(n,
                              "cannot perform a tail call from this return "
                              "statement: jump exits scope of variable with "
                              "non-trivial destructor",
                              "stmt.return");
    if (try_entities)
        return ill_formed(n,
                          "cannot perform a tail call from this return "
                          "statement: jump exits try block",
                          "stmt.return");
    return analysis_result::well_formed;
}

/*
 * [stmt.pre]/2: "A substatement of a statement is one of the following:
 * ... for a selection-statement, any of its statements ...; for an
 * iteration-statement, its statement".  [stmt.select]/2: "If the
 * substatement in a selection-statement is a single statement and not a
 * compound-statement, it is as if it was rewritten to be a
 * compound-statement containing the original substatement" (so for an
 * iteration-statement, [stmt.iter]/2).  conflicts: the scope of the
 * statement's condition, whose names the substatement's outermost block
 * shall not redeclare ([basic.scope.block]/3).
 */
analysis_result semantic_analysis::substatement(SyntaxElement s,
                                                entity_index conflicts,
                                                uint32_t &built)
{
    if (s.is(syntax_kind::compound_statement))
        return compound_statement(s, conflicts, built);
    if (!s.is(syntax_kind::simple_declaration))
        return statement(s, built);
    uint32_t declaration = 0;
    analysis_result r = analysis_result::well_formed;
    {
        scoped_value in_block(current_scope);
        scoped_value claimable(declarations_claimable);
        open_scope(conflicts, false);
        /* a claim just after it would be outside the implied block */
        declarations_claimable = false;
        r = statement(s, declaration);
    }
    /* the compound-statement it is as if it were rewritten to */
    built = statement_node(semantic_node::Kind::block, first_token(s));
    semantics.set_list(built, {&declaration, 1});
    return r;
}

/*
 * The node of a declaration statement whose variables are
 * block_variables[first ..]: one declaration_statement per variable (a: the
 * variable, b: its initializer's node), several in a declarations node, a
 * null statement when it declares no variable (a typedef).
 */
uint32_t semantic_analysis::declaration_statements(size_t first, token_index at)
{
    owned_array<uint32_t> each;
    for (size_t i = first; i < block_variables.size(); i++)
        each.append(
            statement_node(semantic_node::Kind::declaration_statement, at,
                           block_variables[i].index(),
                           entity_table[block_variables[i]].definition));
    block_variables.resize(first);
    if (each.empty())
        return statement_node(semantic_node::Kind::null_statement, at);
    if (each.size() == 1)
        return each[0];
    uint32_t built = statement_node(semantic_node::Kind::declarations, at);
    semantics.set_list(built, {&each[0], each.size()});
    return built;
}

/* the node of a syntax child, or the declaration's for a token (where a
   diagnostic about it is issued) */
SyntaxRef semantic_analysis::node_of(SyntaxElement c) const
{
    if (c.is_token())
        return current_declaration;
    return c;
}

/*
 * [stmt.pre]/1:
 *
 *     condition:
 *         expression
 *         attribute-specifier-seq_opt decl-specifier-seq declarator brace-or-equal-initializer
 *
 * [stmt.pre]/6: "The value of a condition that is an initialized
 * declaration in a statement other than a switch statement is the value of
 * the declared variable contextually converted to bool.  If that conversion
 * is ill-formed, the program is ill-formed.  The value of a condition that
 * is an initialized declaration in a switch statement is the value of the
 * declared variable if it has integral or enumeration type ...  The value
 * of a condition that is an expression is the value of the expression,
 * contextually converted to bool for statements other than switch".
 */
analysis_result semantic_analysis::condition(SyntaxElement c, bool for_switch,
                                             expression_meaning &m)
{
    SyntaxRef at = node_of(c);
    analysis_result r = analysis_result::well_formed;
    uint32_t declaration = 0;
    if (c.is(syntax_kind::condition)) {
        /* attribute-specifier-seq_opt: one that changes nothing generated
           ([[maybe_unused]]) */
        uint32_t lead = 0;
        while (lead < at.size() &&
               at[lead].is(syntax_kind::attribute_specifier_seq,
                           syntax_kind::attribute_specifier) &&
               attributes_without_effect(at[lead]))
            lead++;
        if (at.size() != lead + 3 ||
            !at[lead].is(syntax_kind::decl_specifier_seq))
            return not_supported_because(
                at, "dcl.attr",
                "a condition declaration with attributes or no specifiers");
        specified s;
        placeholder_allowed = true;
        scoped_value<qualified_type> deduced(declaration_deduced,
                                             qualified_type());
        scoped_value<bool> group(placeholder_group, false);
        r = decl_specifier_seq(at[lead], s, false);
        if (r == analysis_result::well_formed &&
            (s.typedef_ || s.static_ || s.extern_ || s.inline_))
            /* [stmt.pre]/8: "In the decl-specifier-seq of a condition, each
               decl-specifier shall be either a type-specifier or
               constexpr." */
            r = ill_formed(at,
                           "in the decl-specifier-seq of a condition, each "
                           "decl-specifier shall be either a type-specifier "
                           "or constexpr",
                           "stmt.pre");
        size_t first = block_variables.size();
        if (r == analysis_result::well_formed) {
            scoped_value unclaimable(declarations_claimable, false);
            in_condition = true;
            r = declare_with_initializer(at, at[lead + 1], at[lead + 2], true,
                                         s, false);
            in_condition = false;
        }
        if (r != analysis_result::well_formed) {
            block_variables.resize(first);
            hold_names(at);
            return r;
        }
        /* [stmt.pre]/4: the condition's variable.  Not last_declared: the
           initializer may have instantiated a class (a deduced one,
           ArrayRef(a, n)) whose members were declared after it */
        entity_index variable = last_declared;
        if (block_variables.size() > first)
            variable = block_variables[first];
        declaration = declaration_statements(first, first_token(c));
        const entity &e = entity_table[variable];
        m = expression_meaning();
        m.category = value_category::lvalue;
        m.type = e.type;
        m.entity = variable;
        m.evaluation = constness::unknown;
        const struct type record = type_table[e.type.unqualified()];
        if (record.kind == type::Kind::lvalue_reference ||
            record.kind == type::Kind::rvalue_reference) {
            m.type = record.operand;
            m.entity = 0;
        }
        m.node = expression_node(semantic_node::Kind::entity, m,
                                 first_token(at[lead + 1]), variable.index());
    } else {
        VTRY_SET(r, expression(c, m));
    }
    if (!for_switch)
        r = contextual_bool(at, m);
    else
        r = switch_condition(at, m);
    if (r == analysis_result::well_formed && declaration)
        m.node = expression_node(semantic_node::Kind::condition_declaration, m,
                                 first_token(c), declaration, m.node);
    return r;
}

/*
 * [stmt.switch]/2, [conv]/5: a condition of class type is
 * contextually implicitly converted: its non-explicit conversion functions
 * to integral or enumeration types (or references to them) shall all yield
 * one type, and the conversion function overload resolution chooses for it
 * is called
 */
analysis_result
semantic_analysis::switch_class_condition(SyntaxRef at, expression_meaning &m,
                                          bool ambiguity_is_error)
{
    entity_index cls = type_table[m.type.unqualified()].entity;
    require_complete(cls);
    owned_array<entity_index> functions, templates;
    bool followed = visible_conversion_functions(cls, functions, templates);
    type_index to = 0;
    unsigned types = 0;
    for (entity_index f : functions) {
        if (entity_table[f].explicit_)
            continue;
        qualified_type result = conversion_function_result(f).type;
        const struct type &r = type_table[result.unqualified()];
        if (r.kind == type::Kind::lvalue_reference ||
            r.kind == type::Kind::rvalue_reference)
            result = r.operand;
        if (!is_integral(result) &&
            type_table[result.unqualified()].kind != type::Kind::enumeration)
            continue;
        if (!types || result.unqualified() != to)
            types++;
        to = result.unqualified();
        /* [ext:gnu_attributes] diagnose_if on a conversion function: its
           condition (on the object converted) is not checked here */
        if (entity_table[f].gnu_flags.has(GnuFlag::diagnose_if))
            followed = false;
    }
    /* before C++14 a single such function (N3323) */
    if (tokens.files.behavior.edition < standard_edition::cplusplus_14 &&
        functions.size() != 1)
        followed = false;
    /* [over.match.conv]: with conversion functions to several integral or
       enumeration types, none better, the conversion is ambiguous */
    if (followed && types > 1 && !ambiguity_is_error)
        followed = false; /* a converted constant expression of std::size_t
                             may choose by that type: not decided here */
    if (followed && types > 1)
        return ill_formed(at,
                          "the contextual implicit conversion of an operand "
                          "of class type to an integral or enumeration type "
                          "is ambiguous",
                          "over.match.conv");
    bool converted = false;
    if (followed && types == 1) {
        VTRY(r, conversion_function_call(
                    at, m, qualified_type::make(to, cv_none), false)
                    .into(converted));
    }
    if (!converted)
        return not_supported_because(
            at, "stmt.switch",
            "a class operand of a contextual integral conversion without one "
            "integral or enumeration conversion function that analysis "
            "follows");
    return analysis_result::well_formed;
}

/* [stmt.switch]/2: the value of a switch's condition, m */
analysis_result semantic_analysis::switch_condition(SyntaxRef at,
                                                    expression_meaning &m)
{
    if (type_table[m.type.unqualified()].kind == type::Kind::class_type) {
        VTRY(c, switch_class_condition(at, m));
    }
    VTRY(r, operand_value(at, m));
    switched_enumeration = qualified_type();
    if (enumeration_of(m.type) && scoped_enumeration(m.type))
        switched_enumeration =
            qualified_type::make(m.type.unqualified(), cv_none);
    /* [stmt.switch]/2: "The condition shall be of integral type,
       enumeration type, or class type. ... If the (possibly converted) type
       is subject to integral promotions, the condition is converted to the
       promoted type." */
    if (!promote_enumeration(m))
        enumeration_as_underlying(m);
    if (!is_integral(m.type)) {
        if (fundamental_of(m.type) == fundamental_type::none &&
            !is_pointer(m.type))
            return not_supported_because(
                at, "stmt.switch",
                "a switch condition of class or other non-integral type");
        return ill_formed(at,
                          "the condition shall be of integral type, "
                          "enumeration type, or class type",
                          "stmt.switch");
    }
    promote(m);
    return analysis_result::well_formed;
}

} // namespace cplusplus
