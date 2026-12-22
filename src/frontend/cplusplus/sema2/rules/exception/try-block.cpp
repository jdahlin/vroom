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
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "../class/access.h"
#include "../declaration/attributes.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../statement/statements.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

Analysed<Statement> StatementRules::try_block(TryBlock written)
{
    Optional<Statement> body;
    {
        Context::Nesting inner = context.nesting;
        inner.guarded = true;
        inner.try_declarations = context.next_declaration();
        Restore<Context::Nesting> nesting(context.nesting, inner);
        auto analysed = compound_statement(written.compound_statement());
        if (!analysed)
            return analysed.failure();
        body = *analysed;
    }
    return guarded(context.location(written), *body, written.handler_seq());
}

Analysed<Statement> StatementRules::guarded(Location at, Statement body,
                                            SyntaxElement handler_seq)
{
    ScratchFrame<SyntaxElement> written(context.scratch);
    syntax::handlers(handler_seq, &written);
    Context::Nesting inner = context.nesting;
    inner.guarded = true;
    Restore<Context::Nesting> nesting(context.nesting, inner);
    ScratchFrame<Statement> handlers(context.scratch);
    uint32_t i = 0;
    for (SyntaxElement one : written) {
        auto analysed = handler(syntax::Handler(one), ++i == written.size());
        if (!analysed)
            return analysed.failure();
        handlers.append(*analysed);
    }
    return new (context) TryNode(at, body, handlers);
}

Analysed<DeclarationRules::ExceptionDeclared>
DeclarationRules::exception_declaration(syntax::ExceptionDeclaration written)
{
    /* [except.pre]/1: "The optional attribute-specifier-seq in an
       exception-declaration appertains to the parameter of the catch
       clause" */
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Parameter);
        !checked)
        return checked.failure();
    auto type = decl_specifier_seq(written.type_specifier_seq());
    if (!type)
        return type.failure();
    ExceptionDeclared made{.type = *type, .id = written.identifier()};
    if (SyntaxElement abstract = written.abstract_declarator()) {
        if (!syntax::PtrAbstractDeclarator::accepts(abstract.kind()))
            return context.not_yet(abstract,
                                   syntax_kind_subclause(abstract.kind()),
                                   syntax_kind_name(abstract.kind()));
        auto formed = abstract_declarator(abstract, made.type);
        if (!formed)
            return formed.failure();
        made.type = *formed;
    } else if (SyntaxElement named = written.declarator()) {
        auto meaning = declarator(named, made.type);
        if (!meaning)
            return meaning.failure();
        if (meaning->function) {
            context.drop_parameters(meaning->parameters);
            return context.not_yet(named, "except.handle",
                                   "a handler of function type");
        }
        made = {.type = meaning->type, .id = meaning->id};
    }
    return made;
}

/* [except.handle]/1: "The exception-declaration shall not denote an
   incomplete type, an abstract class type, or an rvalue reference type.
   The exception-declaration shall not denote a pointer or reference to an
   incomplete type, other than" cv void*; /2: an array or function type is
   adjusted; /15: the variable is copy-initialized from the exception
   object */
Analysed<Statement> StatementRules::handler(syntax::Handler written, bool last)
{
    Location at = context.location(SyntaxElement(written));
    bool function = context.scope().kind() != ScopeKind::Block;
    BlockScope block(context);
    syntax::ExceptionDeclaration declaration = written.exception_declaration();
    Optional<Type> caught;
    Optional<Variable> variable;
    if (syntax::catches_all(declaration)) {
        /* /5: "If present, a ... handler shall be the last handler for its
           try block." */
        if (!last)
            return context.ill_formed(written, "except.handle",
                                      "catch-all handler must come last");
    } else {
        auto declared =
            DeclarationRules(context).exception_declaration(declaration);
        if (!declared)
            return declared.failure();
        Type type = declared->type;
        if (type.is_dependent())
            return context.not_yet(declaration, "except.handle",
                                   "a handler of dependent type");
        auto reference = type.as_reference();
        if (reference && !reference->is_lvalue())
            return context.ill_formed(declaration, "except.handle",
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
            return context.ill_formed(declaration, "except.handle",
                                      "cannot catch {}incomplete type '{}'",
                                      how, complete);
        }
        auto c = object.as_class();
        if (c && !reference) {
            const std::array asked = {Type::of_class(*c)};
            auto abstract = ExpressionRules(context).trait_value(
                at, TypeTraitKind::IsAbstract, {asked.data(), 1});
            if (!abstract)
                return abstract.failure();
            if (abstract->value() != 0)
                return context.ill_formed(declaration, "class.abstract",
                                          "variable type '{}' is an abstract "
                                          "class",
                                          object.unqualified());
        }
        caught = object.unqualified();
        if (declared->id) {
            Name name = context.name(declared->id);
            /* [basic.scope.block]/2: a parameter of the function is not
               redeclared in the outermost block of a handler of its
               function-try-block */
            Location place = context.location(declared->id);
            if (function)
                if (auto previous = context.scope().enclosing()->find(name)) {
                    Failed failed =
                        context.ill_formed(declared->id, "basic.scope.block",
                                           "redefinition of '{}'", name);
                    context.note(previous->where(),
                                 "previous definition is here");
                    return failed;
                }
            Expression exception = new (context) CaughtObject(place, object);
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .written = declared->id});
            auto initial = initialization.copy_initialize(type, exception);
            if (!initial)
                return initial.failure();
            if (c && !reference)
                if (Checked checked =
                        AccessRules(context).destructor_accessible(
                            place, *c, AccessRules::Destroyed::Variable);
                    !checked)
                    return checked.failure();
            Variable made = context.declare_variable(
                place, name, type,
                {.duration = StorageDuration::Automatic,
                 .constexpr_ = false,
                 .internal = false,
                 .defined = true,
                 .inline_ = false});
            context.initialize_variable(made, *initial);
            variable = made;
        } else if (c && !reference && c->is_nontrivial_for_calls()) {
            /* (an unnamed one is copied and destroyed too) */
            return context.not_yet(declaration, "except.handle",
                                   "an unnamed handler catching a class by "
                                   "value");
        }
    }
    /* [basic.scope.block]/2: the names of the exception-declaration are not
       redeclared in the handler's outermost block; without one, those of
       the parameters */
    Context::Nesting inner = context.nesting;
    if (variable || function)
        inner.controlled = context.scope();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    if (variable) {
        BlockScope controlled(context);
        context.nesting.controlled = context.scope();
        auto body = compound_statement(written.compound_statement());
        if (!body)
            return body.failure();
        return new (context) HandlerNode(at, caught, variable, *body);
    }
    auto body = compound_statement(written.compound_statement());
    if (!body)
        return body.failure();
    return new (context) HandlerNode(at, caught, variable, *body);
}

} // namespace cplusplus::sema2
