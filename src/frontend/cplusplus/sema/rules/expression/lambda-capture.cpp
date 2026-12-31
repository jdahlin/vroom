/*
 * lambda-capture.cpp: [expr.prim.lambda.capture] what a lambda-expression
 * captures, explicitly in its lambda-introducer or implicitly by a name in
 * its body, and what the names of enclosing entities in the body are.
 *
 * A captured entity is a non-static data member of the closure type.  The
 * members are made as they are met, the explicit ones first; one that a
 * nested lambda-expression captures is captured by each lambda-expression
 * between ([expr.prim.lambda.capture]/8).
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_class;
import :context;
import :rules_basic;
import :rules_initialization;
import :rules_template;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema
{

Optional<Capture> LambdaRules::find(Closure closure,
                                    Optional<Declaration> entity)
{
    Optional<Capture> found;
    for (Optional<CaptureIndex> at = closure.first_capture(); at;
         at = closure.next_capture(*at)) {
        Capture one = closure.capture(*at);
        if (one.kind.declared || one.kind.object != !entity)
            continue;
        if (!entity || *one.kind.entity == *entity)
            found = one;
    }
    return found;
}

/* [expr.prim.lambda.closure]/4: "This function call operator or operator
   template is declared const ... if and only if the lambda-expression's
   parameter-declaration-clause is not followed by mutable" */
Expression LambdaRules::closure_object(Context &context, Location at,
                                       const LambdaBody &lambda)
{
    /* P0847R7: of an operator() with an explicit object parameter, what that
       names, whose scope is around the body being analysed */
    if (lambda.call->has_explicit_object()) {
        Optional<Scope> parameters = context.scope();
        while (parameters &&
               !(parameters->kind() == ScopeKind::FunctionParameters &&
                 parameters->function() == lambda.call))
            parameters = parameters->enclosing();
        if (parameters && parameters->begin() != parameters->end())
            if (auto self = (*parameters->begin()).as_variable())
                return new (context) VariableName(at, *self);
    }
    Type object =
        context.qualified(Type::of_class(lambda.closure),
                          lambda.call->declared_parameters().object_cv);
    Expression pointer =
        new (context) ThisPointer(at, context.pointer_to(object));
    return new (context) Indirection(at, pointer, object);
}

Expression LambdaRules::member_of_closure(Location at, const LambdaBody &lambda,
                                          DataMember member)
{
    Expression object = closure_object(context, at, lambda);
    if (!object.type().is_dependent())
        return ExpressionRules(context).data_member_access(at, object, member,
                                                           false);
    /* (a template's explicit object parameter: whether a copy is const, each
       instantiation decides, and nothing else of the member) */
    Type type = context.dependent_type();
    if (auto reference = member.type().as_reference())
        type = reference->referred();
    if (auto object_held = find(*lambda.closure.closure(), none_value);
        object_held && object_held->member == member)
        type = member.type();
    return new (context) DataMemberAccess(at, object, member, type,
                                          ValueCategory::Lvalue, false);
}

/* [expr.prim.lambda.capture]/10: "The type of such a data member is the
   referenced type if the entity is a reference to an object, an lvalue
   reference to the referenced function type if the entity is a reference to
   a function, or the type of the corresponding captured entity otherwise.";
   /15: "the entities that are captured by copy are used to
   direct-initialize each corresponding non-static data member of the
   resulting closure object" */
Analysed<LambdaRules::Captured> LambdaRules::by_copy(Location at, Type declared,
                                                     Expression value,
                                                     bool in_template)
{
    Type type = declared;
    if (auto pattern = type.as_pack_expansion())
        type = *pattern;
    type = type.without_reference();
    if (type.as_function_type())
        return by_reference(at, value, in_template);
    /* (converted in each instantiation) */
    if (in_template)
        return Captured{.type = type, .value = value};
    if (Checked complete = TemplateRules(context).complete(type); !complete)
        return complete.failure();
    if (type.is_externref())
        return context.ill_formed(at, "impl.clang",
                                  "cannot capture WebAssembly reference");
    if (type.is_scalable())
        return context.ill_formed(at, "impl.clang",
                                  "by-copy capture of variable with "
                                  "sizeless type '{}'",
                                  type);
    if (!type.is_complete())
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "by-copy capture of variable with "
                                  "incomplete type '{}'",
                                  type);
    if (auto array = type.as_array()) {
        /* [ext:clang_vla]: clang's error */
        if (array->is_variable())
            return context.ill_formed(at, "ext:clang_vla",
                                      "variable-sized object may not be "
                                      "initialized");
        /* /15: "(For array members, the array elements are
           direct-initialized in increasing subscript order.)": the object's
           bytes copied */
        if (auto c = array->element().element_type().as_class();
            c && c->has_nontrivial_copy()) {
            InitializationRules copying(
                context,
                {.kind = InitializedEntity::Kind::Variable, .place = at});
            auto copied = copying.array_copied(at, type, value);
            if (!copied)
                return copied.failure();
            return Captured{.type = type, .value = *copied};
        }
        return Captured{.type = type, .value = value};
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    Analysed<Expression> initial = Failed{Failure::Diagnosed};
    if (auto c = type.as_class()) {
        ScratchFrame<Expression> arguments(context.scratch);
        arguments.append(value);
        initialization.direct = true;
        initial = initialization.construct({}, at, *c, arguments);
    } else {
        initial = initialization.copy_initialize(type, value);
    }
    if (!initial)
        return initial.failure();
    return Captured{.type = type, .value = *initial};
}

/* /12: "For each entity captured by reference, it is unspecified whether
   additional unnamed non-static data members are declared in the closure
   type.": here (as clang) a member of reference type */
Analysed<LambdaRules::Captured>
LambdaRules::by_reference(Location at, Expression value, bool in_template)
{
    if (auto array = value.type().as_array(); array && array->is_variable())
        return context.not_yet(at, "ext:clang_vla",
                               "a variable length array captured by "
                               "reference");
    Type type = context.reference_to(value.type(), true);
    if (in_template)
        return Captured{.type = type, .value = value};
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto initial = initialization.copy_initialize(type, value);
    if (!initial)
        return initial.failure();
    return Captured{.type = type, .value = *initial};
}

/* /10: the member that holds a captured entity, unnamed but for an
   init-capture's variable */
Analysed<DataMember> LambdaRules::add(Location at, Name name, Captured value,
                                      CaptureKind kind,
                                      const LambdaBody &lambda)
{
    if (kind.pack)
        value.type = context.pack_expansion(value.type);
    /* (one instantiated after its class was complete) */
    if (Type::of_class(lambda.closure).is_complete())
        return context.not_yet(at, "expr.prim.lambda.capture",
                               "an entity a generic lambda's instantiation "
                               "captures");
    /* [ext:gnu_attributes]: the member keeps the typedef-name's alignment
       of what it holds */
    Optional<AliasAlignment> alias = AliasAlignment{};
    if (!value.type.as_reference() && context.has_realigned(value.type))
        alias = expression_alias(context, value.value);
    if (!alias)
        return context.not_yet(at, "ext:gnu_attributes",
                               "a capture of an expression that may be of a "
                               "typedef-name of another alignment");
    Optional<DataMember> member;
    {
        EnteredScope members(context, lambda.closure.members());
        member = context.declare_data_member(at, name, value.type, false);
    }
    if (alias->bytes) {
        SymbolAttributes asked;
        asked.alias_alignment = alias->bytes;
        member->add_symbol_attributes(context, asked);
    }
    context.add_capture(
        *lambda.closure.closure(),
        {.kind = kind, .member = *member, .initializer = value.value});
    return *member;
}

Analysed<Expression> LambdaRules::outside(Location at, Declaration entity,
                                          const LambdaBody &lambda)
{
    if (lambda.outer)
        return captured(at, entity, *lambda.outer);
    return new (context) VariableName(at, *entity.as_variable());
}

/* the type an entity is declared of */
Type LambdaRules::declared_type(Declaration entity)
{
    if (auto variable = entity.as_variable())
        return variable->type();
    return entity.as_data_member()->type();
}

/* `entity` as named in the body of `lambda`: its own, or the member that
   captures it, now if it is not captured yet */
Analysed<Expression> LambdaRules::captured(Location at, Declaration entity,
                                           LambdaBody &lambda)
{
    Declaration closure = lambda.closure;
    if (auto member = entity.as_data_member();
        member && *entity.scope().owner() == closure)
        return member_of_closure(at, lambda, *member);
    /* (declared in the body: after the closure type) */
    if (auto variable = entity.as_variable();
        variable && closure.index().precedes(entity.index()))
        return new (context) VariableName(at, *variable);
    if (auto earlier = find(*lambda.closure.closure(), entity))
        return member_of_closure(at, lambda, earlier->member);
    /* (the instantiation of a generic lambda's body, whose closure type is
       complete) */
    if (lambda.capture_default != CaptureDefault::None &&
        Type::of_class(lambda.closure).is_complete())
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "reference to local variable '{}' declared "
                                  "in enclosing function",
                                  entity.name());
    /* [expr.prim.lambda.capture]/8: "if the entity is not explicitly
       captured and there is no capture-default, the program is
       ill-formed" (as clang puts it) */
    if (lambda.capture_default == CaptureDefault::None) {
        Failed failed = context.ill_formed(
            at, "expr.prim.lambda.capture",
            "variable '{}' cannot be implicitly captured in a lambda with no "
            "capture-default specified",
            entity.name());
        context.note(entity.where(), "'{}' declared here", entity.name());
        context.note(lambda.introducer, "lambda expression begins here");
        /* (the body goes on) */
        if (auto variable = entity.as_variable();
            variable && !context.is_trapping())
            return new (context) VariableName(at, *variable);
        return failed;
    }
    auto value = outside(at, entity, lambda);
    if (!value)
        return value.failure();
    bool copied = lambda.capture_default == CaptureDefault::Copy;
    Analysed<Captured> held = Failed{Failure::Diagnosed};
    /* /15: initialized "when the lambda-expression is evaluated": where that
       is, also from a generic lambda's body, which is a template's */
    {
        EnteredScope evaluated(context, closure.scope());
        if (copied)
            held =
                by_copy(at, declared_type(entity), *value, lambda.in_template);
        else
            held = by_reference(at, *value, lambda.in_template);
    }
    if (!held)
        return held.failure();
    auto member = add(at, Name(0), *held,
                      CaptureKind{.entity = entity,
                                  .by_copy = copied,
                                  .pack = names_pack(entity)},
                      lambda);
    if (!member)
        return member.failure();
    return member_of_closure(at, lambda, *member);
}

/* [basic.def.odr]/4: the name of a reference usable in constant expressions
   is no odr-use of it: it is the object or function it refers to, of static
   storage duration */
Optional<Variable> LambdaRules::static_referent(Variable reference)
{
    auto type = reference.type().as_reference();
    auto initializer = reference.initializer();
    if (!type || !initializer)
        return none_value;
    /* (a template's, of the type referred to: bound to it in each
       instantiation) */
    if (initializer->kind() == ExpressionKind::Dependent &&
        initializer->dependent_form() == DependentForm::Initialize)
        for (Expression bound : initializer->operands())
            if (bound.type() == type->referred())
                initializer = bound;
    /* (int &&r = static_cast<int &&>(x)) */
    while (initializer->kind() == ExpressionKind::Conversion &&
           !initializer->is_prvalue() &&
           initializer->conversion() == ConversionKind::Identity)
        initializer = initializer->operand();
    if (initializer->kind() != ExpressionKind::Name)
        return none_value;
    auto object = initializer->named().as_variable();
    if (object && !object->type().as_reference() &&
        object->storage_duration() == StorageDuration::Static)
        return object;
    return none_value;
}

/* [expr.const]/3: "A variable is usable in constant expressions after its
   initializing declaration is encountered if it is a constexpr variable, or
   it is a constant-initialized variable of reference type or of
   const-qualified integral or enumeration type" */
bool LambdaRules::usable_in_constants(Variable variable, Location at)
{
    if (variable.is_constexpr())
        return true;
    Type type = variable.type();
    if (!type.is_const() || type.is_volatile() || !variable.initializer() ||
        !(type.is_integral() || type.is_enumeration()))
        return false;
    /* (known in each instantiation, which captures it if it is none) */
    if (variable.initializer()->is_type_dependent() ||
        variable.initializer()->is_value_dependent())
        return true;
    Expression name = new (context) VariableName(at, variable);
    auto value = InitializationRules(context).constant_value(
        new (context) LvalueToRvalue(name));
    return value && *value;
}

/* [expr.prim.id.unqual]/2: whether "the type of a class member access
   expression naming the non-static data member that would be declared for
   such a capture in the closure object of the innermost such intervening
   lambda-expression", one that captures `entity` by copy, is const */
bool LambdaRules::const_copy(Declaration entity, LambdaBody &innermost)
{
    for (Optional<LambdaBody &> lambda = innermost; lambda;
         lambda = lambda->outer) {
        Declaration closure = lambda->closure;
        if (closure.index().precedes(entity.index()))
            return false;
        bool copied = lambda->capture_default == CaptureDefault::Copy;
        if (auto earlier = find(*lambda->closure.closure(), entity))
            copied = earlier->kind.by_copy;
        /* (its operator() is not declared before its lambda-declarator is
           analysed) */
        if (copied && !lambda->call)
            return !lambda->mutable_;
        if (copied)
            return lambda->call->object_qualifiers().const_;
    }
    return false;
}

/* whether `member`, a closure type's, is named in its lambda-expression's
   head: none of the bodies being analysed, `lambda` the innermost, is its */
static bool in_head(DataMember member, Optional<Context::LambdaBody &> lambda)
{
    Declaration closure = *Declaration(member).scope().owner();
    bool head = true;
    for (; lambda; lambda = lambda->outer)
        head = head && !(Declaration(lambda->closure) == closure);
    return head;
}

/* the lambda-expression whose lambda-declarator a name is in, not in the body
   of another one there */
static Optional<Context::LambdaBody &> declarator_around(Context &context)
{
    auto declarator = context.lambda_declarator;
    auto body = context.active_lambda();
    if (declarator && body &&
        !Declaration(body->closure)
             .index()
             .precedes(Declaration(declarator->closure).index()))
        return none_value;
    return declarator;
}

Analysed<Expression> LambdaRules::named(Location at, Declaration entity)
{
    auto variable = entity.as_variable();
    if (variable)
        context.reference(*variable);
    /* (an array whose initializer was in error has no bound) */
    if (variable && variable->type().as_array() &&
        !variable->type().as_array()->is_variable() &&
        !variable->type().as_array()->has_bound())
        if (context.refused(entity.scope(), entity.name()))
            return Failed{Failure::Diagnosed};
    auto lambda = context.active_lambda();
    bool own =
        !lambda ||
        (variable &&
         (variable->storage_duration() != StorageDuration::Automatic ||
          Declaration(lambda->closure).index().precedes(entity.index())));
    /* [expr.prim.id.unqual]/2: "naming it from outside of an unevaluated
       operand" alone captures the entity */
    Optional<Context::LambdaBody &> innermost;
    if (!own)
        innermost = lambda;
    if (auto declarator = declarator_around(context);
        declarator && variable &&
        variable->storage_duration() == StorageDuration::Automatic &&
        (!declarator->in_specifiers || context.parenthesized_decltype))
        innermost = declarator;
    /* (P0847R7: the member of what an explicit object parameter is; a captured
       reference's own type is what decltype without parentheses is of) */
    if (variable && innermost && context.within.unevaluated > 0 &&
        innermost->call && innermost->call->has_explicit_object() &&
        (!variable->type().as_reference() || context.parenthesized_decltype))
        if (auto earlier = find(*innermost->closure.closure(), entity);
            earlier && earlier->kind.by_copy)
            return member_of_closure(at, *innermost, earlier->member);
    if (variable && innermost && context.within.unevaluated > 0 &&
        const_copy(entity, *innermost))
        return new (context)
            VariableName(at, *variable,
                         VariableName::referred(variable->type())
                             .qualified(CvQualifiers{.const_ = true}));
    if (variable && (own || context.within.unevaluated > 0))
        return new (context) VariableName(at, *variable);
    /* (an init-capture outside its lambda-expression's body: in its
       lambda-declarator) */
    if (auto member = entity.as_data_member();
        member && in_head(*member, lambda) && context.within.unevaluated > 0 &&
        context.lambda_closure &&
        context.lambda_closure->members() == entity.scope()) {
        Type object = Type::of_class(*context.lambda_closure);
        if (auto declarator = declarator_around(context);
            declarator && !declarator->mutable_)
            object = context.qualified(object, CvQualifiers{.const_ = true});
        Expression pointer =
            new (context) ThisPointer(at, context.pointer_to(object));
        return ExpressionRules(context).data_member_access(
            at, new (context) Indirection(at, pointer, object), *member, false);
    }
    if (!lambda)
        return context.not_yet(at, "expr.prim.lambda.capture",
                               "an init-capture named in its "
                               "lambda-declarator");
    if (variable)
        if (auto object = static_referent(*variable))
            return new (context) VariableName(at, *object);
    /* (of a dependent type, it may be such a reference: each instantiation's to
       refuse) */
    if (variable && variable->type().is_dependent() &&
        variable->initializer() && lambda->in_template &&
        lambda->capture_default == CaptureDefault::None &&
        !find(*lambda->closure.closure(), entity))
        return new (context) VariableName(at, *variable);
    /* [basic.def.odr]/4: the name of a variable usable in constant
       expressions is no odr-use where the lvalue-to-rvalue conversion is
       applied to it: known once the body is analysed */
    if (variable && usable_in_constants(*variable, at)) {
        Expression name = new (context) VariableName(at, *variable);
        context.constant_names.append({.name = name});
        return name;
    }
    return captured(at, entity, *lambda);
}

/* [impl.clang]: the lambda-expression that captures `entity`, named in
   `lambda`'s body in a dependent full-expression: the outermost one, when no
   template is around it and each lambda-expression between can capture it */
Optional<LambdaRules::LambdaBody &>
LambdaRules::capture_ready(Declaration entity, LambdaBody &lambda)
{
    for (Optional<LambdaBody &> in = lambda; in; in = in->outer) {
        Declaration closure = in->closure;
        if (closure.index().precedes(entity.index()))
            return none_value;
        if (in->capture_default == CaptureDefault::None &&
            !find(*in->closure.closure(), entity))
            return none_value;
        if (in->outer)
            continue;
        if (in->in_template)
            return none_value;
        return in;
    }
    return none_value;
}

/* ... each instantiation of a generic lambda-expression between captures it,
   as one that no template is around then */
void LambdaRules::left_to_instantiation(Location at, Declaration entity,
                                        LambdaBody &lambda)
{
    for (Optional<LambdaBody &> in = lambda; in; in = in->outer) {
        Declaration closure = in->closure;
        if (closure.index().precedes(entity.index()) ||
            (in->capture_default == CaptureDefault::None &&
             !find(*in->closure.closure(), entity)))
            return;
        if ((in->outer || in->in_template) &&
            in->closure.closure()->is_generic())
            context.instantiated_captures.append(
                {.closure = in->closure, .entity = entity, .at = at});
    }
}

/* whether `lambda` has captured `entity`, or can */
bool LambdaRules::can_capture(Declaration entity, LambdaBody &lambda)
{
    for (Optional<LambdaBody &> in = lambda; in; in = in->outer) {
        Declaration closure = in->closure;
        if (closure.index().precedes(entity.index()) ||
            find(*in->closure.closure(), entity))
            return true;
        if (in->capture_default == CaptureDefault::None ||
            Type::of_class(in->closure).is_complete())
            return false;
    }
    return true;
}

/* what the pattern `from` of `lambda`, a generic lambda-expression, left to
   its instantiation: the variables it captures if it can, and the calls that
   the arguments of the templates around it resolve, not its own: `this` is
   captured, or cannot be, where the closure type is made (as clang, whose
   instantiation makes the whole body).  `made` is its call operator */
Checked LambdaRules::instantiated_captures(Closure from,
                                           const LambdaBody &lambda,
                                           Function made,
                                           Substitution &substitution,
                                           bool dependent)
{
    /* (some may be added) */
    uint32_t count = context.instantiated_captures.size();
    for (uint32_t i = 0; i < count; i++) {
        Context::InstantiatedCapture left = context.instantiated_captures[i];
        if (!(left.closure == from.type()))
            continue;
        LambdaBody inside = lambda;
        inside.call = made;
        if (left.call) {
            Restore<Optional<LambdaBody &>> body(context.lambda_body, inside);
            FunctionScope scope(context, made.return_type(), made.parameters(),
                                made);
            auto call = substitution.expression(*left.call);
            if (!call)
                return call.failure();
            if (dependent && call->is_type_dependent())
                context.instantiated_captures.append(
                    {.closure = lambda.closure, .call = *call, .at = left.at});
            continue;
        }
        Declaration entity = *left.entity;
        if (auto instance = substitution.renamed(entity))
            entity = *instance;
        else if (auto local =
                     substitution.enclosing_instance(*entity.as_variable()))
            entity = *local;
        if (dependent) {
            context.instantiated_captures.append(
                {.closure = lambda.closure, .entity = entity, .at = left.at});
            continue;
        }
        if (!can_capture(entity, inside))
            continue;
        if (auto as = captured(left.at, entity, inside); !as)
            return as.failure();
    }
    return done;
}

/* the names in `lambda`'s body, its expressions from `body_start` on, of
   enclosing variables usable in constant expressions: each captures its
   variable unless the lvalue-to-rvalue conversion is applied to it, or to a
   member of it */
Checked LambdaRules::constant_names_captured(LambdaBody &lambda,
                                             ExpressionIndex body_start)
{
    if (context.constant_names.size() == lambda.constants)
        return done;
    context.find_value_reads(body_start, lambda.constants);
    context.find_dependent_names(body_start, lambda.constants);
    Failures failures;
    for (uint32_t i = lambda.constants; i < context.constant_names.size();
         i++) {
        Context::ConstantName constant = context.constant_names[i];
        Expression name = constant.name;
        /* [expr.prim.lambda.capture]/7.3: named in a full-expression that
           depends on a generic lambda's parameter, it is captured by the
           outermost lambda-expression, if all can capture it; else each
           instantiation decides */
        if (constant.dependent) {
            left_to_instantiation(name.where(), name.named(), lambda);
            auto outermost = capture_ready(name.named(), lambda);
            if (!outermost)
                continue;
            auto as = captured(name.where(), name.named(), *outermost);
            failures.add(as);
            if (as && !outermost->outer &&
                Declaration(outermost->closure) == Declaration(lambda.closure))
                context.name_captured(name, *as);
            continue;
        }
        if (constant.value_read &&
            usable_in_constants(*name.named().as_variable(), name.where()))
            continue;
        auto as = captured(name.where(), name.named(), lambda);
        failures.add(as);
        if (as)
            context.name_captured(name, *as);
        else if (context.is_trapping())
            break;
    }
    context.constant_names.truncate(lambda.constants);
    if (failures)
        return failures.failed();
    return done;
}

/* [expr.prim.this]: `this` of the function the lambda-expressions are in,
   as `lambda` is evaluated */
Analysed<Optional<Expression>>
LambdaRules::this_outside(Location at, Optional<LambdaBody &> outer,
                          Optional<Function> enclosing)
{
    if (outer)
        return captured_this(at, *outer);
    if (ExpressionRules(context).this_in_default_argument())
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "lambda expression in default argument "
                                  "cannot capture any entity");
    Optional<Class> class_ = context.enclosing_initializer_class();
    if (auto lambda = context.active_lambda()) {
        while (lambda->outer)
            lambda = lambda->outer;
        if (lambda->initializer_class)
            class_ = lambda->initializer_class;
    }
    CvQualifiers cv;
    if (enclosing) {
        class_ = enclosing->object_class();
        cv = enclosing->object_qualifiers();
    }
    if (!class_)
        return Optional<Expression>();
    Type object = Type::of_class(*class_).qualified(cv);
    return Optional<Expression>(
        new (context) ThisPointer(at, context.pointer_to(object)));
}

/* /13: "If a lambda-expression captures *this by copy, any ... this in the
   compound-statement ... refers to the closure type's non-static data
   member" */
Analysed<Optional<Expression>> LambdaRules::captured_this(Location at,
                                                          LambdaBody &lambda)
{
    auto earlier = find(*lambda.closure.closure(), none_value);
    if (!earlier) {
        auto value = this_outside(at, lambda.outer, lambda.enclosing);
        if (!value || !*value)
            return value;
        /* (not captured, which member_function_call sees) */
        if (context.within.unevaluated > 0)
            return Optional<Expression>(new (context)
                                            ThisPointer(at, (*value)->type()));
        if (lambda.capture_default == CaptureDefault::None ||
            Type::of_class(lambda.closure).is_complete()) {
            Failed failed =
                context.ill_formed(at, "expr.prim.lambda.capture",
                                   "'this' cannot be implicitly captured in "
                                   "this context");
            context.note(lambda.introducer, "lambda expression begins here");
            return failed;
        }
        /* /7: with = too, the object is captured by reference */
        auto member = add(at, Name(0),
                          Captured{.type = (*value)->type(), .value = **value},
                          CaptureKind{.object = true}, lambda);
        if (!member)
            return member.failure();
        earlier = find(*lambda.closure.closure(), none_value);
    }
    Expression held = member_of_closure(at, lambda, earlier->member);
    if (earlier->kind.by_copy)
        return Optional<Expression>(new (context) AddressOf(at, held));
    return Optional<Expression>(new (context) LvalueToRvalue(held));
}

/* whether `e` names a variable declared after `closure`: its parameter, or
   one of its body */
static bool names_local_of(Expression e, Class closure)
{
    if (e.kind() == ExpressionKind::Name && e.named().as_variable() &&
        Declaration(closure).index().precedes(e.named().index()))
        return true;
    bool names = false;
    for (Expression operand : e.operands())
        names = names || names_local_of(operand, closure);
    return names;
}

/* [expr.prim.lambda.capture]/7.3: what a potentially-evaluated expression
   names, "where the enclosing full-expression depends on a generic lambda
   parameter", is captured where the lambda-expression is written; here the
   object of a call that the instantiation resolves ([expr.prim.this], as
   clang for any non-static member among the candidates) */
Checked
LambdaRules::dependent_member_call(Location at, const LookupResult &found,
                                   Expression call,
                                   const ScratchFrame<Expression> &arguments,
                                   CheckedSpan<const TemplateArgument> given)
{
    auto lambda = context.active_lambda();
    if (!lambda || context.within.unevaluated > 0 ||
        !names_non_static_member(found) ||
        !ExpressionRules(context).implies_object(*found.first()))
        return done;
    /* (whatever the instantiation chooses is called on the object) */
    if (!names_static_member(found)) {
        if (auto captured = captured_this(at, *lambda); !captured)
            return captured.failure();
        return done;
    }
    if (!lambda->generic_depth)
        return done;
    /* (of an enclosing template's parameter alone: each instantiation
       decides) */
    UnexpandedPacks named;
    named.every = true;
    named.types = true;
    for (Expression argument : arguments)
        unexpanded_packs(context, argument, named);
    for (TemplateArgument argument : given)
        unexpanded_packs(context, argument, named);
    bool depends = false;
    uint32_t deepest = 0;
    for (const UnexpandedPack &one : named) {
        if (!one.parameter)
            continue;
        depends = depends || one.parameter->depth >= *lambda->generic_depth;
        deepest = std::max<uint32_t>(deepest, one.parameter->depth);
    }
    /* (each generic lambda-expression around that is instantiated once the
       call can be resolved) */
    bool resolved = false;
    for (Optional<LambdaBody &> in = lambda; in; in = in->outer) {
        if (!in->own_depth || *in->own_depth <= deepest ||
            (!in->outer && !in->in_template))
            continue;
        bool local = false;
        for (Expression argument : arguments)
            local = local || names_local_of(argument, in->closure);
        if (local)
            continue;
        context.instantiated_captures.append(
            {.closure = in->closure, .call = call, .at = at});
        resolved = true;
    }
    /* (without a capture-default, the instantiation's error) */
    for (Optional<LambdaBody &> in = lambda; in; in = in->outer) {
        if (find(*in->closure.closure(), none_value))
            break;
        if (in->capture_default == CaptureDefault::None)
            return done;
    }
    if (!depends && resolved)
        return done;
    /* (dependent on an enclosing template alone: clang captures as the
       instantiation chooses) */
    if (!depends)
        return context.not_yet(at, "expr.prim.lambda.capture",
                               "a generic lambda's call of static and "
                               "non-static members that an enclosing "
                               "template decides");
    if (auto captured = captured_this(at, *lambda); !captured)
        return captured.failure();
    return done;
}

Analysed<Optional<Expression>> LambdaRules::this_pointer(Location at)
{
    return this_outside(at, context.active_lambda(),
                        context.enclosing_function());
}

/* /5: "An identifier in a simple-capture"; /4: "The identifier in a
   simple-capture is looked up using the usual rules for unqualified name
   lookup; each such lookup shall find a local entity." */
Checked LambdaRules::explicit_capture(const syntax::CaptureParts &parts,
                                      LambdaBody &lambda)
{
    Name name = context.name(parts.identifier);
    Location at = context.location(parts.identifier);
    auto found = NameLookup(context).unqualified(name, parts.identifier);
    if (!found)
        return found.failure();
    if (found->empty())
        return ExpressionRules(context).undeclared(parts.identifier, name);
    Declaration entity = *found->first();
    auto variable = entity.as_variable();
    if (variable)
        context.reference(*variable);
    /* (an enclosing lambda-expression's init-capture) */
    auto member = entity.as_data_member();
    bool enclosing_capture = member && entity.scope().owner()->as_class() &&
                             entity.scope().owner()->as_class()->is_closure();
    if (!variable && !enclosing_capture)
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "'{}' in capture list does not name a "
                                  "variable",
                                  name);
    if (variable && variable->storage_duration() != StorageDuration::Automatic)
        return context.ill_formed(
            at, "expr.prim.lambda.capture",
            "'{}' cannot be captured because it does not have automatic "
            "storage duration",
            name);
    /* /9: "a lambda-expression appearing in a default argument cannot
       implicitly or explicitly capture any local entity" */
    if (variable && !lambda.outer &&
        LocalClassRules(context).outside_default_argument(*variable))
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "lambda expression in default argument "
                                  "cannot capture any entity");
    /* /17: "A simple-capture followed by an ellipsis is a pack expansion" */
    bool pack = names_pack(entity);
    if (parts.ellipsis && !pack)
        return context.ill_formed(parts.ellipsis, "temp.variadic",
                                  "pack expansion does not contain any "
                                  "unexpanded parameter packs");
    if (find(*lambda.closure.closure(), entity))
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "'{}' can appear only once in a capture "
                                  "list",
                                  name);
    auto value = outside(at, entity, lambda);
    if (!value)
        return value.failure();
    if (!parts.ellipsis)
        left_to_expansion(context, *lambda.closure.closure(), *value);
    Analysed<Captured> held = Failed{Failure::Diagnosed};
    if (parts.reference)
        held = by_reference(at, *value, lambda.in_template);
    else
        held = by_copy(at, declared_type(entity), *value, lambda.in_template);
    if (!held)
        return held.failure();
    auto added =
        add(at, Name(0), *held,
            CaptureKind{.entity = entity,
                        .by_copy = !parts.reference,
                        .pack = pack,
                        .expansion = static_cast<bool>(parts.ellipsis)},
            lambda);
    if (!added)
        return added.failure();
    return done;
}

Analysed<LambdaRules::Captured> LambdaRules::initialized(Location at, Type type,
                                                         Expression value,
                                                         bool directly)
{
    if (Checked complete = TemplateRules(context).complete(type); !complete)
        return complete.failure();
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto initial = initialization.initialize_deduced(type, value, directly);
    if (!initial)
        return initial.failure();
    return Captured{.type = type, .value = *initial};
}

/* /6: "An init-capture without ellipsis behaves as if it declares and
   explicitly captures a variable of the form "auto init-capture ;" whose
   declarative region is the lambda-expression's compound-statement" */
Checked LambdaRules::init_capture(const syntax::CaptureParts &parts,
                                  LambdaBody &lambda)
{
    Name name = context.name(parts.identifier);
    Location at = context.location(parts.identifier);
    /* (P2169R4: _ may be captured again) */
    auto earlier = lambda.closure.members().find(name);
    if (earlier && !NameLookup::placeholder_again(context, name, at, *earlier))
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "'{}' can appear only once in a capture "
                                  "list",
                                  name);
    /* (clang's words, and what it takes it for) */
    if (parts.misplaced)
        (void)context.ill_formed(parts.ellipsis, "expr.prim.lambda.capture",
                                 "ellipsis in pack init-capture must appear "
                                 "before the name of the capture");
    DeclarationRules declarations(context);
    auto initial = PlaceholderRules(context).placeholder_initializer(
        parts.identifier, parts.identifier, parts.initializer);
    if (!initial)
        return initial.failure();
    /* /17: "An init-capture with an ellipsis is a pack expansion that
       introduces an init-capture pack ([temp.variadic]) whose declarative
       region is the lambda-expression's compound-statement." */
    bool pack = static_cast<bool>(parts.ellipsis);
    if (pack && !has_unexpanded_pack(context, *initial))
        return context.ill_formed(parts.ellipsis, "temp.variadic",
                                  "pack expansion does not contain any "
                                  "unexpanded parameter packs");
    if (!pack)
        left_to_expansion(context, *lambda.closure.closure(), *initial);
    Type declared = Type::placeholder();
    if (parts.reference)
        declared = context.reference_to(declared, true);
    auto deduced =
        PlaceholderRules(context).deduced_type(at, name, declared, *initial);
    if (!deduced)
        return deduced.failure();
    Captured held{.type = deduced->completed, .value = *initial};
    bool directly = InitializationRules::is_direct(parts.initializer);
    if (!lambda.in_template) {
        auto value = initialized(at, held.type, held.value, directly);
        if (!value)
            return value.failure();
        held = *value;
    }
    auto added = add(at, name, held,
                     CaptureKind{.by_copy = !parts.reference,
                                 .declared = true,
                                 .directly = directly,
                                 .pack = pack,
                                 .expansion = pack},
                     lambda);
    if (!added)
        return added.failure();
    return done;
}

/* /2, /10: this, or *this */
Checked LambdaRules::explicit_this(const syntax::CaptureParts &parts,
                                   LambdaBody &lambda)
{
    Location at = context.location(parts.written);
    if (find(*lambda.closure.closure(), none_value))
        return context.ill_formed(at, "expr.prim.lambda.capture",
                                  "'this' can appear only once in a capture "
                                  "list");
    auto value = this_outside(at, lambda.outer, lambda.enclosing);
    if (!value)
        return value.failure();
    if (!*value)
        return context.ill_formed(at, "expr.prim.this",
                                  "'this' cannot be captured in this context");
    Captured held{.type = (*value)->type(), .value = **value};
    if (parts.star) {
        Type object = held.type.as_pointer()->pointee();
        Expression designated =
            new (context) Indirection(at, held.value, object);
        /* (the object's class is a class template's own in a template) */
        auto copied = by_copy(at, object, designated, lambda.in_template);
        if (!copied)
            return copied.failure();
        held = *copied;
    }
    auto added =
        add(at, Name(0), held,
            CaptureKind{.by_copy = parts.star, .object = true}, lambda);
    if (!added)
        return added.failure();
    return done;
}

Checked LambdaRules::captures(LambdaIntroducer written, LambdaBody &lambda)
{
    ScratchFrame<syntax::CaptureParts> list(context.scratch);
    SyntaxElement capture_default =
        syntax::lambda_captures(SyntaxRef(written), &list);
    /* /3: "A lambda-expression shall not have a capture-default or
       simple-capture in its lambda-introducer unless its innermost
       enclosing scope is a block scope or it appears within a default
       member initializer and its innermost enclosing scope is the
       corresponding class scope" */
    bool local = lambda.outer || lambda.enclosing ||
                 context.enclosing_return_type() ||
                 context.enclosing_initializer_class() ||
                 /* [impl.clang] */
                 context.in_member_declarator;
    if (capture_default && !local)
        return context.ill_formed(capture_default, "expr.prim.lambda.capture",
                                  "non-local lambda expression cannot have a "
                                  "capture-default");
    if (capture_default)
        lambda.capture_default = CaptureDefault::Copy;
    if (capture_default.is(PreprocessingOpOrPunc::Ampersand))
        lambda.capture_default = CaptureDefault::Reference;
    if (capture_default || !list.empty())
        context.closure_written_captures(*lambda.closure.closure(),
                                         lambda.capture_default);
    /* (a simple-capture without a block around names no variable of automatic
       storage duration, but a requires-expression's parameter: [impl.clang]
       takes that) */
    /* each capture is read whatever another's was; the body is not after a
       failed one, whose names it would miss */
    Failures failures;
    for (syntax::CaptureParts parts : list) {
        if (failures && context.is_trapping())
            break;
        if (parts.initializer) {
            failures.add(init_capture(parts, lambda));
            continue;
        }
        /* /2: "If a lambda-capture includes a capture-default that is &, no
           identifier in a simple-capture of that lambda-capture shall be
           preceded by &.  If a lambda-capture includes a capture-default
           that is =, each simple-capture of that lambda-capture shall be of
           the form "& identifier ...opt", "this", or "* this"." */
        if (lambda.capture_default == CaptureDefault::Reference &&
            parts.reference) {
            failures.add(context.ill_formed(
                parts.identifier, "expr.prim.lambda.capture",
                "'&' cannot precede a capture when the capture default is "
                "'&'"));
            continue;
        }
        if (lambda.capture_default == CaptureDefault::Copy &&
            !parts.reference && !parts.this_) {
            failures.add(context.ill_formed(
                parts.identifier, "expr.prim.lambda.capture",
                "'&' must precede a capture when the capture default is '='"));
            continue;
        }
        Checked checked = done;
        if (parts.this_)
            checked = explicit_this(parts, lambda);
        else
            checked = explicit_capture(parts, lambda);
        failures.add(checked);
    }
    if (failures)
        return failures.failed();
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
