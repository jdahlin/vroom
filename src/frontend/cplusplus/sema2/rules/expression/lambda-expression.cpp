/*
 * lambda-expression.cpp: [expr.prim.lambda] a lambda-expression, a prvalue
 * of its closure type ([expr.prim.lambda.closure]).
 *
 *     lambda-expression:
 *         lambda-introducer lambda-declarator_opt compound-statement
 *         lambda-introducer < template-parameter-list > requires-clause_opt lambda-declarator_opt compound-statement
 *
 *     lambda-declarator:
 *         ( parameter-declaration-clause ) decl-specifier-seq_opt
 *             noexcept-specifier_opt attribute-specifier-seq_opt trailing-return-type_opt requires-clause_opt
 *
 * The closure type is an unnamed class of the scope the lambda-expression
 * is in, its captures' members and its function call operator the members;
 * the operator's body is analysed in its class's scope, in which the names
 * of the enclosing scopes are found.  A generic lambda's operator is a
 * member function template, its body analysed once, as its pattern
 * ([temp.res]/8), and instantiated by each call.  In a template the
 * closure type is the pattern of each instantiation's own.
 */
#include "../basic/function-name.h"
#include "../../context/written-signature.h"
#include "../template/unexpanded-packs.h"
#include "../class/class-completion.h"
#include "../declaration/coroutine-definition.h"
#include "lambda.h"
#include "../../context/expression-nodes.h"
#include "../../context/unexpanded.h"
#include "../class/special-members.h"
#include "../declaration/attributes.h"
#include "../overload/enable-if.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"
#include "../template/constraint-expressions.h"
#include "../template/template-parameters.h"
#include "../template/templates.h"
#include "../../syntax/lambda-expression.h"
#include "../declaration/function-definition.h"
#include "../declaration/placeholder-deduction.h"

namespace cplusplus::sema2
{

Expression LambdaRules::made(Location at, Closure closure,
                             const ScratchFrame<Expression> &values)
{
    return new (context) AggregateInitialization(at, closure.type(), values);
}

/* the operator's body ([dcl.fct.def.general]) */
Checked LambdaRules::body(syntax::CompoundStatement written, LambdaBody &lambda,
                          Type returns, FunctionParameters parameters)
{
    Restore<uint32_t> evaluated(context.within.unevaluated, 0);
    Restore<bool> no_condition(context.within.constant_condition, false);
    Restore<bool> available_only(context.within.unavailable, false);
    Restore<Optional<LambdaBody &>> within(context.lambda_body, lambda);
    auto member_defined = context.nesting.member_defined;
    FunctionScope scope(context, returns, context.parameter_list(parameters),
                        lambda.call);
    context.nesting.member_defined = member_defined;
    context.coroutine.definition = lambda.call->where();
    Scope parameter_scope = context.scope();
    lambda.constants = context.constant_names.size();
    ExpressionIndex start = context.next_expression();
    StatementRules statements(context);
    auto analysed = statements.compound_statement(written);
    if (lambda.constexpr_)
        if (Checked literal = FunctionDefinitionRules::literal_signature(
                context, *lambda.call, context.parameter_list(parameters));
            !literal)
            return literal.failure();
    bool has_result = true;
    DeclarationRules declarations(context);
    if (lambda.constexpr_)
        has_result = static_cast<bool>(
            FunctionDefinitionRules(declarations)
                .constexpr_result(*lambda.call, static_cast<bool>(analysed),
                                  !analysed && !analysed.unsupported()));
    if (!analysed) {
        if (!analysed.unsupported())
            (void)CoroutineRules::finish(context, *lambda.call, false);
        return analysed.failure();
    }
    if (Checked deduced =
            PlaceholderRules(context).finish_return_deduction(*lambda.call);
        !deduced)
        return deduced.failure();
    if (Checked checked = constant_names_captured(lambda, start); !checked)
        return checked.failure();
    Function call = *lambda.call;
    if (Checked checked = CoroutineRules::finish(context, call, true); !checked)
        return checked.failure();
    SpecialMemberRules special(context);
    special.prepare_calls(call);
    if (Checked checked = special.parameters_destroyed(call); !checked)
        return checked.failure();
    call.define(context, *analysed, parameters, parameter_scope);
    if (lambda.constexpr_ && has_result &&
        call.constexpr_kind() == ConstexprKind::Constexpr)
        (void)ConstantExpressionRules(context).definition(call, *analysed);
    return done;
}

/* [ext:clang_later_edition_features] C++23's static lambda
   ([expr.prim.lambda.general]: no captures, not mutable); clang's messages */
Checked LambdaRules::static_lambda(const syntax::LambdaSpecifiers &specifiers,
                                   bool captures)
{
    Location at = context.location(specifiers.static_);
    if (!context.has(LanguageFeature::StaticCallOperator))
        context.extension_warning(at, "c++23-extensions",
                                  "static lambdas are a C++23 extension");
    if (captures)
        return context.ill_formed(at, "expr.prim.lambda",
                                  "a static lambda cannot have any captures");
    if (specifiers.mutable_)
        return context.ill_formed(at, "expr.prim.lambda",
                                  "lambda cannot be both mutable and static");
    return done;
}

/* [expr.prim.lambda.capture]/5: "If an identifier in a simple-capture
   appears as the declarator-id of a parameter of the lambda-declarator's
   parameter-declaration-clause, the program is ill-formed."; and of an
   init-capture (clang's too, CWG 2211), which no template parameter hides
   ([temp.local]/6) */
Checked LambdaRules::captures_not_shadowed(
    Closure closure, FunctionParameters list,
    const ScratchFrame<TemplateParameter> &parameters)
{
    /* (each capture's error is its own) */
    Failures shadowing;
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c)) {
        Capture capture = closure.capture(*c);
        Declaration named = capture.member;
        if (capture.kind.entity)
            named = *capture.kind.entity;
        if (capture.kind.object)
            continue;
        for (Parameter parameter : context.parameter_list(list)) {
            if (!parameter.name || !(*parameter.name == named.name()))
                continue;
            Failed failed = context.ill_formed(
                parameter.where, "expr.prim.lambda.capture",
                "a lambda parameter cannot shadow an explicitly captured "
                "entity");
            context.note(Declaration(capture.member).where(),
                         "variable '{}' is explicitly captured here",
                         named.name());
            return failed;
        }
        for (TemplateParameter parameter : parameters) {
            if (!parameter.name || !(*parameter.name == named.name()))
                continue;
            shadowing.add(context.ill_formed(
                Declaration(capture.member).where(), "temp.local",
                "declaration of '{}' shadows template parameter",
                named.name()));
            context.note(parameter.where, "template parameter is declared "
                                          "here");
        }
    }
    if (shadowing)
        return shadowing.failed();
    return done;
}

/* the name in `e` of a local variable that a default template argument's value
   would have to capture: one of class type, which is copied, or one whose
   value is no constant */
static Optional<Expression> captured_local(Expression e)
{
    if (e.kind() == ExpressionKind::Name) {
        auto variable = e.named().as_variable();
        if (variable && variable->scope().is_block() &&
            variable->storage_duration() == StorageDuration::Automatic &&
            (variable->type().as_class() || !variable->type().is_const()))
            return e;
        return none_value;
    }
    for (uint32_t i = 0; i < e.operand_count(); i++)
        if (auto name = captured_local(e.operand(i)))
            return name;
    return none_value;
}

/* [expr.prim.lambda]/2, [temp.constr.decl]/3: the default arguments and
   the constraints of a generic lambda's operator(), analysed in its
   parameters' scope */
Checked
LambdaRules::operator_constraints(LambdaExpression written, LambdaBody &lambda,
                                  const Placeholders &auto_,
                                  ScratchFrame<TemplateParameter> &parameters,
                                  const FunctionParameters &declared_parameters,
                                  TemplateConstraints &constraints)
{
    DeclarationRules declarations(context);
    TemplateParameterList list = written.template_parameter_list();
    if (list)
        if (Checked checked = TemplateParameterRules(declarations)
                                  .default_arguments(list, &parameters);
            !checked)
            return checked.failure();
    for (TemplateParameter parameter : parameters) {
        if (!parameter.default_value)
            continue;
        auto name =
            captured_local(context.expression(*parameter.default_value));
        if (!name)
            continue;
        /* [impl.clang]: it is captured (CWG2883 has it named without) */
        if (lambda.capture_default != CaptureDefault::None) {
            if (auto made = captured(name->where(), name->named(), lambda);
                !made)
                return made.failure();
            continue;
        }
        context.ill_formed(name->where(), "expr.prim.lambda.capture",
                           "variable '{}' cannot be implicitly captured in a "
                           "lambda with no capture-default specified",
                           name->named().name());
        context.note(name->named().where(), "'{}' declared here",
                     name->named().name());
        context.note(lambda.introducer, "lambda expression begins here");
    }
    if (list)
        if (Checked checked =
                ConstraintRules(declarations)
                    .head_constraints(list, written.requires_clause(),
                                      parameters, constraints);
            !checked)
            return checked.failure();
    LambdaDeclarator declared = written.lambda_declarator();
    /* (a type-constraint may name the parameters before it) */
    Scope region = context.scope();
    if (auto declarator =
            context.parameter_list(declared_parameters).declarator_scope())
        region = *declarator;
    {
        EnteredScope in(context, region);
        if (Checked checked =
                TemplateParameterRules(declarations)
                    .invented_constraints(auto_, parameters, constraints);
            !checked)
            return checked.failure();
    }
    if (declared && declared.requires_clause()) {
        /* [dcl.decl]/4: "The optional requires-clause ... shall be present
           only if the declarator declares a templated function" */
        if (parameters.empty() && !context.scope().is_templated())
            return context.ill_formed(declared.requires_clause(), "dcl.decl",
                                      "non-templated function cannot have a "
                                      "requires clause");
        /* (`this` is the enclosing function's, [expr.prim.lambda]/3) */
        auto trailing = [&] {
            EnteredScope in(context, region);
            return ConstraintRules(declarations)
                .clause_expression(syntax::requires_clause_expression(
                    declared.requires_clause()));
        }();
        if (!trailing)
            return trailing.failure();
        constraints.trailing = *trailing;
        if (Checked checked =
                ConstraintRules(declarations).conjoin(constraints, *trailing);
            !checked)
            return checked.failure();
    }
    return done;
}

/* [expr.prim.lambda.capture]/17: a pack captured implicitly: each of its
   elements, unless the body names it in no expansion: then the one element
   that an expansion around the lambda-expression is at (the first `written`
   captures are explicit) */
void LambdaRules::implicit_packs(Closure closure, Function call,
                                 uint32_t written)
{
    UnexpandedPacks named;
    if (auto body = call.body())
        unexpanded_packs(context, *body, named);
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c)) {
        Capture capture = closure.capture(*c);
        if (written > 0) {
            written--;
            continue;
        }
        if (!capture.kind.pack)
            continue;
        bool one = false;
        for (const UnexpandedPack &pack : named)
            one = one || (pack.variable &&
                          *pack.variable == Declaration(capture.member));
        if (!one)
            context.capture_expands(*c);
    }
}

/* the lambda-specifiers of `declared`, its exception specification and its
   attributes, into `specifiers`, `lambda` and `effects` */
Checked LambdaRules::declarator_specifiers(LambdaDeclarator declared,
                                           LambdaBody &lambda,
                                           syntax::LambdaSpecifiers &specifiers,
                                           AttributeEffects &effects)
{
    Closure closure = *lambda.closure.closure();
    lambda_specifiers(SyntaxRef(declared), &specifiers);
    if (specifiers.constexpr_ || specifiers.consteval_) {
        lambda.constexpr_ = true;
        context.closure_written_constexpr(closure);
    }
    lambda.mutable_ = static_cast<bool>(specifiers.mutable_);
    if (specifiers.throws) {
        FunctionParameters thrown;
        DeclarationRules rules(context);
        rules.dynamic_exceptions(specifiers.throws, thrown);
        if (Checked checked = rules.unexpected_exceptions(
                context.location(specifiers.throws), thrown);
            !checked)
            return checked;
    }
    if (specifiers.static_)
        if (Checked checked =
                static_lambda(specifiers, closure.has_lambda_capture());
            !checked)
            return checked;
    ScratchFrame<SyntaxElement> gnu(context.scratch);
    syntax::gnu_attribute_specifiers(SyntaxRef(declared), &gnu);
    /* (a seq of GNU's alone is one of those) */
    bool standard = true;
    for (SyntaxElement e : gnu) {
        standard = standard && !(e == declared.attribute_specifier_seq());
        if (Checked checked =
                attributes(context, e, AttributeSubject::Function, effects);
            !checked)
            return checked;
    }
    if (standard)
        return attributes(context, declared.attribute_specifier_seq(),
                          AttributeSubject::Type);
    return done;
}

/* [expr.prim.lambda.closure]/4: the implicit object parameter of `list`, the
   parameters of operator() (a static one's has no object) */
Checked
LambdaRules::object_parameter(LambdaExpression written, Closure closure,
                              const syntax::LambdaSpecifiers &specifiers,
                              FunctionParameters &list)
{
    /* P0847R7: `[](this auto self)` has its object as a parameter */
    ParameterList of_call = context.parameter_list(list);
    bool explicit_object =
        !of_call.empty() && (*of_call.begin()).explicit_object;
    if (explicit_object && closure.has_lambda_capture() &&
        !(*of_call.begin()).name)
        return context.not_yet(written, "expr.prim.lambda.closure",
                               "a lambda with captures and an unnamed "
                               "explicit object parameter");
    /* (what `this` is then depends on the parameter's constness) */
    if (explicit_object)
        for (Optional<CaptureIndex> at = closure.first_capture(); at;
             at = closure.next_capture(*at))
            if (Capture one = closure.capture(*at);
                one.kind.object && one.kind.by_copy)
                return context.not_yet(written, "expr.prim.lambda.closure",
                                       "a copy of *this in a lambda with an "
                                       "explicit object parameter");
    if (explicit_object && (specifiers.mutable_ || specifiers.static_))
        return context.ill_formed(written, "expr.prim.lambda.general",
                                  "a lambda with an explicit object parameter "
                                  "cannot be mutable or static");
    list.object_cv = {.const_ = !specifiers.mutable_ && !specifiers.static_ &&
                                !explicit_object};
    return done;
}

/* the function call operator of the closure type of `lambda`, or the template
   of a generic one's, declared: `lambda.call` */
void LambdaRules::declare_operator(
    LambdaBody &lambda, const ScratchFrame<TemplateParameter> &parameters,
    Type returns, const FunctionParameters &list, ConstexprKind constant,
    const TemplateConstraints &constraints)
{
    Closure closure = *lambda.closure.closure();
    Name name = Name::operator_of(PreprocessingOpOrPunc::LeftParenthesis);
    if (!parameters.empty()) {
        Template operators = context.declare_template(
            lambda.introducer, name, DeclarationKind::Function, parameters);
        lambda.call = context.declare_hidden_function(
            context.scope(), lambda.introducer, name, returns, list, constant);
        operators.constrain(context, constraints);
        context.redeclare_template(operators, parameters, true);
        operators.set_pattern(context, *lambda.call);
        context.closure_call_operator(closure, operators);
    } else {
        lambda.call = context.declare_function(lambda.introducer, name, returns,
                                               list, false, constant, false);
        /* (a templated function's, each instantiation's asked about) */
        if (constraints.trailing)
            (*lambda.call).constrain(context, *constraints.trailing);
        context.closure_call_operator(closure, *lambda.call);
    }
}

/* the parameters and exception specification of a lambda-declarator */
static Analysed<FunctionParameters>
lambda_parameters(DeclarationRules &declarations, LambdaDeclarator written,
                  FunctionParameters list, const AbbreviatedHead &generic)
{
    Context &context = declarations.context;
    /* [basic.scope.param]/1 */
    Scope region = context.parameter_region();
    EnteredScope in(context, region);
    /* [temp.res]/5.2.4: "parameter-declaration in a lambda-declarator" */
    Restore<bool> implied(context.typename_implied, true);
    DeclaratorPlace place;
    if (!generic.placeholders.empty())
        place.abbreviated = generic;
    auto parameters =
        declarations.parameter_clause(SyntaxRef(written), list, place);
    if (!parameters)
        return parameters;
    list = *parameters;
    /* (reported: the lambda-expression is analysed all the same) */
    (void)defaults_to_the_end(context, context.parameter_list(list));
    list.scope = region.index();
    if (!written.noexcept_specifier())
        return list;
    list.noexcept_written = true;
    SyntaxElement argument =
        syntax::noexcept_argument(written.noexcept_specifier());
    if (!argument) {
        list.non_throwing = true;
        return list;
    }
    auto found = declarations.exception_specification(argument);
    if (!found)
        return found.failure();
    list.non_throwing = found->non_throwing;
    if (found->state != ExceptionState::Known)
        list.exception = context.exception_specification(*found);
    return list;
}

Analysed<Expression> LambdaRules::expression(LambdaExpression written)
{
    Location at = context.location(written);
    AttributeEffects effects;
    effects.sizes_only = true;
    effects.of_lambda = true;
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Function, effects);
        !checked)
        return checked.failure();
    Optional<LambdaBody &> outer = context.active_lambda();
    Class closure_class =
        context.declare_closure(at, context.closure_function());
    Closure closure = *closure_class.closure();
    ClosureIndex inner = context.next_closure();
    LambdaBody lambda{.closure = closure_class,
                      .call = none_value,
                      .outer = outer,
                      .enclosing = context.enclosing_function(),
                      .introducer = at,
                      .in_template = context.in_template()};
    if (Checked checked = captures(written.lambda_introducer(), lambda);
        !checked)
        return checked.failure();
    context.closures_before(inner, closure);
    Restore<Optional<Class>> around(context.lambda_closure, closure_class);
    uint32_t explicit_captures = 0;
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c))
        explicit_captures++;

    LambdaDeclarator declared = written.lambda_declarator();
    syntax::LambdaSpecifiers specifiers;
    EnteredScope members(context, closure_class.members());
    DeclarationRules declarations(context);
    ScratchFrame<PlaceholderParameter> auto_(context.scratch);
    if (declared)
        TemplateParameterRules(declarations)
            .placeholder_parameters(SyntaxRef(declared), &auto_);
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (declared)
        if (Checked checked =
                declarator_specifiers(declared, lambda, specifiers, effects);
            !checked)
            return checked.failure();
    /* [expr.prim.lambda.closure]/3: "a generic lambda ... is a member
       function template ... whose template-parameter-list consists of the
       specified template-parameter-list, if any, to which is appended one
       invented type template-parameter for each occurrence of auto in the
       lambda's parameter-declaration-clause, in order of appearance" */
    if (Checked checked =
            TemplateParameterRules(declarations)
                .lambda_template_parameters(written.template_parameter_list(),
                                            auto_, &parameters);
        !checked)
        return checked.failure();
    bool generic = !parameters.empty();
    /* (a call operator that is a template's, or a template: its
       specializations spell their names from the lambda-declarator and
       from what the lambda is in) */
    if (lambda.in_template || generic) {
        keep_declared_syntax(context, at, written);
        if (lambda.enclosing)
            keep_pretty_function_name(context, *lambda.enclosing);
    } else {
        keep_names_around(context, closure_class);
    }
    if (outer)
        lambda.generic_depth = outer->generic_depth;
    if (generic)
        lambda.own_depth = parameters[0].position.depth;
    if (generic && !lambda.generic_depth)
        lambda.generic_depth = lambda.own_depth;
    Scope declared_in = context.scope();
    if (generic)
        declared_in = context.template_parameter_scope(parameters);
    EnteredScope operator_scope(context, declared_in);
    FunctionParameters list = context.parameters_start();
    Type returns = Type::placeholder();
    /* (a recovery point: the body is analysed all the same) */
    Checked trailing = done;
    Restore<Optional<LambdaBody &>> declarator_of(context.lambda_declarator,
                                                  context.lambda_declarator);
    /* ([temp.deduct]/8: a generic lambda's declaration is its call operator
       template's, whose types may be invalid with deduced arguments) */
    uint32_t obliged = context.obligations.size();
    if (declared) {
        Restore<bool> collecting(context.collecting_obligations,
                                 context.collecting_obligations || generic);
        /* (nor are its array bounds the declaration's around it) */
        Restore<bool> uncollected(context.vla.collecting,
                                  context.vla.collecting && !generic);
        /* (its noexcept-specifier) */
        lambda.in_specifiers = !specifiers.parameters;
        if (lambda.in_specifiers)
            context.lambda_declarator = lambda;
        auto clause = lambda_parameters(declarations, declared, list,
                                        {.clause = declared,
                                         .placeholders = auto_,
                                         .parameters = parameters});
        lambda.in_specifiers = false;
        if (!clause)
            return clause.failure();
        list = *clause;
        context.closures_before(inner, closure);
        if (Checked checked = captures_not_shadowed(closure, list, parameters);
            !checked)
            return checked.failure();
        context.lambda_declarator = lambda;
        if (declared.trailing_return_type()) {
            EnteredScope in(context,
                            *context.parameter_list(list).declarator_scope());
            context.unexpanded_in_lambda = false;
            auto type = declarations.type_id(
                declared.trailing_return_type().type_id(), true);
            if (type)
                if (Checked checked = expanded(
                        context, *type,
                        context.location(declared.trailing_return_type()),
                        "declaration type");
                    !checked)
                    type = checked.failure();
            if (type)
                returns = *type;
            else
                trailing = type.failure();
        }
    }
    if (Checked checked = object_parameter(written, closure, specifiers, list);
        !checked)
        return checked.failure();
    if (effects.diagnose_count)
        if (Checked checked = EnableIfRules(context).diagnoses(effects, list);
            !checked)
            return checked.failure();
    TemplateConstraints constraints;
    if (Checked checked = operator_constraints(written, lambda, auto_,
                                               parameters, list, constraints);
        !checked)
        return checked.failure();
    context.lambda_declarator = none_value;
    /* /3: "The function call operator ... is a constexpr function if either
       the corresponding lambda-expression's parameter-declaration-clause is
       followed by constexpr or consteval, or it satisfies the requirements
       for a constexpr function" (which its evaluation decides) */
    ConstexprKind constant = ConstexprKind::Constexpr;
    if (specifiers.consteval_)
        constant = ConstexprKind::Consteval;
    declare_operator(lambda, parameters, returns, list, constant, constraints);
    if (generic) {
        context.set_obligations(
            *lambda.closure.closure()->call_operator()->as_template(), obliged);
        context.obligations.truncate(obliged);
    }
    Function call = *lambda.call;
    call.mark_inline(context);
    /* [ext:clang_pragma_attribute]: apply_to=function is a lambda's
       operator() too */
    SymbolAttributes by_pragma;
    by_pragma.target = context.target_features(written, effects.symbol.target);
    by_pragma.coroutine_wrapper = effects.symbol.coroutine_wrapper;
    by_pragma.advice = effects.symbol.advice;
    call.add_symbol_attributes(context, by_pragma);
    if (specifiers.static_)
        call.mark_static_member(context);
    uint32_t packs = context.closure_pack_count();
    bool unexpanded_return = !trailing && context.unexpanded_in_lambda;
    context.unexpanded_in_lambda = false;
    if (Checked analysed =
            body(written.compound_statement(), lambda, returns, list);
        !analysed) {
        context.lambda_without_packs =
            context.unexpanded_in_lambda &&
            !names_packs_around(context, closure_class, packs);
        return analysed.failure();
    }
    if (!trailing) {
        context.lambda_without_packs =
            unexpanded_return &&
            !names_packs_around(context, closure_class, packs);
        return trailing.failure();
    }
    if (lambda.in_template) {
        implicit_packs(closure, call, explicit_captures);
        return new (context) LambdaNode(at, closure_class);
    }
    ClassCompletion(context).complete(closure_class);
    ScratchFrame<Expression> values(context.scratch);
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c))
        values.append(closure.capture(*c).initializer);
    return made(at, closure, values);
}

/* [ext:clang_blocks]: a block literal, analysed as a lambda-expression that
   captures by copy; its type is a pointer to block of its body's type */
Analysed<Expression> LambdaRules::block(ClangBlockLiteral written)
{
    Location at = context.location(written);
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Function);
        !checked)
        return checked.failure();
    Class closure_class =
        context.declare_closure(at, context.closure_function());
    Closure closure = *closure_class.closure();
    Optional<LambdaBody &> outer = context.active_lambda();
    LambdaBody lambda{.closure = closure_class,
                      .call = none_value,
                      .outer = outer,
                      .enclosing = context.enclosing_function(),
                      .introducer = at,
                      .capture_default = CaptureDefault::Copy,
                      .in_template = context.in_template()};
    if (outer)
        lambda.generic_depth = outer->generic_depth;
    Restore<Optional<Class>> around(context.lambda_closure, closure_class);
    EnteredScope members(context, closure_class.members());
    ScratchFrame<TemplateParameter> none(context.scratch);
    FunctionParameters list = context.parameters_start();
    if (LambdaDeclarator declared = written.lambda_declarator()) {
        AttributeEffects effects;
        syntax::LambdaSpecifiers specifiers;
        if (Checked checked =
                declarator_specifiers(declared, lambda, specifiers, effects);
            !checked)
            return checked.failure();
        DeclarationRules declarations(context);
        ScratchFrame<PlaceholderParameter> auto_(context.scratch);
        auto clause = lambda_parameters(
            declarations, declared, list,
            {.clause = declared, .placeholders = auto_, .parameters = none});
        if (!clause)
            return clause.failure();
        list = *clause;
    }
    list.object_cv = {.const_ = true};
    declare_operator(lambda, none, Type::placeholder(), list,
                     ConstexprKind::None, {});
    (*lambda.call).mark_inline(context);
    if (Checked analysed = body(written.compound_statement(), lambda,
                                Type::placeholder(), list);
        !analysed)
        return analysed.failure();
    if (lambda.in_template)
        return block_of(at, new (context) LambdaNode(at, closure_class));
    ClassCompletion(context).complete(closure_class);
    ScratchFrame<Expression> values(context.scratch);
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c))
        values.append(closure.capture(*c).initializer);
    return block_of(at, made(at, closure, values));
}

Expression LambdaRules::block_of(Location at, Expression closure)
{
    /* (a template's: known in the instantiation) */
    if (closure.kind() == ExpressionKind::Lambda)
        return new (context) BlockLiteralNode(at, closure, closure.type());
    Function call = *closure.type().as_class()->closure()->call_function();
    FunctionParameters parameters = call.declared_parameters();
    parameters.object_cv = {};
    return new (context)
        BlockLiteralNode(at, closure,
                         context.block_pointer_to(context.function_type(
                             call.return_type(), parameters)));
}

/* [temp.param], [dcl.spec.auto]/2: the parameters of a generic lambda's
   operator(): the written ones, then one invented for each auto of the
   parameter-declaration-clause */
Checked TemplateParameterRules::lambda_template_parameters(
    TemplateParameterList written,
    const ScratchFrame<PlaceholderParameter> &auto_,
    ScratchFrame<TemplateParameter> *parameters)
{
    if (written)
        for (syntax::TemplateParameter p : written.template_parameters()) {
            if (Checked checked = template_parameter(p, parameters); !checked)
                return checked.failure();
        }
    if (Checked distinct = parameters_distinct(*parameters); !distinct)
        return distinct.failure();
    return invented_parameters(auto_, parameters);
}

} // namespace cplusplus::sema2
