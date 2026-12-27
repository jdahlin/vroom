/*
 * try-block.cpp: [except.pre] Preamble, and [except.handle].
 *
 *     try-block:
 *         try compound-statement handler-seq
 *
 *     function-try-block:
 *         try ctor-initializer_opt compound-statement handler-seq
 *
 *     handler:
 *         catch ( exception-declaration ) compound-statement
 *
 *     exception-declaration:
 *         attribute-specifier-seq_opt type-specifier-seq declarator
 *         attribute-specifier-seq_opt type-specifier-seq abstract-declarator_opt
 *         ...
 *
 * Ported from the old analysis's sema/exception/try-block.cpp.
 */
#include "../template/unexpanded-packs.h"
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../class/access.h"
#include "../declaration/attributes.h"
#include "../declaration/declarations.h"
#include "../expression/constant-expression.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

Checked exceptions_available(Context &context, Location at, const char *keyword)
{
    if (context.exceptions() || context.in_template() ||
        context.in_system_header(at))
        return done;
    Diagnostics::Reported reported(context);
    return context.ill_formed(
        at, "except.pre", "cannot use '{}' with exceptions disabled", keyword);
}

Analysed<Statement> StatementRules::try_block(TryBlock written)
{
    Optional<Statement> body;
    {
        auto analysed = compound_statement(written.compound_statement(), false,
                                           ScopeEntry::Try);
        if (analysed) {
            body = *analysed;
        } else {
            /* (the handlers of a failed one are read for their errors and
               refusals) */
            auto rest = guarded(context.location(written),
                                new (context) CompoundNode(
                                    context.location(written),
                                    ScratchFrame<Statement>(context.scratch)),
                                written.handler_seq());
            /* (a refusal is never hidden behind a diagnosed error) */
            if (!rest && rest.unsupported())
                return rest.failure();
            return analysed.failure();
        }
    }
    return guarded(context.location(written), *body, written.handler_seq());
}

Analysed<Statement> StatementRules::guarded(Location at, Statement body,
                                            SyntaxElement handler_seq,
                                            bool complete)
{
    if (Checked allowed = exceptions_available(context, at, "try"); !allowed)
        return allowed.failure();
    ScratchFrame<SyntaxElement> written(context.scratch);
    syntax::handlers(handler_seq, &written);
    ScratchFrame<Statement> handlers(context.scratch);
    uint32_t i = 0;
    Failures failed;
    for (SyntaxElement one : written) {
        auto analysed = handler(syntax::Handler(one), ++i == written.size());
        if (!analysed) {
            /* (after a failed handler the others, for their own) */
            failed.add(analysed);
            continue;
        }
        handlers.append(*analysed);
    }
    bool of_function = context.scope().kind() == ScopeKind::FunctionParameters;
    if (of_function)
        (void)ConstantExpressionRules(context).check_addressed(
            context.enclosing_function());
    if (failed)
        return failed.failed();
    /* (the function's body: its handlers' jumps too) */
    if (complete && of_function)
        if (Checked checked = check_jumps(true); !checked)
            return checked.failure();
    return new (context) TryNode(at, body, handlers);
}

/* /1: what an exception-declaration declares: its type as written, and its
   name ({}: none) */
struct ExceptionDeclared {
    Type type;
    SyntaxElement id;
};

static Analysed<ExceptionDeclared>
exception_declaration(Context &context, syntax::ExceptionDeclaration written)
{
    DeclarationRules declarations(context);
    /* [except.pre]/1: "The optional attribute-specifier-seq in an
       exception-declaration appertains to the parameter of the catch
       clause" */
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Parameter);
        !checked)
        return checked.failure();
    if (Checked checked = declarations.defines_no_type(
            written.type_specifier_seq(), "a type specifier");
        !checked)
        return checked.failure();
    auto type = declarations.decl_specifier_seq(written.type_specifier_seq());
    if (!type)
        return type.failure();
    ExceptionDeclared made{.type = *type, .id = written.identifier()};
    if (SyntaxElement abstract = written.abstract_declarator()) {
        if (!syntax::PtrAbstractDeclarator::accepts(abstract.kind()))
            return context.not_yet(abstract,
                                   syntax_kind_subclause(abstract.kind()),
                                   syntax_kind_name(abstract.kind()));
        auto formed = declarations.abstract_declarator(abstract, made.type);
        if (!formed)
            return formed.failure();
        made.type = *formed;
    } else if (SyntaxElement named = written.declarator()) {
        auto meaning = declarations.composed_declarator(
            named, made.type, false, {.of = DeclaratorOf::Exception});
        if (!meaning)
            return meaning.failure();
        if (meaning->function) {
            context.drop_parameters(meaning->parameters);
            return context.not_yet(named, "except.handle",
                                   "a handler of function type");
        }
        made = {.type = meaning->type, .id = meaning->id};
    }
    if (made.id)
        redeclared_parameter(context, context.location(made.id),
                             context.name(made.id));
    if (Checked checked = expanded(context, made.type,
                                   context.location(written), "exception type");
        !checked)
        return checked.failure();
    return made;
}

/* [except.handle]/1: "The exception-declaration shall not denote an
   incomplete type, an abstract class type, or an rvalue reference type.
   The exception-declaration shall not denote a pointer or reference to an
   incomplete type, other than" cv void*; /2: an array or function type is
   adjusted; /15: the variable is copy-initialized from the exception
   object */
Analysed<StatementRules::Caught> StatementRules::caught(Location at, Type type,
                                                        Optional<Name> name)
{
    /* [temp.res]/8: a dependent one is decided at instantiation, by the type
       as written */
    if (type.is_dependent()) {
        Caught made{.type = type, .variable = none_value};
        if (name)
            made.variable = caught_variable(at, *name, type);
        return made;
    }
    auto reference = type.as_reference();
    if (reference && !reference->is_lvalue())
        return context.ill_formed(at, "except.handle",
                                  "cannot catch exceptions by rvalue "
                                  "reference");
    if (!reference)
        type = context.adjusted_parameter(type);
    Type object = type;
    if (reference)
        object = reference->referred();
    auto pointer = object.as_pointer();
    Type complete = object;
    if (pointer)
        complete = pointer->pointee();
    if (Checked made = TemplateRules(context).complete(complete); !made)
        return made.failure();
    bool to_void = pointer && complete.is_void();
    if (!to_void && !complete.as_function_type() &&
        (complete.is_void() || !complete.is_complete())) {
        const char *how = "";
        if (pointer)
            how = "pointer to ";
        else if (reference)
            how = "reference to ";
        return context.ill_formed(at, "except.handle",
                                  "cannot catch {}incomplete type '{}'", how,
                                  complete);
    }
    auto c = object.as_class();
    if (c && !reference) {
        const std::array asked = {Type::of_class(*c)};
        auto abstract = ExpressionRules(context).trait_value(
            at, TypeTraitKind::IsAbstract, {asked.data(), 1});
        if (!abstract)
            return abstract.failure();
        if (abstract->value() != ConstantValue{})
            return context.ill_formed(at, "class.abstract",
                                      "variable type '{}' is an abstract "
                                      "class",
                                      object.unqualified());
    }
    Caught made{.type = context.unqualified(object), .variable = none_value};
    /* (of a member class of the current instantiation, a pattern's: decided
       again, reference and all) */
    if (type.is_instantiation_dependent())
        made.type = type;
    /* (an unnamed object of class type is copied and destroyed too) */
    if (!name && (!c || reference))
        return made;
    Expression exception = new (context) CaughtObject(at, object);
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = {},
                  .place = at});
    auto initial = initialization.copy_initialize(type, exception);
    if (!initial)
        return initial.failure();
    if (c && !reference)
        if (Checked checked = AccessRules(context).destructor_accessible(
                at, *c, AccessRules::Destroyed::Variable);
            !checked)
            return checked.failure();
    Name declared = Name(0);
    if (name)
        declared = *name;
    made.variable = caught_variable(at, declared, type);
    context.initialize_variable(*made.variable, *initial);
    return made;
}

/* the variable of an exception-declaration, in the handler's scope */
Variable StatementRules::caught_variable(Location at, Name name, Type type)
{
    return context.declare_variable(at, name, type,
                                    {.duration = StorageDuration::Automatic,
                                     .constexpr_ = false,
                                     .internal = false,
                                     .defined = true,
                                     .inline_ = false});
}

/* [except.handle]/1, in the block scope of its exception-declaration */
Analysed<Statement> StatementRules::handler(syntax::Handler written, bool last)
{
    Location at = context.location(SyntaxElement(written));
    bool function = context.scope().kind() != ScopeKind::Block;
    BlockScope block(context);
    context.restrict_entry(ScopeEntry::Handler);
    syntax::ExceptionDeclaration declaration = written.exception_declaration();
    Caught what;
    if (syntax::catches_all(declaration)) {
        /* /5: "If present, a ... handler shall be the last handler for its
           try block." */
        if (!last)
            return context.ill_formed(written, "except.handle",
                                      "catch-all handler must come last");
    } else {
        auto declared = exception_declaration(context, declaration);
        if (!declared)
            return declared.failure();
        Location place = context.location(declaration);
        Optional<Name> name;
        if (declared->id) {
            place = context.location(declared->id);
            name = context.name(declared->id);
            /* [basic.scope.block]/2: a parameter of the function is not
               redeclared in the outermost block of a handler of its
               function-try-block */
            if (function)
                if (auto previous = context.scope().enclosing()->find(*name)) {
                    Failed failed =
                        context.ill_formed(place, "basic.scope.block",
                                           "redefinition of '{}'", *name);
                    context.note(previous->where(),
                                 "previous definition is here");
                    return failed;
                }
        }
        auto made = caught(place, declared->type, name);
        if (!made)
            return made.failure();
        what = *made;
    }
    /* [basic.scope.block]/2: the names of the exception-declaration are not
       redeclared in the handler's outermost block; without one, those of
       the parameters */
    Context::Nesting inner = context.nesting;
    inner.handler = true;
    if (what.variable || function)
        inner.controlled = context.scope();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    if (what.variable) {
        BlockScope controlled(context, BlockNumber::Enclosing);
        context.nesting.controlled = context.scope();
        auto body = compound_statement(written.compound_statement());
        if (!body)
            return body.failure();
        return new (context) HandlerNode(at, what.type, what.variable, *body);
    }
    auto body = compound_statement(written.compound_statement());
    if (!body)
        return body.failure();
    return new (context) HandlerNode(at, what.type, what.variable, *body);
}

} // namespace cplusplus::sema2
