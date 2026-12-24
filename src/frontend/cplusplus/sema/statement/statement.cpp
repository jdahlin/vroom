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
AnalysisResult SemanticAnalysis::statement(SyntaxElement s,
                                           SemanticIndex &built)
{
    /* [temp.res]/6: whether a statement's construct names a template
       argument is its own, not its enclosing statement's */
    ScopedValue<bool> named(argument_named, false);
    built = {};
    if (s.is_token())
        return not_supported_because(current_declaration, "stmt.pre",
                                     "a statement that is a single token");
    /* [stmt.dcl]/1: a block-declaration that declares no object: no code */
    auto declares_nothing = [&](SyntaxRef d) {
        /* (an alias of a variable length array type: its declaration
           statement evaluates the bound) */
        size_t first = block_variables.size();
        AnalysisResult r = declaration_by_kind(d);
        built = declaration_statements(first, d.first_token());
        if (r != AnalysisResult::WellFormed)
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
            return statement(first_element(x.elements(1)), built);
        },
        [&](CompoundStatement c) { return compound_statement(c, {}, built); },
        [&](ExpressionStatement e) { return expression_statement(e, built); },
        [&](SelectionStatement c) { return selection_statement(c, built); },
        [&](IterationStatement c) { return iteration_statement(c, built); },
        [&](TryBlock c) { return try_block(c, built); },
        /* (jump-statement's sum also has these two kinds: the sum's case
           would take them, and report their own subclauses elsewhere) */
        [&](CoroutineReturnStatement c) { return coroutine_return(c, built); },
        [&](GnuComputedGoto c) { return gnu_computed_goto(c, built); },
        [&](GnuAsmStatement c) { return gnu_asm_statement(c, built); },
        [&](GnuLocalLabelDeclaration c) {
            return gnu_local_label_declaration(c, built);
        },
        [&](MicrosoftSehTryStatement c) {
            return microsoft_seh_try_statement(c);
        },
        [&](MicrosoftSehLeaveStatement c) {
            return microsoft_seh_leave_statement(c);
        },
        [&](JumpStatement c) { return jump_statement(c, built); },
        [&](LabeledStatement c) { return labeled_statement(c, built); },
        [&](SimpleDeclaration d) {
            /* [stmt.dcl]/1: "A declaration statement introduces one or more
               new names into a block" */
            size_t first = block_variables.size();
            AnalysisResult r = simple_declaration(d);
            /* (a variable whose initializer named a template argument,
               auto x = t: its uses are dependent) */
            if (argument_named)
                for (size_t i = first; i < block_variables.size(); i++)
                    entity_table[block_variables[i]].argument_bound =
                        argument_bound_type(
                            entity_table[block_variables[i]].type);
            built = declaration_statements(first, d.first_token());
            if (r != AnalysisResult::WellFormed)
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
            if (other.is(SyntaxKind::Statement))
                return attributed_statement(other, built);
            return not_supported_because(other,
                                         syntax_kind_subclause(other.kind()),
                                         "a statement of this kind");
        }});
}

/* a statement that is a fallthrough statement: an attributed null
   statement with a fallthrough attribute ([dcl.attr.fallthrough]/1) */
bool SemanticAnalysis::fallthrough_statement(SyntaxElement s) const
{
    if (!s.is(SyntaxKind::Statement) || s.size() < 2)
        return false;
    SyntaxElement inner = last_element(s.elements());
    if (!inner.is(SyntaxKind::ExpressionStatement) || inner.size() != 1)
        return false;
    for (TokenIndex t = s.first_token(); t < inner.first_token(); t++) {
        if (tokens[t].kind == TokenKind::OperatorOrPunctuator)
            continue;
        if (statement_attribute_at(t) == StatementAttribute::Fallthrough)
            return true;
    }
    return false;
}

/* a labeled-statement whose label is a case label or default label */
bool SemanticAnalysis::case_or_default_label(SyntaxElement s) const
{
    if (!s.is(SyntaxKind::LabeledStatement) || !s.size())
        return false;
    /* (the label's attribute-specifier-seq, [[likely]] case 2:) */
    uint32_t at = 0;
    SyntaxElement label;
    for (SyntaxElement part : s.elements()) {
        if (part.is_token() || !part.is(SyntaxKind::AttributeSpecifierSeq,
                                        SyntaxKind::AttributeSpecifier)) {
            label = part;
            break;
        }
        at++;
    }
    if (at == s.size() || !label.is_token())
        return false;
    StandardKeyword k = label.keyword();
    return k == StandardKeyword::Case || k == StandardKeyword::Default;
}

/* code_align's argument at the tokens from `at`: ( integer ), a power of
   two from 1 to 4096 ("'code_align' attribute requires an integer
   argument which is a power of two between 1 and 4096") */
bool SemanticAnalysis::code_align_argument(TokenIndex at) const
{
    if (!is_operator(tokens[at], PreprocessingOpOrPunc::LeftParenthesis) ||
        !is_operator(tokens[at + 2], PreprocessingOpOrPunc::RightParenthesis))
        return false;
    OwnedBuffer digits;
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
static SyntaxElement argument_clause_at(SyntaxElement c, TokenIndex at)
{
    if (c.is_token())
        return {};
    if (c.is(SyntaxKind::AttributeArgumentClause) && c.first_token() == at)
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
AnalysisResult SemanticAnalysis::assume_argument(Statement n, SyntaxElement c,
                                                 TokenIndex &t,
                                                 SemanticIndex &condition)
{
    SyntaxElement clause = argument_clause_at(c, t + 1);
    if (!clause) {
        if (!is_operator(tokens[t + 1], PreprocessingOpOrPunc::LeftParenthesis))
            return not_supported_because(n, "dcl.attr.assume",
                                         "assume without an argument");
        unsigned depth = 0;
        for (TokenIndex u = t + 1; u < c.end_token(); u++) {
            if (is_operator(tokens[u], PreprocessingOpOrPunc::LeftParenthesis))
                depth++;
            if (is_operator(tokens[u],
                            PreprocessingOpOrPunc::RightParenthesis) &&
                !--depth) {
                t = u;
                return AnalysisResult::WellFormed;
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
    ExpressionMeaning m;
    AnalysisResult r = expression(first_element(clause.elements(1)), m);
    if (r == AnalysisResult::WellFormed)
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
AnalysisResult SemanticAnalysis::attributed_statement(Statement n,
                                                      SemanticIndex &built)
{
    /* the attribute-specifiers, then the statement */
    if (n.size() < 2)
        return not_supported_because(
            n, "stmt.pre", "an attributed statement with too few parts");
    SyntaxElement inner = last_element(n.elements());
    bool musttail = false;
    SemanticIndex assumed = {};
    bool declaration = inner.is(SyntaxKind::SimpleDeclaration);
    uint32_t before = n.size() - 1;
    for (SyntaxElement c : n.elements()) {
        if (!before)
            break;
        before--;
        if (!c.is(SyntaxKind::AttributeSpecifier,
                  SyntaxKind::AttributeSpecifierSeq,
                  SyntaxKind::GnuAttributeSpecifier))
            return not_supported_because(
                n, "dcl.attr",
                "an unexpected part before an attributed statement");
        /* [dcl.attr.grammar]/6: the attributes that change nothing vcc
           generates, and those clang does not know (it ignores them), may
           stand before any statement [impl.clang] */
        if (c.is(SyntaxKind::AttributeSpecifier,
                 SyntaxKind::AttributeSpecifierSeq) &&
            attributes_without_effect(c))
            continue;
        if (declaration)
            return not_supported_because(
                n, "dcl.attr", "attributes of a declaration statement");
        for (TokenIndex t = c.first_token(); t < c.end_token(); t++) {
            if (tokens[t].kind == TokenKind::OperatorOrPunctuator)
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
            OwnedBuffer spelling;
            tokens.spelling(t, spelling.get());
            /* (the attribute's own scope and the keyword spelling) */
            bool scope =
                ((spelling.size() == 5 &&
                  !memcmp(spelling.data(), "clang", 5)) ||
                 (spelling.size() == 3 && !memcmp(spelling.data(), "gnu", 3)) ||
                 (spelling.size() == 4 &&
                  !memcmp(spelling.data(), "msvc", 4))) &&
                is_operator(tokens[t + 1], PreprocessingOpOrPunc::ColonColon);
            bool wrapper =
                scope || (spelling.size() == 13 &&
                          !memcmp(spelling.data(), "__attribute__", 13));
            /* clang's code_align(N) on a loop: "The code_align attribute
               ... specifies the alignment of the loop's first instruction,
               an integer power of two between 1 and 4096": a hint for the
               position of code, which vcc does not give (the tokens after
               it are its argument) */
            if (a == StatementAttribute::CodeAlign) {
                if (!inner.is(SyntaxKind::IterationStatement) ||
                    !code_align_argument(t + 1))
                    return not_supported_because(n, "dcl.attr",
                                                 "a code_align attribute not "
                                                 "on a loop with an argument");
                /* (past the argument's three tokens) */
                t += 3;
            } else if (a == StatementAttribute::Musttail) {
                if (!inner.is(SyntaxKind::JumpStatement) ||
                    !first_element(inner.elements()).is_token() ||
                    first_element(inner.elements()).keyword() !=
                        StandardKeyword::Return)
                    return ill_formed(n,
                                      "'musttail' attribute only applies to "
                                      "return statements",
                                      "stmt.return");
                musttail = true;
            } else if (a == StatementAttribute::Assume && !wrapper) {
                /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/1): "The
                   expression is contextually converted to bool ... is not
                   evaluated"; /2: "the attribute may be ignored" for code
                   generation: only the argument is analysed, as an
                   odr-used operand */
                if (assumed)
                    return not_supported_because(
                        n, "dcl.attr.assume",
                        "more than one assume on a statement");
                AnalysisResult r = assume_argument(n, c, t, assumed);
                if (r != AnalysisResult::WellFormed)
                    return r;
            } else if (a == StatementAttribute::Fallthrough) {
                if (!inner.is(SyntaxKind::ExpressionStatement) ||
                    inner.size() != 1 || function_state.switches.empty())
                    return not_supported_because(
                        n, "dcl.attr.fallthrough",
                        "a fallthrough attribute not on an empty statement in "
                        "a switch");
            } else if (a != StatementAttribute::Likely &&
                       a != StatementAttribute::Unlikely &&
                       a != StatementAttribute::Inlining && !wrapper) {
                return not_supported_because(
                    n, "dcl.attr", "an attribute that changes the program");
            }
        }
    }
    AnalysisResult r = statement(inner, built);
    if (assumed) {
        /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume/1): "The attribute-token assume may be applied
           to a null statement" */
        if (!built ||
            semantics[built].kind != SemanticNode::Kind::NullStatement)
            return not_supported_because(n, "dcl.attr.assume",
                                         "an assume attribute on a statement "
                                         "that is not a null statement");
        built = statement_node(SemanticNode::Kind::AssumeStatement,
                               n.first_token(), assumed);
    }
    if (musttail && r == AnalysisResult::WellFormed)
        return musttail_return(n, built);
    return r;
}

/* clang's hasSimilarType as it matters here: qualifiers aside at every
   level of pointer */
bool SemanticAnalysis::musttail_similar(QualifiedType a, QualifiedType b) const
{
    if (a.unqualified() == b.unqualified())
        return true;
    const struct Type &x = type_table[a.unqualified()];
    const struct Type &y = type_table[b.unqualified()];
    return x.kind == Type::Kind::Pointer && y.kind == Type::Kind::Pointer &&
           musttail_similar(x.operand, y.operand);
}

/* [ext:clang_musttail] clang's musttail: "the return value is the result
   of a function call" whose function type is the caller's, with nothing to
   destroy after it.  What needs the lowered code (temporaries) is refused
   there */
AnalysisResult SemanticAnalysis::musttail_return(Statement n,
                                                 SemanticIndex &built)
{
    if (!built || semantics[built].kind != SemanticNode::Kind::ReturnStatement)
        return not_supported_because(n, "stmt.return",
                                     "a musttail return of this shape");
    built =
        semantics.with(built, [&](SemanticNode &changed) { changed.op = 1; });
    SemanticIndex value =
        semantics[built].as<SemanticNode::Kind::ReturnStatement>().operand();
    while (value &&
           (semantics[value].kind == SemanticNode::Kind::Conversion ||
            semantics[value].kind == SemanticNode::Kind::BindReference))
        value = semantics[value].children()[0];
    QualifiedType caller = entity_table[function_state.function].type;
    if (depends_on_template_parameter(caller))
        return AnalysisResult::WellFormed;
    if (!value || semantics[value].kind != SemanticNode::Kind::Call)
        return ill_formed(n,
                          "'musttail' attribute requires that the return value "
                          "is the result of a function call",
                          "stmt.return");
    const SemanticNode &call = semantics[value];
    QualifiedType callee =
        semantics[call.as<SemanticNode::Kind::Call>().callee()].type;
    if (type_table[callee.unqualified()].kind == Type::Kind::Pointer)
        callee = type_table[callee.unqualified()].operand;
    const struct Type &x = type_table[caller.unqualified()];
    const struct Type &y = type_table[callee.unqualified()];
    if (x.kind != Type::Kind::Function || y.kind != Type::Kind::Function ||
        depends_on_template_parameter(callee))
        return not_supported_because(n, "stmt.return",
                                     "a musttail call of this callee");
    if (x.variadic || y.variadic)
        return ill_formed(n,
                          "'musttail' attribute may not be used with variadic "
                          "functions",
                          "stmt.return");
    bool member = entity_table[function_state.function].nonstatic_member;
    bool member_call =
        call.as<SemanticNode::Kind::Call>().object() ||
        semantics[call.as<SemanticNode::Kind::Call>().callee()].kind ==
            SemanticNode::Kind::MemberPointerAccess;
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
    SemanticIndex named = call.as<SemanticNode::Kind::Call>().callee();
    while (semantics[named].kind == SemanticNode::Kind::Conversion)
        named = semantics[named].as<SemanticNode::Kind::Conversion>().operand();
    if (member && semantics[named].kind == SemanticNode::Kind::Entity &&
        semantics[named].declared_a().entity().enclosing !=
            entity_table[function_state.function].enclosing)
        return ill_formed(n,
                          "member function cannot perform a tail call to a "
                          "member of a different class",
                          "stmt.return");
    /* clang refuses a [[noreturn]] callee, not a GNU noreturn one; the
       entity keeps one flag for both */
    if (semantics[named].kind == SemanticNode::Kind::Entity &&
        semantics[named].declared_a().entity().gnu_flags.has(GnuFlag::Noreturn))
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
    CheckedSpan<const QualifiedType> mine =
        type_table.parameters(caller.unqualified());
    CheckedSpan<const QualifiedType> theirs =
        type_table.parameters(callee.unqualified());
    auto destroyed_class = [&](QualifiedType t) {
        const struct Type &k = type_table[t.unqualified()];
        return k.kind == Type::Kind::ClassType && destroys(class_of(t));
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
    JumpPoint here;
    here.scope = current_scope;
    here.at = n.first_token();
    for (const JumpPoint &v : function_state.destroyed)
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
    return AnalysisResult::WellFormed;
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
AnalysisResult
SemanticAnalysis::substatement(SyntaxElement s,
                               Optional<sema::Declared> conflicts_declared,
                               SemanticIndex &built)
{
    Optional<sema::Declared> conflicts = conflicts_declared;
    if (s.is(SyntaxKind::CompoundStatement))
        return compound_statement(s, conflicts, built);
    if (!s.is(SyntaxKind::SimpleDeclaration))
        return statement(s, built);
    SemanticIndex declaration = {};
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue in_block(current_scope);
        ScopedValue claimable(declarations_claimable);
        open_scope(conflicts, false);
        /* a claim just after it would be outside the implied block */
        declarations_claimable = false;
        r = statement(s, declaration);
    }
    /* the compound-statement it is as if it were rewritten to */
    built = statement_node(SemanticNode::Kind::Block, first_token(s));
    semantics.set_list(built, {&declaration, 1});
    return r;
}

/*
 * The node of a declaration statement whose variables are
 * block_variables[first ..]: one declaration_statement per variable (a: the
 * variable, b: its initializer's node), several in a declarations node, a
 * null statement when it declares no variable (a typedef).
 */
SemanticIndex SemanticAnalysis::declaration_statements(size_t first,
                                                       TokenIndex at)
{
    OwnedArray<SemanticIndex> each;
    for (size_t i = first; i < block_variables.size(); i++)
        each.append(
            statement_node(SemanticNode::Kind::DeclarationStatement, at,
                           block_variables[i].index(),
                           entity_table[block_variables[i]].definition));
    block_variables.resize(first);
    if (each.empty())
        return statement_node(SemanticNode::Kind::NullStatement, at);
    if (each.size() == 1)
        return each[0];
    SemanticIndex built = statement_node(SemanticNode::Kind::Declarations, at);
    semantics.set_list(built, {&each[0], each.size()});
    return built;
}

/* the node of a syntax child, or the declaration's for a token (where a
   diagnostic about it is issued) */
SyntaxRef SemanticAnalysis::node_of(SyntaxElement c) const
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
AnalysisResult SemanticAnalysis::condition(SyntaxElement c, bool for_switch,
                                           ExpressionMeaning &m)
{
    SyntaxRef at = node_of(c);
    AnalysisResult r = AnalysisResult::WellFormed;
    SemanticIndex declaration = {};
    if (c.is(SyntaxKind::Condition)) {
        /* attribute-specifier-seq_opt: one that changes nothing generated
           ([[maybe_unused]]) */
        uint32_t lead = 0;
        for (SyntaxElement part : at.elements()) {
            if (!part.is(SyntaxKind::AttributeSpecifierSeq,
                         SyntaxKind::AttributeSpecifier) ||
                !attributes_without_effect(part))
                break;
            lead++;
        }
        DeclarationTail declared(at, lead);
        if (at.size() != lead + 3 ||
            !declared.first.is(SyntaxKind::DeclSpecifierSeq))
            return not_supported_because(
                at, "dcl.attr",
                "a condition declaration with attributes or no specifiers");
        Specified s;
        placeholder_allowed = true;
        ScopedValue<QualifiedType> deduced(declaration_deduced,
                                           QualifiedType());
        ScopedValue<bool> group(placeholder_group, false);
        r = decl_specifier_seq(declared.first, s, false);
        if (r == AnalysisResult::WellFormed &&
            (s.typedef_ || s.static_ || s.extern_ || s.inline_))
            /* [stmt.pre]/8: "In the decl-specifier-seq of a condition, each
               decl-specifier shall be either a type-specifier or
               constexpr." */
            r = ill_formed(at,
                           "in the decl-specifier-seq of a condition, each "
                           "decl-specifier shall be either a type-specifier "
                           "or constexpr",
                           "stmt.pre");
        /* [dcl.type.class.deduct]/1: the template's name alone, if (C c = x) */
        DeductionClosures closures(*this);
        TemplateRef deduced_template = {};
        if (r == AnalysisResult::WellFormed)
            if (Optional<sema::Declared> named =
                    placeholder_class_template(s.type))
                deduced_template = class_template_for_deduction(named);
        if (deduced_template &&
            !function_templates[deduced_template].is_alias &&
            declared.third.is_node()) {
            Optional<sema::Declared> deduced_c;
            closures.keep(declared.third.index());
            r = deduced_class(declared.third, deduced_template, deduced_c);
            if (r == AnalysisResult::WellFormed && deduced_c)
                s.type = add_cv(entity_table[deduced_c].type, s.type.cv());
        }
        size_t first = block_variables.size();
        if (r == AnalysisResult::WellFormed) {
            ScopedValue unclaimable(declarations_claimable, false);
            in_condition = true;
            r = declare_with_initializer(at, declared.second, declared.third,
                                         true, s, false);
            in_condition = false;
        }
        if (r != AnalysisResult::WellFormed) {
            block_variables.resize(first);
            hold_names(at);
            return r;
        }
        /* [stmt.pre]/4: the condition's variable.  Not last_declared: the
           initializer may have instantiated a class (a deduced one,
           ArrayRef(a, n)) whose members were declared after it */
        sema::Declared variable = last_declared.value();
        if (block_variables.size() > first)
            variable = block_variables[first];
        declaration = declaration_statements(first, first_token(c));
        const Entity &e = variable.entity();
        m = ExpressionMeaning();
        m.category = ValueCategory::Lvalue;
        m.type = e.type;
        m.entity = variable;
        m.evaluation = Constness::Unknown;
        const struct Type record = type_table[e.type.unqualified()];
        if (record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference) {
            m.type = record.operand;
            m.entity = {};
        }
        m.node =
            expression_node(SemanticNode::Kind::Entity, m,
                            first_token(declared.second), variable.index());
    } else {
        VTRY_SET(r, expression(c, m));
    }
    if (!for_switch)
        r = contextual_bool(at, m);
    else
        r = switch_condition(at, m);
    if (r == AnalysisResult::WellFormed && declaration)
        m.node = expression_node(SemanticNode::Kind::ConditionDeclaration, m,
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
AnalysisResult SemanticAnalysis::switch_class_condition(SyntaxRef at,
                                                        ExpressionMeaning &m,
                                                        bool ambiguity_is_error)
{
    const sema::Class cls = class_of(m.type);
    require_complete(cls);
    /* [expr.const]: a class not complete has no conversion function */
    if (!cls.defined() && !cls.instantiated() &&
        !entity_table[cls].template_record)
        return ill_formed(at,
                          "an operand of incomplete class type in a "
                          "contextual integral conversion",
                          "expr.const");
    OwnedArray<sema::Function> functions;
    OwnedArray<sema::Declared> templates;
    bool followed = visible_conversion_functions(cls, functions, templates);
    TypeIndex to = {};
    unsigned types = 0, integral_functions = 0;
    for (sema::Function f : functions) {
        if (f.explicit_function())
            continue;
        QualifiedType result = conversion_function_result(f).type;
        const struct Type &r = type_table[result.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            result = r.operand;
        if (!is_integral(result) &&
            type_table[result.unqualified()].kind != Type::Kind::Enumeration)
            continue;
        integral_functions++;
        if (!types || result.unqualified() != to)
            types++;
        to = result.unqualified();
        /* [ext:gnu_attributes] diagnose_if on a conversion function: its
           condition (on the object converted) is not checked here */
        if (entity_table[f].gnu_flags.has(GnuFlag::DiagnoseIf))
            followed = false;
    }
    /* before C++14 a single such function (N3323) */
    if (tokens.files.behavior.edition < StandardEdition::Cplusplus14 &&
        functions.size() != 1) {
        /* C++11 [stmt.switch]/2, [expr.new]/6: "a single non-explicit
           conversion function to an integral or enumeration type": two
           of them (every function followed, none a template) are
           ambiguous */
        if (followed && templates.empty() && integral_functions > 1)
            return ill_formed(at,
                              "the contextual implicit conversion of an "
                              "operand of class type to an integral or "
                              "enumeration type is ambiguous",
                              "over.match.conv");
        /* (one integral among others: the single one) */
        if (!templates.empty() || integral_functions != 1)
            followed = false;
    }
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
    /* [stmt.switch]/2: no conversion function to an integral or
       enumeration type at all (explicit ones count, [over.match.conv]):
       "statement requires expression of integral or enumeration type" */
    if (followed && templates.empty() && !integral_functions) {
        bool any_integral = false;
        for (sema::Function f : functions) {
            QualifiedType result = conversion_function_result(f).type;
            const struct Type &r = type_table[result.unqualified()];
            if (r.kind == Type::Kind::LvalueReference ||
                r.kind == Type::Kind::RvalueReference)
                result = r.operand;
            any_integral = any_integral || is_integral(result) ||
                           type_table[result.unqualified()].kind ==
                               Type::Kind::Enumeration;
        }
        if (!any_integral)
            return ill_formed(at,
                              "the condition of a switch statement requires "
                              "an expression of integral or enumeration type",
                              "stmt.switch");
    }
    bool converted = false;
    if (followed && types == 1) {
        VTRY(r, conversion_function_call(
                    at, m, QualifiedType::make(to, cv_none), false)
                    .into(converted));
    }
    /* [expr.const]/5, [over.match.conv]: a converted constant expression's
       conversion is no direct-initialization: explicit conversion
       functions are not candidates ("explicit conversion function" of
       the operand's class); a class not complete has none at all */
    if (!converted && followed && templates.empty() && !integral_functions) {
        bool explicit_integral = false;
        for (sema::Function f : functions) {
            QualifiedType result = conversion_function_result(f).type;
            explicit_integral =
                explicit_integral || (entity_table[f].explicit_ &&
                                      (is_integral(result) ||
                                       type_table[result.unqualified()].kind ==
                                           Type::Kind::Enumeration));
        }
        if (explicit_integral)
            return ill_formed(at,
                              "an explicit conversion function is not used "
                              "for a converted constant expression",
                              "over.match.conv");
    }
    if (!converted)
        return not_supported_because(
            at, "stmt.switch",
            "a class operand of a contextual integral conversion without one "
            "integral or enumeration conversion function that analysis "
            "follows");
    return AnalysisResult::WellFormed;
}

/* [stmt.switch]/2: the value of a switch's condition, m */
AnalysisResult SemanticAnalysis::switch_condition(SyntaxRef at,
                                                  ExpressionMeaning &m)
{
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY(c, switch_class_condition(at, m));
    }
    VTRY(r, operand_value(at, m));
    switched_enumeration = QualifiedType();
    if (enumeration_of(m.type) && scoped_enumeration(m.type))
        switched_enumeration =
            QualifiedType::make(m.type.unqualified(), cv_none);
    /* [stmt.switch]/2: "The condition shall be of integral type,
       enumeration type, or class type. ... If the (possibly converted) type
       is subject to integral promotions, the condition is converted to the
       promoted type." */
    if (!promote_enumeration(m))
        enumeration_as_underlying(m);
    if (!is_integral(m.type)) {
        if (fundamental_of(m.type) == FundamentalType::None &&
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
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
