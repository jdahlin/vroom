/*
 * lambda-expression.cpp: [expr.prim.lambda] Lambda expressions, with
 * [expr.prim.lambda.capture].
 *
 *     lambda-expression:
 *         lambda-introducer lambda-declarator_opt compound-statement
 *         lambda-introducer < template-parameter-list > requires-clause_opt lambda-declarator_opt compound-statement
 *
 *     lambda-introducer:
 *         [ lambda-capture_opt ]
 *
 *     lambda-declarator:
 *         ( parameter-declaration-clause ) decl-specifier-seq_opt
 *             noexcept-specifier_opt attribute-specifier-seq_opt trailing-return-type_opt requires-clause_opt
 *
 *     lambda-capture:
 *         capture-default
 *         capture-list
 *         capture-default , capture-list
 *
 *     capture-default:
 *         &
 *         =
 *
 *     capture-list:
 *         capture
 *         capture-list , capture
 *
 *     capture:
 *         simple-capture
 *         init-capture
 *
 *     simple-capture:
 *         identifier ..._opt
 *         & identifier ..._opt
 *         this
 *         * this
 *
 *     init-capture:
 *         ..._opt identifier initializer
 *         & ..._opt identifier initializer
 *
 * The template-parameter-list, the requires-clause and the packs (...) are
 * P7's.  Lambdas are C++11's (N2927), init-captures C++14's (N3648),
 * * this C++17's (P0018R3) and constexpr in the lambda-declarator C++17's
 * (P0170R1); in an earlier edition each is clang's extension, P9's, as is
 * C++23's lambda-declarator without its parameters (P1102R2: [] mutable
 * { }).
 *
 * Scopes: [basic.scope.param]/1, "A function parameter (including one
 * appearing in a lambda-declarator) ... has function parameter scope", so
 * the parameters are seen in the compound-statement as a function's; and
 * [expr.prim.lambda.capture]/6: an init-capture "behaves as if it declares
 * and explicitly captures a variable of the form "auto init-capture ;"
 * whose declarative region is the lambda-expression's compound-statement",
 * so the init-captures are declared in a scope around the parameters and
 * the compound-statement.  An init-capture's initializer is the enclosing
 * context's ([expr.prim.lambda.capture]/6: "the initializer ... is
 * evaluated in the context where the lambda-expression appears"), so the
 * name is declared after it.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

Optional<SemanticAnalysis::LambdaContext &> SemanticAnalysis::current_lambda()
{
    if (lambdas.empty() || !function_state.active ||
        function_state.function != lambdas.back().call)
        return none_value;
    return lambdas.back();
}

/*
 * [expr.prim.lambda]/2: "A lambda-expression is a prvalue whose result
 * object is called the closure object."  [expr.prim.lambda.closure]/1:
 * "The type of a lambda-expression (which is also the type of the closure
 * object) is a unique, unnamed non-union class type, called the closure
 * type"; /2: "The closure type is declared in the smallest block scope,
 * class scope, or namespace scope that contains the corresponding
 * lambda-expression."
 */
AnalysisResult SemanticAnalysis::lambda_expression(LambdaExpression n,
                                                   ExpressionMeaning &m)
{
    /* [expr.prim.lambda.closure]/1 (C++20): a lambda-expression may be in
       an unevaluated operand; its compound-statement is no unevaluated
       operand, the function call operator being a function of its own */
    /* [expr.prim.lambda]/2 (C++17): "A lambda-expression shall not appear in
       an unevaluated operand" */
    if (unevaluated_operator &&
        !tokens.files.behavior.has(LanguageFeature::UnevaluatedLambdas))
        return ill_formed(n, "lambda expression in an unevaluated operand",
                          "expr.prim.lambda");
    /* [ext:clang_later_edition_features] before C++11 */
    if (!tokens.files.behavior.has(LanguageFeature::LambdaExpressions) &&
        !instantiation_depth) {
        VTRY(r, extension_used(DiagnosticId::SemaCxx11Extension,
                               n.first_token(), "lambdas"));
    }
    ScopedValue evaluated(unevaluated, 0u);
    ScopedValue evaluated_operator(unevaluated_operator, 0u);
    /* (a lambda's body, and a class in it, is in no init-capture of the
       default argument around it) */
    ScopedValue<bool> in_body(init_capture_in_default, false);
    return lambda_expression_analysed(n, m);
}

AnalysisResult
SemanticAnalysis::lambda_expression_analysed(LambdaExpression n,
                                             ExpressionMeaning &m)
{
    /* a lambda in a default argument or member initializer or while a
       candidate template is substituted; outside a function body only at
       namespace scope */
    /* ([temp.deduct]/8: a function body analysed to deduce a return type is
       no immediate context: its lambdas are made) */
    /* a default argument of a member declared in its class, whose
       definition every translation unit repeats (clang's closure type and
       name in the function's scope, whether or not the function is
       inline); the other kinds are not analysed */
    bool in_default =
        !function_state.active && default_argument_function &&
        entity_table[entity_table[default_argument_function.value()].enclosing]
                .kind == Entity::Kind::ClassType;
    /* (an aggregate's default member initializer: the class's scope,
       member_default_in_aggregate) */
    bool in_member_default =
        !function_state.active && function_state.this_class;
    /* (a variable template's initializer at namespace scope: its block
       scope is the context) */
    bool in_variable_template =
        !function_state.active &&
        entity_table[expression_context()].kind == Entity::Kind::BlockScope &&
        is_namespace(
            declared_or_none(entity_table[expression_context()].enclosing));
    /* (a default argument of its call operator is instantiated with the
       specialization, whose error is not told apart from the use's yet: an
       '=' before the body) */
    if (in_variable_template) {
        for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
            if (tokens[t].kind == TokenKind::OperatorOrPunctuator &&
                preprocessing_op_or_punc_primary(tokens[t].op_or_punc) ==
                    PreprocessingOpOrPunc::LeftBrace)
                break;
            if (tokens[t].kind == TokenKind::OperatorOrPunctuator &&
                preprocessing_op_or_punc_primary(tokens[t].op_or_punc) ==
                    PreprocessingOpOrPunc::Equal)
                return not_supported_because(
                    n, "expr.prim.lambda",
                    "a lambda with a default argument or an init-capture in "
                    "a variable template's initializer");
        }
    }
    /* (a static data member's initializer in a class being defined in
       another class: the scope around the class is that class's) */
    bool in_member_class =
        !function_state.active && defining_class &&
        !is_namespace(declared_or_none(expression_context())) &&
        entity_table[defining_class.value()].enclosing == expression_context();
    if ((!function_state.active && !in_variable_template && !in_member_class &&
         !is_namespace(declared_or_none(expression_context())) && !in_default &&
         !in_member_default) ||
        (substituting && !function_state.active && !in_member_default &&
         !closure_reuse) ||
        n.size() < 2)
        return not_supported_because(
            n, "expr.prim.lambda", "a lambda in a context that is not handled");
    /* [expr.prim.lambda]/5: a template-parameter-list makes a generic
       lambda, whose call operator is a template
       ([expr.prim.lambda.closure]/3); its requires-clause is the
       template's (lambda_constraint) */
    SyntaxElement declarator, template_list;
    bool has_placeholder = false;
    OwnedArray<SyntaxElement> introduced;
    listed_elements(n, introduced);
    for (uint32_t i = 1; i + 1 < n.size(); i++) {
        SyntaxElement x = introduced[i];
        if (x.is(SyntaxKind::LambdaDeclarator) && !declarator)
            declarator = x;
        else if (x.is(SyntaxKind::TemplateParameterList,
                      SyntaxKind::TypeParameter,
                      SyntaxKind::ParameterDeclaration))
            /* (a list of one template-parameter is that parameter) */
            template_list = x;
        else if (x.is(SyntaxKind::GnuAttributeSpecifier)) {
            /* [ext:clang_lambda_attributes] P2173R1: before the
               lambda-declarator, as the ones after the parameters */
            AnalysisResult a = lambda_gnu_attributes(x);
            if (a != AnalysisResult::WellFormed)
                return a;
        } else if (!x.is_token() && !x.is(SyntaxKind::RequiresClause,
                                          SyntaxKind::AttributeSpecifierSeq,
                                          SyntaxKind::AttributeSpecifier))
            return not_supported_because(
                n, "expr.prim.lambda",
                "an unhandled part in a lambda-expression");
    }
    if (declarator && !first_element(declarator.elements())
                           .is(PreprocessingOpOrPunc::LeftParenthesis))
        /* P1102R2: its specifiers and trailing-return-type are read after
           the ')' of the parameters */
        return not_supported_because(n, "expr.prim.lambda",
                                     "a lambda-declarator without parentheses");
    SyntaxElement body = n.compound_statement();
    if (!n.lambda_introducer() || !body)
        return not_supported_because(
            n, "expr.prim.lambda", "a lambda without an introducer or a body");
    if (declarator) {
        /* [expr.prim.lambda]/5: "A lambda is a generic lambda if the
           lambda-expression has any generic parameter type placeholders"
           (auto in a parameter's decl-specifier-seq) */
        OwnedArray<SyntaxRef> placeholders;
        if (!abbreviated_clause(declarator, placeholders))
            return not_supported_because(
                n, "expr.prim.lambda.closure",
                "a lambda whose placeholder parameters have no invented "
                "template head");
        has_placeholder = !placeholders.empty();
        /* generic lambdas are N3649's (C++14): before it [impl.clang]
           clang's error, "'auto' not allowed in lambda parameter" */
        /* (in an instantiation: reported at the template's definition,
           generic_lambdas_before_cxx14, and the lambda is analysed as the
           generic one clang makes of it) */
        if (has_placeholder &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus14 &&
            !instantiation_depth)
            return ill_formed(placeholders[0],
                              "a placeholder in a lambda's parameter type "
                              "before C++14",
                              "expr.prim.lambda");
        /* a requires-clause after the parameters: a generic lambda's,
           (lambda_constraint) */
        /* [dcl.decl]/4: only a templated function's: outside every
           template ([temp.pre]/8) a non-generic lambda's function call
           operator is none (a lambda within another is left alone) */
        if (!template_list && !has_placeholder &&
            last_element(declarator.elements())
                .is(SyntaxKind::RequiresClause) &&
            !instantiation_depth && !instantiating && !template_member_scope &&
            lambdas.empty())
            return ill_formed(last_element(declarator.elements()),
                              "a requires-clause on a declarator that "
                              "declares no templated function",
                              "dcl.decl");
        if (!template_list && !has_placeholder &&
            last_element(declarator.elements()).is(SyntaxKind::RequiresClause))
            return not_supported_because(
                n, "temp.constr",
                "a trailing requires-clause on a non-generic lambda");
    }

    LambdaContext l;
    l.at = n;
    l.enclosing_function = function_state.function;
    l.enclosing_class = function_state.this_class;
    /* the type of this where the lambda-expression is: in an enclosing
       lambda's body, the one it captured (a copy of *this is that
       lambda's member, const unless it is mutable) */
    if (Optional<LambdaContext &> outer = current_lambda()) {
        l.enclosing_this = outer->enclosing_this;
        for (size_t i = outer->first_capture; i < lambda_captures.size(); i++)
            if (lambda_captures[i].star_this) {
                QualifiedType object =
                    type_table[outer->enclosing_this.unqualified()].operand;
                Qualifiers cv = object.cv();
                if (!outer->mutable_)
                    cv |= cv_const;
                l.enclosing_this = QualifiedType::make(
                    type_table.pointer_to(
                        QualifiedType::make(object.unqualified(), cv)),
                    cv_none);
            }
    } else if (function_state.this_entity) {
        l.enclosing_this = entity_table[function_state.this_entity].type;
    }

    /* the closure type, a local class with no name */
    sema::Scope scope = current_scope;
    Optional<sema::Field> member;
    /* [abi:closure-types] a closure type in a default member initializer
       belongs to the data member, whose class is its scope */
    uint32_t default_parameter = 0;
    /* a default argument of a member function template's specialization,
       analysed at a call (the function's parameter scope hangs under its
       class, no function): the specialization is the closure's scope, as
       it is for a member declared in its class */
    bool in_default_call = false;
    if (!in_default && function_state.active && default_argument_function &&
        !current_lambda() &&
        entity_table[entity_table[default_argument_function.value()].enclosing]
                .kind == Entity::Kind::ClassType) {
        sema::Scope outermost = current_scope;
        while (!outermost.is_global() &&
               entity_table[outermost].kind == Entity::Kind::BlockScope)
            outermost = entity_table[outermost].enclosing;
        in_default_call =
            !outermost.is_global() &&
            outermost ==
                entity_table[default_argument_function.value()].enclosing;
    }
    if ((in_default || in_default_call) && !current_lambda()) {
        scope = scope_at(index_of(default_argument_function));
        /* [abi:closure-types] "d [<number>] _": the parameter, counted
           from the last (omitted), 0 the one before it */
        default_parameter = default_argument_from_end;
    } else if (initialized_member && !current_lambda()) {
        member = initialized_member;
        scope = declaring_scope(index_of(member));
    } else if (defining_class && !current_lambda() && !function_state.active) {
        /* [basic.scope.class]: a lambda-expression in a member-specification
           (e.g. a static data member's initializer) is in the class's scope */
        scope = scope_of(defining_class);
    }
    /* the key of the closures kept: the member's, or a deduction's */
    ClosureKey kept_key = ClosureKey::of_entity(index_of(member));
    if (!kept_key)
        kept_key = closure_reuse;
    if (kept_key)
        for (const MemberClosure &k : member_closures)
            if (k.lambda == n.index() && k.member == kept_key) {
                l.closure = k.closure;
                OwnedArray<CaptureRecord> again;
                for (uint32_t i = 0; i < k.capture_count; i++)
                    again.append(member_closure_captures[k.first_capture + i]);
                return closure_object(l, again, m);
            }
    const sema::Class c = new_class(0, scope);
    entity_table.set(entity_table[c], &EntityDetails::closure_variable,
                     index_of(member));
    entity_table.set(entity_table[c],
                     &EntityDetails::default_argument_parameter,
                     default_parameter);
    if (default_parameter)
        entity_table.set(
            entity_table[c], &EntityDetails::default_argument_definition,
            default_argument_closure_context(function_or_none(scope)));
    entity_table[c].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::ClassType, c), cv_none);
    entity_table.set(entity_table[c], &EntityDetails::lambda, n);
    closure_entities.append(c);
    Optional<sema::Variable> closure_owner = deducing_variable;
    if (!closure_owner && initializing_variable &&
        entity_table[initializing_variable].instantiation)
        closure_owner = initializing_variable;
    if (!function_state.active && closure_owner &&
        (entity_table[*closure_owner].inline_ ||
         entity_table[*closure_owner].instantiation))
        entity_table.set(entity_table[c], &EntityDetails::closure_variable,
                         index_of(closure_owner));
    entity_table[c].defined = true;
    entity_table[c].first_member = class_members.size();
    entity_table.set(entity_table[c], &EntityDetails::first_base,
                     class_bases.size());
    entity_table.add_declaration(c, n);
    l.closure = c;
    l.first_capture = lambda_captures.size();
    AnalysisResult r = lambda_introducer(n.lambda_introducer(), l);
    if (r != AnalysisResult::WellFormed) {
        lambda_captures.resize(l.first_capture);
        entity_table[c].kind = Entity::Kind::None;
        note_held(c);
        return r;
    }
    bool has_capture = n.lambda_introducer().size() > 2;

    QualifiedType type;
    OwnedArray<ParameterMeaning> parameters;
    bool generic = template_list || has_placeholder;
    if (generic)
        r = generic_lambda(n, template_list, declarator, l, has_capture, m);
    else
        r = lambda_call_type(n, declarator, l, type, parameters);
    if (r == AnalysisResult::WellFormed && generic && l.capture_ill_formed)
        r = AnalysisResult::IllFormed;
    if (generic && kept_key && r == AnalysisResult::WellFormed) {
        /* a generic lambda among a deduction's arguments is one closure for
           the deduction and the initialization too */
        MemberClosure k;
        k.lambda = n;
        k.closure = c;
        k.member = kept_key;
        k.first_capture = member_closure_captures.size();
        /* (the generic closure's captures, off the shared list already:
           generic_lambda) */
        k.capture_count = 0;
        for (const GenericClosure &g : generic_closures)
            if (g.closure == c) {
                k.capture_count = g.capture_count;
                for (const auto &capture : generic_closure_captures.run(
                         g.first_capture, g.capture_count))
                    member_closure_captures.append(capture);
            }
        member_closures.append(k);
    }
    /* (a generic lambda's captures left the shared list in generic_lambda,
       before its closure object named what an enclosing lambda captures
       now: those stay) */
    if (r != AnalysisResult::WellFormed) {
        if (lambda_captures.size() > l.first_capture)
            lambda_captures.resize(l.first_capture);
        entity_table[c].kind = Entity::Kind::None;
        note_held(c);
        return r;
    }
    if (generic)
        return r;

    /* [expr.prim.lambda.closure]/3: "The closure type for a
       lambda-expression has a public inline function call operator (for a
       non-generic lambda) ... whose parameters and return type are
       described by the lambda-expression's parameter-declaration-clause
       and trailing-return-type respectively"; /4: "The function call
       operator or operator template is declared const
       ([class.mfct.non-static]) if and only if the lambda-expression's
       parameter-declaration-clause is not followed by mutable." */
    uint32_t call_name = operator_name(PreprocessingOpOrPunc::LeftParenthesis);
    const sema::FunctionDeclaration f = new_function(call_name, c);
    f.declare_type(type);
    entity_table[f].nonstatic_member = !l.static_;
    entity_table[f].member_cv = cv_const;
    if (l.mutable_ || l.static_)
        entity_table[f].member_cv = cv_none;
    f.declare_inline();
    entity_table[f].constexpr_ = l.constexpr_;
    entity_table[f].immediate = l.immediate;
    f.define();
    f.declare_operator(PreprocessingOpOrPunc::LeftParenthesis);
    entity_table[f].placeholder_return =
        contains_placeholder(type_table[type.unqualified()].operand);
    entity_table.add_declaration(f, n);
    entity_table.bind(c, call_name, f);
    entity_table.set(entity_table[c], &EntityDetails::call_operator, f);
    l.call = f;
    r = lambda_default_arguments(n, f, parameters);
    if (r != AnalysisResult::WellFormed) {
        entity_table[c].kind = Entity::Kind::None;
        note_held(c);
        lambda_captures.resize(l.first_capture);
        return r;
    }

    OwnedArray<CaptureRecord> captures;
    r = lambda_body(n, body, l, parameters, captures);
    if (r == AnalysisResult::WellFormed)
        r = closure_class(c, n, has_capture);
    if (r != AnalysisResult::WellFormed) {
        entity_table[c].kind = Entity::Kind::None;
        note_held(c);
        entity_table.set(entity_table[c], &EntityDetails::size, 0);
        return r;
    }
    if (kept_key) {
        MemberClosure k;
        k.lambda = n;
        k.closure = c;
        k.member = kept_key;
        k.first_capture = member_closure_captures.size();
        k.capture_count = captures.size();
        for (const CaptureRecord &x : captures)
            member_closure_captures.append(x);
        member_closures.append(k);
    }
    return closure_object(l, captures, m);
}

/*
 * [ext:clang_blocks] a block literal (clang Language Extensions, Blocks):
 * its body is a function's, whose return type is deduced from its return
 * statements as a lambda's without a trailing-return-type; it names the
 * automatic variables of the enclosing function as copies, const, as a
 * lambda with a capture-default of = that is not mutable does.  Analysed
 * as that lambda's closure; the expression is a prvalue of a block
 * pointer to the call operator's function type, which code generation
 * does not lower yet (a BlockLiteral node).
 */
AnalysisResult SemanticAnalysis::clang_block_literal(ClangBlockLiteral n,
                                                     ExpressionMeaning &m)
{
    /* [impl.clang] without -fblocks a ^ there is "blocks support
       disabled" */
    if (!tokens.files.behavior.has(Extension::ClangBlocks))
        return ill_formed(n, "a block literal needs blocks support (-fblocks)",
                          "ext.clang");
    if ((!function_state.active &&
         !is_namespace(declared_or_none(expression_context()))) ||
        current_lambda() || substituting || instantiation_depth)
        return not_supported_because(
            n, "ext.clang", "a block literal in a context that is not handled");
    ScopedValue evaluated(unevaluated, 0u);
    ScopedValue evaluated_operator(unevaluated_operator, 0u);
    /* (GNU attributes before the parameters, as a lambda's:
       lambda_gnu_attributes) */
    for (SyntaxElement x : n.elements())
        if (x.is(SyntaxKind::GnuAttributeSpecifier)) {
            AnalysisResult a = lambda_gnu_attributes(x);
            if (a != AnalysisResult::WellFormed)
                return a;
        }
    LambdaContext l;
    l.at = n;
    l.enclosing_function = function_state.function;
    l.enclosing_class = function_state.this_class;
    l.default_capture = CaptureDefault::Copy;
    if (function_state.this_entity)
        l.enclosing_this = entity_table[function_state.this_entity].type;
    const sema::Class c = new_class(0, current_scope);
    entity_table[c].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::ClassType, c), cv_none);
    entity_table[c].defined = true;
    entity_table[c].first_member = class_members.size();
    entity_table.set(entity_table[c], &EntityDetails::first_base,
                     class_bases.size());
    entity_table.add_declaration(c, n);
    l.closure = c;
    l.first_capture = lambda_captures.size();
    QualifiedType type;
    OwnedArray<ParameterMeaning> parameters;
    AnalysisResult r =
        lambda_call_type(n, n.lambda_declarator(), l, type, parameters);
    uint32_t call_name = operator_name(PreprocessingOpOrPunc::LeftParenthesis);
    const sema::FunctionDeclaration f = new_function(call_name, c);
    f.declare_type(type);
    f.declare_nonstatic_member(cv_const);
    f.declare_inline();
    f.define();
    f.declare_operator(PreprocessingOpOrPunc::LeftParenthesis);
    entity_table[f].placeholder_return = true;
    entity_table.add_declaration(f, n);
    entity_table.bind(c, call_name, f);
    entity_table.set(entity_table[c], &EntityDetails::call_operator, f);
    l.call = f;
    if (l.enclosing_function) {
        BlockFunction b;
        b.call = f;
        b.outer = l.enclosing_function.value();
        block_functions.append(b);
    }
    /* ([dcl.fct.default]/3: the parameters' default arguments, as a
       lambda's) */
    if (r == AnalysisResult::WellFormed)
        r = lambda_default_arguments(n, f, parameters);
    OwnedArray<CaptureRecord> captures;
    if (r == AnalysisResult::WellFormed)
        r = lambda_body(n, n.compound_statement(), l, parameters, captures);
    if (r == AnalysisResult::WellFormed)
        r = closure_class(c, n, true);
    if (r == AnalysisResult::WellFormed)
        r = closure_object(l, captures, m);
    if (r != AnalysisResult::WellFormed) {
        lambda_captures.resize(l.first_capture);
        entity_table[c].kind = Entity::Kind::None;
        note_held(c);
        return r;
    }
    m.node = expression_node(SemanticNode::Kind::BlockLiteral, m,
                             n.first_token(), m.node);
    m.type = QualifiedType::make(
        type_table.block_pointer_to(entity_table[f].type), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    m.entity = {};
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.fct.default]/3: the default arguments of a non-generic lambda's
 * function call operator f.  One that names a local entity or this is not
 * analysed here (/8, [dcl.fct.default]/9: mostly ill-formed).
 */
AnalysisResult SemanticAnalysis::lambda_default_arguments(
    SyntaxRef n, sema::Function f, const OwnedArray<ParameterMeaning> &list)
{
    bool any = false;
    for (const ParameterMeaning &p : list) {
        if (!p.default_argument)
            continue;
        any = true;
        SyntaxRef clause = node_of(p.default_argument);
        TokenIndex first = clause.first_token();
        TokenIndex end = clause.end_token();
        if (p.default_argument.is_token()) {
            first = p.default_argument.token();
            end = first + 1;
        }
        for (TokenIndex t = first; t < end; t++) {
            /* (the name of a lambda in it, in a specialization, is not
               clang's yet) */
            if (instantiation_depth &&
                is_operator(tokens[t], PreprocessingOpOrPunc::LeftBracket))
                return not_supported_because(
                    n, "dcl.fct.default",
                    "a lambda's default argument with a lambda or a "
                    "subscript in a template's specialization");
            if (tokens[t].kind == TokenKind::Keyword &&
                syntax_parser.keyword_of(tokens[t]) == StandardKeyword::This)
                return not_supported_because(n, "dcl.fct.default",
                                             "a lambda's default argument "
                                             "naming this");
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            LookupResult found =
                lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
            if (!found.entity)
                continue;
            const Entity &x = entity_table[found.entity];
            /* [expr.const]: an immediate invocation in it is checked
               where it is used, which analysis does not follow */
            if (x.immediate)
                return not_supported_because(n, "dcl.fct.default",
                                             "a lambda's default argument "
                                             "naming an immediate function");
            if ((x.kind == Entity::Kind::Variable ||
                 x.kind == Entity::Kind::StructuredBinding) &&
                !is_namespace(declared_or_none(x.enclosing)) &&
                entity_table[x.enclosing].kind != Entity::Kind::ClassType)
                return not_supported_because(n, "dcl.fct.default",
                                             "a lambda's default argument "
                                             "naming a local variable");
        }
    }
    if (!any)
        return AnalysisResult::WellFormed;
    OwnedArray<ParameterMeaning> saved =
        static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
    function_parameters.clear();
    for (const ParameterMeaning &p : list)
        function_parameters.append(p);
    AnalysisResult r = default_arguments(n, f, Entity::Kind::Function, true);
    function_parameters = static_cast<OwnedArray<ParameterMeaning> &&>(saved);
    return r;
}

/* whether an identifier of part is the name of an init-capture of l */
bool SemanticAnalysis::names_init_capture(SyntaxElement part,
                                          const LambdaContext &l) const
{
    for (TokenIndex t = part.first_token(); t < part.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        for (size_t i = l.first_capture; i < lambda_captures.size(); i++) {
            const CaptureRecord &c = lambda_captures[i];
            if (!c.init_capture)
                continue;
            uint32_t captured = c.pack_name;
            if (c.variable)
                captured = entity_table[c.variable].name;
            if (captured == name)
                return true;
        }
    }
    return false;
}

/* [ext:gnu_attributes] always_inline, noinline and the like on a lambda: no
   effect on the closure type */
AnalysisResult SemanticAnalysis::lambda_gnu_attributes(SyntaxRef part)
{
    GnuAttributeSet g;
    VTRY(a, gnu_attribute_specifier(part, g));
    return refuse_unapplied_attributes(part, g);
}

/*
 * The function call operator's type and parameters from the
 * lambda-declarator d of lambda-expression n (0: none), in the current
 * scope: a generic lambda's template-parameters' or a specialization's.
 */
AnalysisResult
SemanticAnalysis::lambda_call_type(SyntaxRef n, SyntaxRef d, LambdaContext &l,
                                   QualifiedType &type,
                                   OwnedArray<ParameterMeaning> &parameters)
{
    /* [expr.prim.lambda]/4: "If a lambda-expression does not include a
       lambda-declarator, it is as if the lambda-declarator were ().  The
       lambda return type is auto, which is replaced by the type specified
       by the trailing-return-type if provided and/or deduced from return
       statements as described in [dcl.spec.auto]." */
    FunctionDeclarator saved = save_function_declarator();
    AnalysisResult r = AnalysisResult::WellFormed;
    QualifiedType returns = placeholder_type(false);
    type = returns;
    if (d) {
        bool closed = false;
        OwnedArray<SyntaxElement> declared;
        listed_elements(d, declared);
        for (uint32_t i = 0; i < d.size() && r == AnalysisResult::WellFormed;
             i++) {
            SyntaxElement part = declared[i];
            if (part.is(PreprocessingOpOrPunc::RightParenthesis)) {
                closed = true;
                continue;
            }
            if (!closed)
                continue;
            /* an init-capture's name in the noexcept-specifier:
               [expr.prim.lambda.capture]/6 declares it in the
               compound-statement, clang finds it in the declarator too
               [impl.clang]; the specifier is analysed in a scope that does
               not have it, so it is refused here, not taken as undeclared */
            if (part.is(SyntaxKind::NoexceptSpecifier) &&
                names_init_capture(part, l)) {
                r = not_supported_because(n, "expr.prim.lambda.capture",
                                          "an init-capture named in the "
                                          "noexcept-specifier");
                continue;
            }
            OwnedArray<SyntaxElement> specifiers;
            if (part.is(SyntaxKind::DeclSpecifierSeq)) {
                for (auto child : part.elements())
                    specifiers.append(child);
            } else if (part.is(SyntaxKind::GnuAttributeSpecifier)) {
                /* [ext:gnu_attributes] always_inline and the like: no
                   effect on the closure type */
                AnalysisResult a = lambda_gnu_attributes(part);
                if (a != AnalysisResult::WellFormed)
                    r = a;
            } else if (part.is_token()) {
                specifiers.append(part);
            }
            for (SyntaxElement sp : specifiers) {
                StandardKeyword kw = StandardKeyword::None;
                if (sp.is_token())
                    kw = sp.keyword();
                if (kw == StandardKeyword::Mutable)
                    l.mutable_ = true;
                else if (kw == StandardKeyword::Static)
                /* [ext:clang_later_edition_features] P1169R4 (C++23): the
                       function call operator is a static member function */
                {
                    l.static_ = true;
                    /* P1169R4: "A lambda-expression with a static
                       specifier shall have no lambda-capture and no
                       mutable specifier" */
                    if (l.mutable_ || n.lambda_introducer().size() > 2)
                        r = ill_formed(n,
                                       "a static lambda has no captures and "
                                       "is not mutable",
                                       "expr.prim.lambda");
                } else if (kw == StandardKeyword::Constexpr)
                    /* [expr.prim.lambda.closure]/4: "The function call
                       operator or any given operator template
                       specialization is a constexpr function if either the
                       corresponding lambda-expression's
                       parameter-declaration-clause is followed by
                       constexpr or consteval, or it satisfies the
                       requirements for a constexpr function" */
                    l.constexpr_ = true;
                else if (kw == StandardKeyword::Consteval) {
                    /* [dcl.constexpr]/2: consteval implies constexpr; an
                       immediate function ([expr.const]/13) */
                    l.constexpr_ = true;
                    l.immediate = true;
                } else {
                    r = not_supported_because(
                        n, "dcl.constexpr",
                        "a lambda specifier that has no rules");
                }
            }
            if (part.is(SyntaxKind::TrailingReturnType)) {
                if (part.size() != 2 ||
                    !first_element(part.elements(1)).is(SyntaxKind::TypeId)) {
                    r = not_supported_because(
                        n, "dcl.fct",
                        "a lambda trailing return type that is not -> type-id");
                    continue;
                }
                /* an init-capture's name in the trailing-return-type:
                   [expr.prim.lambda.capture]/6 declares it in the
                   compound-statement, clang finds it in the declarator
                   too.  A type that does not name one is the same either
                   way. */
                if (names_init_capture(part, l))
                    r = not_supported_because(n, "expr.prim.lambda.capture",
                                              "an init-capture named in the "
                                              "trailing-return-type");
                if (r != AnalysisResult::WellFormed)
                    continue;
                /* (names in it have the types of the members that would
                   capture them; those in the parameters do not) */
                Optional<LambdaContext &> outer_declaring = declaring_lambda;
                declaring_lambda = l;
                size_t claims_before = expressions.size();
                declared_view_used = false;
                /* [basic.scope.param]/1: the lambda-declarator's
                   parameters are in scope in the trailing-return-type:
                   their types first (analysed again below) */
                sema::Scope outer = current_scope;
                QualifiedType probe = placeholder_type(false);
                r = function(d, probe);
                if (r == AnalysisResult::WellFormed) {
                    open_parameter_scope();
                    /* [dcl.spec.auto]/3: -> auto, -> decltype(auto) */
                    placeholder_allowed = true;
                    r = type_id(first_element(part.elements(1))).into(returns);
                }
                current_scope = outer;
                /* (a claim of what a name's type is there is clang's from
                   outside the lambda: not checkable) */
                if (declared_view_used)
                    expressions.resize(claims_before);
                declaring_lambda = outer_declaring;
                if (r == AnalysisResult::WellFormed && abstract_class(returns))
                    r = not_supported_because(
                        n, "class.abstract",
                        "a lambda returning an abstract class");
            }
        }
        type = returns;
        in_member_declarator = false;
        if (r == AnalysisResult::WellFormed)
            r = function(d, type);
    } else {
        type = QualifiedType::make(
            type_table.function(returns, {}, false, false), cv_none);
    }
    parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
    /* (the body's: lambda_body declares it) */
    l.empty_pack = function_empty_pack;
    restore_function_declarator(std::move(saved));
    for (const ParameterMeaning &parameter : parameters) {
        if (r != AnalysisResult::WellFormed)
            break;
        /* [expr.prim.lambda.capture]/5: "If an identifier in a
           simple-capture appears as the declarator-id of a parameter of the
           lambda-declarator's parameter-declaration-clause, the program is
           ill-formed." */
        for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
            if (parameter.id && lambda_captures[i].variable &&
                !lambda_captures[i].init_capture &&
                entity_table[lambda_captures[i].variable].name ==
                    tokens.identifier(parameter.id))
                r = ill_formed_at_token(parameter.id,
                                        "an identifier in a simple-capture "
                                        "shall not appear as the "
                                        "declarator-id of a parameter of the "
                                        "lambda-declarator",
                                        "expr.prim.lambda.capture");
    }
    return r;
}

/*
 * The compound-statement body of lambda-expression n, the function call
 * operator l.call's body ([expr.prim.lambda.closure]/12), with its
 * parameters; the captures it made appended to captures.
 */
AnalysisResult
SemanticAnalysis::lambda_body(SyntaxRef n, SyntaxElement body, LambdaContext &l,
                              OwnedArray<ParameterMeaning> &parameters,
                              OwnedArray<CaptureRecord> &captures)
{
    /* the compound-statement, the function call operator's body
       ([expr.prim.lambda.closure]/12) */
    LambdaEnclosingState saved;
    /* [expr.const]/13: the body is a function's, an immediate function
       context when the lambda is consteval, not the array bound's */
    ScopedValue<bool> bound_context(array_bound_context, false);
    saved.function = std::move(function_state);
    function_state = FunctionContext();
    saved.block_variables =
        static_cast<OwnedArray<sema::Declared> &&>(block_variables);
    block_variables = OwnedArray<sema::Declared>();
    saved.scope = current_scope;
    saved.last_declared = last_declared;
    saved.declaration = current_declaration;
    saved.claim_place = claim_place;
    saved.claim_scope = claim_scope;
    saved.declaration_deduced = declaration_deduced;
    saved.placeholder_group = placeholder_group;
    saved.deducing_variable = deducing_variable;
    saved.in_condition = in_condition;
    declaration_deduced = QualifiedType();
    placeholder_group = false;
    deducing_variable = {};
    in_condition = false;
    saved.declarator = save_function_declarator();
    function_parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(parameters);
    function_empty_pack = l.empty_pack;
    last_declared = as_declared(l.call);
    lambdas.append(l);
    /* [temp.deduct]/9: "A lambda-expression appearing in a function type or
       a template parameter is not considered part of the immediate context
       for the purposes of template argument deduction": an error in its
       body is the program's, not a deduction failure (as
       define_class_outside) */
    unsigned outer_substituting = substituting;
    AnalysisResult r = with_value(
        substituting, 0, [&] { return analyse_function_body(n, body); });
    if (outer_substituting && r == AnalysisResult::IllFormed)
        definition_failures++;
    if (r == AnalysisResult::WellFormed)
        r = resolve_pending_uses(lambdas.back());
    else
        pending_uses.resize(0);
    /* the captures the body made, and the lambda off the stack (an
       enclosing lambda's captures go on after its own) */
    l = lambdas.back();
    lambdas.resize(lambdas.size() - 1);
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        captures.append(lambda_captures[i]);
    lambda_captures.resize(l.first_capture);
    restore_function_declarator(std::move(saved.declarator));
    function_state = std::move(saved.function);
    block_variables =
        static_cast<OwnedArray<sema::Declared> &&>(saved.block_variables);
    current_scope = scope_at(saved.scope);
    last_declared = saved.last_declared;
    current_declaration = saved.declaration;
    claim_place = saved.claim_place;
    claim_scope = saved.claim_scope;
    declaration_deduced = saved.declaration_deduced;
    placeholder_group = saved.placeholder_group;
    deducing_variable = saved.deducing_variable;
    in_condition = saved.in_condition;
    return r;
}

/*
 * [expr.prim.lambda.closure]/3: "For a generic lambda, the closure type
 * has a public inline function call operator member template
 * ([temp.mem]) whose template-parameter-list consists of the specified
 * template-parameter-list, if any, to which is appended one invented type
 * template-parameter for each occurrence of a generic parameter type
 * placeholder in the lambda's parameter-declaration-clause, in order of
 * appearance."  Here with a template-parameter-list and no placeholder:
 * the template's record is a member function template's (member-template.cpp),
 * whose definition is the lambda-expression; a specialization's
 * declaration and body are the lambda-declarator and compound-statement
 * analysed again (instantiate, instantiate_definition).  The captures are
 * made here (implicit_captures), none by an instantiation's body: they
 * would change the closure type after its use.
 */
AnalysisResult SemanticAnalysis::generic_lambda(SyntaxRef n, SyntaxRef list,
                                                SyntaxRef declarator,
                                                LambdaContext &l,
                                                bool has_capture,
                                                ExpressionMeaning &m)
{
    const sema::Class c = l.closure;
    OwnedArray<SyntaxElement> list_items;
    if (!list)
        ;
    else if (list.is(SyntaxKind::TemplateParameterList))
        listed_elements(list, list_items);
    else
        list_items.append(list);
    OwnedArray<SyntaxRef> parameters;
    for (SyntaxElement p : list_items) {
        if (p.is_token())
            continue;
        parameters.append(p);
    }
    /* [expr.prim.lambda.closure]/3: "to which is appended one invented
       type template-parameter for each occurrence of a generic parameter
       type placeholder in the lambda's parameter-declaration-clause, in
       order of appearance" */
    if (declarator && !abbreviated_clause(declarator, parameters))
        return not_supported_because(
            n, "temp.variadic",
            "a generic lambda whose template parameters could not be invented");
    VTRY(valid, validate_template_parameters(n, parameters, true, true, true));
    uint32_t clauses = 0;
    for (SyntaxElement x : n.elements(1))
        clauses += x.is(SyntaxKind::RequiresClause);
    if (clauses && declarator &&
        last_element(declarator.elements()).is(SyntaxKind::RequiresClause))
        return not_supported_because(
            n, "temp.constr",
            "requires-clauses both after the template head and the declarator");
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY(r, template_parameter_scope(n, parameters, c, 0, index, scope, first));
    /* the template's declarator, in the template-parameters' scope; what
       it records for claims is the template's, which clang has none of */
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    QualifiedType type;
    OwnedArray<ParameterMeaning> call_parameters;
    r = with_value(current_scope, scope, [&] {
        return lambda_call_type(n, declarator, l, type, call_parameters);
    });
    /* [dcl.fct.default]/4: the trailing parameters with a default
       argument */
    uint32_t defaults = 0;
    for (const ParameterMeaning &x : call_parameters) {
        if (!x.default_argument)
            defaults = 0;
        else
            defaults++;
    }
    /* (as lambda_default_arguments: the mangled name of such a lambda in a
       specialization is not clang's yet) */
    /* (a lambda in one may capture what a default argument may not
       name, [dcl.fct.default]/9: not analysed) */
    for (const ParameterMeaning &x : call_parameters) {
        if (r != AnalysisResult::WellFormed || !x.default_argument ||
            x.default_argument.is_token())
            continue;
        SyntaxRef clause = node_of(x.default_argument);
        for (TokenIndex t = clause.first_token(); t < clause.end_token(); t++)
            if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBracket))
                r = not_supported_because(
                    n, "dcl.fct.default",
                    "a generic lambda's default argument with a [");
    }
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* the body is analysed once per specialization, after the closure
       type is complete: the captures a capture-default makes are those
       of the names the body has (implicit_captures) */
    if (r == AnalysisResult::WellFormed)
        r = implicit_captures(n, l, call_parameters);
    if (r != AnalysisResult::WellFormed)
        return r;
    uint32_t call_name = operator_name(PreprocessingOpOrPunc::LeftParenthesis);
    FunctionTemplate record =
        new_template(call_name, c, n, index, first, parameters.size());
    record.definition = n;
    record.declarator = n;
    record.default_arguments = defaults;
    record_written_parameter_names(record, call_parameters);
    const sema::Declared t = declared_of(record.entity);
    entity_table[t].type = type;
    entity_table[t].defined = true;
    entity_table[t].linkage_of_name = c.linkage_of_name();
    entity_table[t].nonstatic_member = !l.static_;
    entity_table[t].member_cv = cv_const;
    if (l.mutable_ || l.static_)
        entity_table[t].member_cv = cv_none;
    entity_table[t].inline_ = true;
    entity_table[t].constexpr_ = l.constexpr_;
    entity_table[t].immediate = l.immediate;
    entity_table[t].operator_function = true;
    entity_table.set(entity_table[t], &EntityDetails::implemented,
                     PreprocessingOpOrPunc::LeftParenthesis);
    hold_template_name(record, call_name, c);
    entity_table.set(entity_table[c], &EntityDetails::call_operator, t.index());
    OwnedArray<CaptureRecord> captures;
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        captures.append(lambda_captures[i]);
    /* (off the shared list, as lambda_body's: an enclosing lambda's
       captures go on after its own, and its this is not this one's) */
    lambda_captures.resize(l.first_capture);
    GenericClosure g;
    g.closure = c;
    g.default_capture = l.default_capture;
    g.mutable_ = l.mutable_;
    g.static_ = l.static_;
    g.enclosing_this = l.enclosing_this;
    g.enclosing_function = l.enclosing_function;
    g.enclosing_class = l.enclosing_class;
    g.first_capture = generic_closure_captures.size();
    g.capture_count = captures.size();
    for (const CaptureRecord &x : captures)
        generic_closure_captures.append(x);
    generic_closures.append(g);
    VTRY_SET(r, closure_class(c, n, has_capture));
    return closure_object(l, captures, m);
}

/*
 * [expr.prim.lambda]/1: a generic lambda's requires-clause, after its
 * template-parameter-list or its lambda-declarator (generic_lambda
 * refuses both), or none
 */
SyntaxElement
SemanticAnalysis::lambda_constraint(SyntaxRef n,
                                    Optional<bool &> trailing) const
{
    for (SyntaxElement child : n.elements(1)) {
        SyntaxElement c = child;
        bool in_declarator = c.is(SyntaxKind::LambdaDeclarator);
        if (in_declarator)
            c = last_element(c.elements());
        if (!c.is(SyntaxKind::RequiresClause) || c.size() != 2)
            continue;
        if (trailing)
            trailing.value() = in_declarator;
        return first_element(c.elements(1));
    }
    return {};
}

/* the invented template-parameters ([expr.prim.lambda.closure]/3) of
   lambda-expression n: one for each generic parameter type placeholder */
uint32_t SemanticAnalysis::invented_parameter_count(SyntaxRef n) const
{
    OwnedArray<SyntaxRef> placeholders;
    for (SyntaxElement x : n.elements(1))
        if (x.is(SyntaxKind::LambdaDeclarator))
            abbreviated_clause(x, placeholders);
    return placeholders.size();
}

/*
 * A generic lambda's specialization (instantiate, instantiate_definition):
 * its declaration, the lambda-declarator in the current scope, where the
 * template-parameters' names are the arguments; with body, its
 * compound-statement too, as specialization's body.
 */
AnalysisResult
SemanticAnalysis::lambda_specialization(SyntaxRef n, bool body,
                                        QualifiedType &type,
                                        Optional<sema::Function> specialization)
{
    SyntaxRef declarator = 0;
    for (SyntaxElement x : n.elements(1))
        if (x.is(SyntaxKind::LambdaDeclarator))
            declarator = x;
    LambdaContext l;
    l.at = n;
    sema::Scope around = entity_table[current_scope].enclosing;
    while (entity_table[around].kind != Entity::Kind::ClassType)
        around = entity_table[around].enclosing;
    l.closure = around.to_class();
    l.call = specialization;
    l.first_capture = lambda_captures.size();
    /* the closure's captures, made where the lambda-expression is */
    uint32_t made = 0;
    for (const GenericClosure &g : generic_closures)
        if (g.closure == l.closure) {
            l.default_capture = g.default_capture;
            l.mutable_ = g.mutable_;
            l.static_ = g.static_;
            l.enclosing_this = g.enclosing_this;
            l.enclosing_function = g.enclosing_function;
            l.enclosing_class = g.enclosing_class;
            made = g.capture_count;
            for (const auto &capture :
                 generic_closure_captures.run(g.first_capture, g.capture_count))
                lambda_captures.append(capture);
        }
    l.sealed = true;
    OwnedArray<ParameterMeaning> parameters;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue<QualifiedType> enclosing(specializing_lambda_this,
                                             l.enclosing_this);
        r = lambda_call_type(n, declarator, l, type, parameters);
    }
    if (r != AnalysisResult::WellFormed || !body) {
        lambda_captures.resize(l.first_capture);
        /* (the declaration's parameters, whose default arguments the
           caller analyses for the specialization) */
        if (!body)
            function_parameters =
                static_cast<OwnedArray<ParameterMeaning> &&>(parameters);
        return r;
    }
    OwnedArray<CaptureRecord> captures;
    r = lambda_body(n, last_element(n.elements()), l, parameters, captures);
    /* (lambda_body took the captures off lambda_captures) */
    if (r == AnalysisResult::WellFormed && captures.size() != made)
        return not_supported_because(
            n, "expr.prim.lambda.capture",
            "a lambda that gained captures when its body was analysed again");
    return r;
}

} // namespace cplusplus
