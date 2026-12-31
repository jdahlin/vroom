/*
 * function-definition.cpp: [dcl.fct.def.general] Function definitions.
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 */
module;

#include <stdint.h>
#include <stdlib.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_declaration;
import :rules_class;
import :rules_expression;
import :context;
import :rules_template;
import :rules_statement;
import :model;

extern "C++" {

namespace cplusplus::sema
{

/* [dcl.fct.def.default]/1: `function`, a member of `of`, defaulted in
   its class */
static Analysed<Function> defaulted_comparison(Context &context,
                                               Function function, Location at);

Analysed<Function>
FunctionDefinitionRules::function_definition(syntax::FunctionDefinition written)
{
    if (written.virt_specifier_seq())
        return context.not_yet(written.virt_specifier_seq(), "class.mem",
                               "a virt-specifier-seq");
    /* [class.ctor]/1: a constructor's declarator has no decl-specifiers
       (its function-specifiers are not analysed yet); [class.ctor]/7: "A
       return type shall not be specified for a constructor" */
    QualifiedId qualified_id =
        syntax::qualified_declarator_id(syntax::function_declarator(written));
    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .typeless = !written.decl_specifier_seq(),
                              .placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    Context::UnnamedTypes before = context.unnamed_types;
    if (written.decl_specifier_seq())
        return_type = rules.decl_specifier_seq(written.decl_specifier_seq(),
                                               true, specifiers);
    specifiers.type_unknown =
        !return_type && context.unnamed_types.unknown != before.unknown;
    bool missing =
        specifiers.type_unknown ||
        (!return_type && context.unnamed_types.missing != before.missing);
    if (missing)
        return_type = Type::fundamental(FundamentalType::Int);
    if (!return_type)
        return return_type.failure();
    /* (the declaration analysed without a misplaced specifier) */
    Optional<Failed> misplaced =
        misplaced_specifiers(specifiers, static_cast<bool>(qualified_id));
    auto defined = function_defined(written, qualified_id, specifiers,
                                    *return_type, access);
    if (missing && defined)
        return Failed{Failure::Diagnosed};
    if (misplaced && (defined || defined.failure().why == Failure::Diagnosed))
        return *misplaced;
    return defined;
}

/* [class.friend]/1, [dcl.fct.spec]: the specifiers of a definition outside
   a class that only one inside it may have, diagnosed and dropped */
Optional<Failed>
FunctionDefinitionRules::misplaced_specifiers(DeclSpecifiers &specifiers,
                                              bool qualified)
{
    Failures failed;
    /* (clang: a definition out of a class) */
    if (specifiers.friend_)
        failed.add(context.ill_formed(specifiers.friend_, "class.friend",
                                      "'friend' used outside of class"));
    if (specifiers.explicit_)
        failed.add(context.ill_formed(specifiers.explicit_, "dcl.fct.spec",
                                      "'explicit' can only be specified "
                                      "inside the class definition"));
    /* [dcl.fct.spec]/2: "The virtual specifier shall be used only in the
       initial declaration of a non-static class member function" (clang: of a
       member's definition outside its class, its own message) */
    if (specifiers.virtual_ && qualified)
        failed.add(context.ill_formed(specifiers.virtual_, "dcl.fct.spec",
                                      "'virtual' can only be specified inside "
                                      "the class definition"));
    else if (specifiers.virtual_)
        failed.add(context.ill_formed(specifiers.virtual_, "dcl.fct.spec",
                                      "'virtual' can only appear on non-static "
                                      "member functions"));
    specifiers.friend_ = {};
    specifiers.explicit_ = {};
    specifiers.virtual_ = {};
    if (!failed)
        return none_value;
    return failed.failed();
}

Analysed<Function> FunctionDefinitionRules::function_defined(
    syntax::FunctionDefinition written, QualifiedId qualified_id,
    DeclSpecifiers &specifiers, Type return_type, DeferredAccessCheck &access)
{
    /* [dcl.meaning]/1: a qualified declarator-id's definition is analysed
       in the namespace it names, its parameters and body among it */
    Scope target = context.scope();
    if (qualified_id) {
        auto nominated = rules.declarator_qualifier(qualified_id);
        if (!nominated)
            return nominated.failure();
        target = *nominated;
        context.used_by.region = target;
        /* (a specialization's own is counted once its function is chosen) */
        if (!place.heads)
            if (Checked counted = SpecializationRules(rules).template_headers(
                    target, false, qualified_id);
                !counted)
                return counted.failure();
    }
    EnteredScope entered(context, target);
    /* [temp.mem.func]/1: the template-head's names are the definition's */
    Scope named = target;
    if (place.heads)
        named = TemplateDeclarationRules(rules, place).head_scope(target);
    Analysed<DeclaratorMeaning> meaning = [&] {
        EnteredScope in_head(context, named);
        auto declared =
            rules.declarator(syntax::function_declarator(written), return_type,
                             {.qualified = static_cast<bool>(qualified_id),
                              .immediate = specifiers.constexpr_.kind ==
                                           ConstexprKind::Consteval,
                              .specifiers = specifiers.written});
        if (declared)
            if (Checked checked = ConstraintRules(rules).constrained(
                    written.requires_clause(), declared.in_place());
                !checked)
                declared = checked.failure();
        return declared;
    }();
    access.collected();
    if (!meaning)
        return meaning.failure();
    rules.carry_alias(meaning->type, specifiers.alias, true);
    if (Checked checked = rules.return_placeholder(specifiers, *meaning);
        !checked)
        return checked.failure();
    /* [dcl.fct.def.general]/1: "The optional attribute-specifier-seq in a
       function-definition appertains to the function" */
    if (Checked taken = entity_attributes(
            context, written.attribute_specifier_seq(), specifiers.effects, {},
            meaning.in_place(), AttributeSubject::Function);
        !taken)
        return taken.failure();
    /* [class.dtor]/1: a destructor's class-name is its class's */
    if (!rules.names_typeless(specifiers.typeless, *meaning) && qualified_id &&
        syntax::destructor_declarator_id(qualified_id))
        return context.ill_formed(meaning->id, "class.dtor",
                                  "expected the class name after '~' to "
                                  "name a destructor");
    if (!rules.names_typeless(specifiers.typeless, *meaning))
        return context.ill_formed(written, "dcl.type",
                                  "a type specifier is required for all "
                                  "declarations");
    if (Checked checked = rules.not_constinit(specifiers); !checked)
        return checked.failure();
    /* [dcl.typedef]/1: not "in the decl-specifier-seq of a
       function-definition" */
    if (specifiers.typedef_)
        return context.ill_formed(written.decl_specifier_seq(), "dcl.typedef",
                                  "typedef in a function definition");
    if (!meaning->function)
        return context.not_yet(syntax::function_declarator(written),
                               "dcl.fct.def.general",
                               "a function definition whose declarator "
                               "declares no function");

    /* [temp.mem]/1: "A template can be declared within a class or class
       template; such a template is called a member template", defined
       outside it with a head of its own */
    if (place.heads) {
        bool templated = false, plain = false;
        for (Declaration d : context.declared_in(
                 context.scope(), rules.declared_name(*meaning))) {
            templated = templated || d.as_template();
            plain = plain || d.as_function();
        }
        if (templated && !plain)
            return context.ill_formed(meaning->id, "temp.mem",
                                      "too few template parameter lists in "
                                      "the definition of the member template "
                                      "'{}'",
                                      rules.declared_name(*meaning));
    }

    /* the function, perhaps declared before */
    Optional<Declaration> last = context.scope().last();
    auto function = FunctionRules(rules).function_declaration(
        *meaning, meaning->type, specifiers);
    if (!function)
        return function.failure();
    context.used_by.entity = *function;
    bool redeclared = context.scope().last() == last;
    /* (a hidden friend it defines was declared before too) */
    if (qualified_id && function->where() == context.location(meaning->id)) {
        Failed failed = rules.no_previous_declaration(*meaning, true, true);
        /* (its body analysed all the same) */
        EnteredScope in_head(context, named);
        (void)function_body(written.function_body(), meaning->type,
                            meaning->parameters, *function);
        return failed;
    }
    if (Checked checked = FunctionRules(rules).noreturn_declared(
            *meaning, written.attribute_specifier_seq(), *function,
            !redeclared);
        !checked)
        return checked.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... function" */
    if (function->is_defined() || TemplateRules::defined_by_friend(*function))
        return context.ill_formed(meaning->id, "basic.def.odr",
                                  "redefinition of '{}'", function->name());
    if (Checked one =
            LinkageRules(context).c_redefinition(meaning->id, *function);
        !one)
        return one.failure();
    if (Checked agrees =
            FunctionRules(rules).import_defined(*meaning, *function);
        !agrees)
        return agrees.failure();
    /* [ext:gnu_library_builtins]: a builtin of clang's headers is not the
       program's to define (they define some of them static) */
    bool of_microsoft = function->library_builtin() == BuiltinId::Alloca &&
                        function->name() == context.name_of("_alloca");
    if ((of_microsoft ||
         function->header_instruction() != X86Operation::None) &&
        !function->declared_internal())
        return context.ill_formed(meaning->id, "ext:gnu_library_builtins",
                                  "definition of builtin function '{}'",
                                  function->name());
    /* [basic.start.main]/3: "A program that defines main as deleted or that
       declares main to be inline, static, or constexpr is ill-formed." */
    if (written.function_body().deleted() && function->is_main())
        return context.ill_formed(
            syntax::deleted_keyword(written.function_body()),
            "basic.start.main", "'main' is not allowed to be deleted");
    if (written.function_body().deleted())
        return deleted_definition(written.function_body(), *function,
                                  redeclared);
    /* (a pattern's parameters are dependent: its specializations') */
    if (!place.heads)
        if (Checked checked = parameters_complete(*function); !checked)
            return checked.failure();
    EnteredScope in_head(context, named);
    Location at = context.location(meaning->id);
    keep_function_declarator(context, *function, written);
    /* [class.compare.default]/1: a comparison operator function of a class
       it is a member or friend of, defaulted after its first declaration */
    if (written.function_body().defaulted() &&
        ComparisonRules::is_comparison(function->name()))
        return defaulted_comparison(context, *function, at);
    if (written.function_body().defaulted() && redeclared &&
        function->object_class())
        return defaulted_after_declaration(written.function_body(), *function,
                                           meaning->parameters, at);

    auto body = function_body(written.function_body(), meaning->type,
                              meaning->parameters, *function, at);
    if (!body)
        return body.failure();
    /* [temp.expl.spec]/7: a member of an explicitly specialized class,
       defined out of it as a member of a normal class: emitted whatever
       uses it */
    bool specialized = false;
    for (Optional<Scope> s = target; s && s->kind() == ScopeKind::Class;
         s = s->enclosing())
        specialized = specialized || s->owner()->as_class()->explicitly() ==
                                         Explicitly::Specialized;
    if (specialized && !function->is_inline())
        Specializations(context).explicitly(*function, Explicitly::Specialized);
    return *function;
}

/* [dcl.fct.def.general]/2: "The type of a parameter or the return type for
   a function definition shall not be a (possibly cv-qualified) class type
   that is incomplete or abstract within the function body unless the
   function is deleted" */
Checked FunctionDefinitionRules::parameters_complete(Function function)
{
    /* (each part's errors are its own) */
    Failures failed;
    for (Parameter parameter : function.parameters()) {
        if (Checked made = TemplateRules(context).complete(parameter.type,
                                                           parameter.where);
            !made) {
            failed.add(made.failure());
            continue;
        }
        /* [ext:gnu_attributes] (clang's words) */
        if (parameter.object_size && !parameter.type.is_const() &&
            !parameter.type.is_dependent())
            failed.add(context.ill_formed(
                parameter.where, "ext:gnu_attributes",
                "pass_object_size attribute only applies to constant pointer "
                "arguments"));
        if (parameter.type.is_complete())
            continue;
        failed.add(context.ill_formed(parameter.where, "dcl.fct.def.general",
                                      "a parameter of an incomplete type"));
    }
    if (failed)
        return failed.failed();
    return done;
}

/* [ext:gnu_attributes] naked: the body is assembly alone, and register
   variables without an initializer; clang's words */
Checked FunctionDefinitionRules::assembly_alone(Statement body)
{
    for (Statement s : body.statements()) {
        if (s.kind() == StatementKind::Assembly ||
            (s.kind() == StatementKind::Expression && !s.operand()))
            continue;
        bool registers = s.kind() == StatementKind::Declaration;
        if (registers)
            for (Variable v : s.variables())
                registers = registers && v.symbol_attributes().asm_label &&
                            !v.initializer();
        if (!registers)
            return context.ill_formed(s.where(), "ext:gnu_attributes",
                                      "non-ASM statement in naked function is "
                                      "not supported");
    }
    return done;
}

/* [dcl.fct.def.general]/2: "The type of a parameter or the return type for a
   function definition shall not be a (possibly cv-qualified) class type that
   is incomplete ..."; clang's words */
Checked FunctionDefinitionRules::return_type_complete(Context &context,
                                                      Function function)
{
    Type type = function.return_type();
    if (!type.as_class() || type.is_dependent())
        return done;
    if (Checked made = TemplateRules(context).complete(type, function.where());
        !made)
        return made;
    /* [temp.res]/8: a member class of the current instantiation defined
       later */
    if (type.is_complete() || type.is_instantiation_dependent())
        return done;
    return context.ill_formed(function.where(), "dcl.fct.def.general",
                              "incomplete result type '{}' in function "
                              "definition",
                              type);
}

/* ... or abstract (a declaration that is no definition may name one) */
Checked FunctionDefinitionRules::signature_not_abstract(Context &context,
                                                        Function function)
{
    if (Checked checked =
            not_abstract(context, function.where(), function.return_type(),
                         AbstractUse::Return);
        !checked)
        return checked;
    for (Parameter parameter : function.parameters())
        if (Checked checked =
                not_abstract(context, parameter.where, parameter.type,
                             AbstractUse::Parameter);
            !checked)
            return checked;
    return done;
}

/* [basic.scope.block]/2: "A parameter name shall not be redeclared in the
   outermost block of the function definition" */
Checked DeclarationRules::parameter_not_redeclared(SyntaxElement id)
{
    Scope block = context.scope();
    if (block.kind() != ScopeKind::Block)
        return done;
    Scope around = *block.enclosing();
    if (around.kind() != ScopeKind::FunctionParameters)
        return done;
    Name name = context.name(id);
    auto earlier = around.find(name);
    /* [expr.prim.lambda.capture]/6: an init-capture's "declarative region is
       the lambda-expression's compound-statement" */
    if (auto body = context.lambda_body; !earlier && body) {
        Closure closure = *body->closure.closure();
        for (auto c = closure.first_capture(); c; c = closure.next_capture(*c))
            if (Capture capture = closure.capture(*c);
                capture.kind.declared &&
                Declaration(capture.member).name() == name)
                earlier = Declaration(capture.member);
    }
    if (!earlier)
        return done;
    Failed failed = context.ill_formed(id, "basic.scope.block",
                                       "redefinition of '{}'", name);
    context.note(earlier->where(), "previous definition is here");
    return failed;
}

/* [basic.scope.block]/3: "Names declared in the init-statement, the
   for-range-declaration, and in the condition of if, while, for, and
   switch statements are local to the if, while, for, or switch statement
   (including the controlled statement), and shall not be redeclared ...
   in the outermost block (or, for the if statement, any of the outermost
   blocks) of the controlled statement": the controlled statement's block
   scope, or the compound statement's directly in it (clang's message) */
Checked DeclarationRules::controlling_not_redeclared(SyntaxElement id,
                                                     bool automatic)
{
    Optional<Scope> controlled = context.nesting.controlled;
    if (!controlled)
        return done;
    Scope block = context.scope();
    if (!(block == *controlled) &&
        !(block.kind() == ScopeKind::Block && block.enclosing() == controlled))
        return done;
    Scope head = *controlled->enclosing();
    auto previous = head.find(context.name(id));
    if (!previous)
        return done;
    if (automatic && head.kind() == ScopeKind::Block &&
        NameLookup::placeholder_again(context, context.name(id),
                                      context.location(id), *previous))
        return done;
    Failed failed = context.ill_formed(
        id, "basic.scope.block", "redefinition of '{}'", context.name(id));
    context.note(previous->where(), "previous definition is here");
    return failed;
}

/* [dcl.constexpr]/3: "if the function is a constructor or destructor, its
   class shall not have any virtual base classes" (clang's words); [impl.
   clang]: nor of another non-static member function */
static Checked no_virtual_bases(Context &context, Function defined)
{
    bool constructor = defined.is_constructor();
    if (defined.constexpr_kind() == ConstexprKind::None ||
        !defined.object_class() || !defined.object_class()->has_virtual_bases())
        return done;
    const char *what = "member function";
    if (constructor)
        what = "constructor";
    return context.ill_formed(defined.where(), "dcl.constexpr",
                              "constexpr {} not allowed in struct with "
                              "virtual base class",
                              what);
}

/* [dcl.constexpr]/3.3, /3.4: "if the function is not a constructor, its
   return type shall be a literal type", "each of its parameter types shall
   be a literal type" (clang's words, for the definition) */
Checked FunctionDefinitionRules::literal_signature(Context &context,
                                                   Function defined,
                                                   ParameterList parameters)
{
    if (context.has(LanguageFeature::ConstexprWithoutConstantResult))
        return done;
    /* (/7: a templated function's are its specializations', which may fail to
       be; a friend a class template defines too) */
    if (defined.constexpr_kind() == ConstexprKind::None ||
        defined.scope().is_templated() || context.scope().is_templated())
        return done;
    const char *specifier = "constexpr";
    if (defined.constexpr_kind() == ConstexprKind::Consteval)
        specifier = "consteval";
    const char *what = "function";
    if (defined.is_constructor())
        what = "constructor";
    Type returned = defined.return_type();
    if (!defined.is_constructor() && !defined.name().is_destructor() &&
        !defined.declared_return_type().has_placeholder() &&
        !returned.is_dependent() &&
        (!is_literal(returned) ||
         (returned.is_void() &&
          !context.has(LanguageFeature::RelaxedConstexpr))))
        return context.ill_formed(defined.where(), "dcl.constexpr",
                                  "{} {}'s return type '{}' is not a literal "
                                  "type",
                                  specifier, what, returned);
    unsigned long long nth = 0;
    for (Parameter parameter : parameters) {
        nth++;
        if (parameter.type.is_dependent() || is_literal(parameter.type))
            continue;
        const char *ordinal = "th";
        if (nth % 100 / 10 != 1) {
            if (nth % 10 == 1)
                ordinal = "st";
            else if (nth % 10 == 2)
                ordinal = "nd";
            else if (nth % 10 == 3)
                ordinal = "rd";
        }
        return context.ill_formed(parameter.where, "dcl.constexpr",
                                  "{} {}'s {}{} parameter type '{}' is not a "
                                  "literal type",
                                  specifier, what, nth, ordinal,
                                  parameter.type);
    }
    return done;
}

/* [dcl.constexpr]/5: a constexpr destructor's class has subobjects of
   classes with constexpr destructors only (clang's words) */
static Checked constexpr_subobjects(Context &context, Function destructor)
{
    Class c = *destructor.object_class();
    if (destructor.constexpr_kind() == ConstexprKind::None ||
        context.has(LanguageFeature::ConstexprWithoutConstantResult))
        return done;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class();
                inner && !inner->has_constexpr_destructor()) {
                Failed failed = context.ill_formed(
                    destructor.where(), "dcl.constexpr",
                    "destructor cannot be declared constexpr because data "
                    "member '{}' does not have a constexpr destructor",
                    member->name());
                context.note(member->where(), "data member '{}' declared here",
                             member->name());
                return failed;
            }
    for (BaseClass base : c.bases())
        if (!base.base.has_constexpr_destructor()) {
            Failed failed = context.ill_formed(
                destructor.where(), "dcl.constexpr",
                "destructor cannot be declared constexpr because base class "
                "'{}' does not have a constexpr destructor",
                base.base);
            context.note(base.where, "base class '{}' declared here",
                         base.base);
            return failed;
        }
    return done;
}

/* [class.dtor]/15: the destructors a destructor of `c` invokes are
   accessible */
static Checked subobject_destructors(Context &context, Class c)
{
    AccessRules access(context);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member(); member &&
                                              !member->is_anonymous_union() &&
                                              !member->type().has_no_elements())
            if (auto inner = member->element_type().as_class())
                if (Checked checked = access.destructor_accessible(
                        member->where(), *inner, AccessRules::Destroyed::Field);
                    !checked)
                    return checked;
    /* [special]/7: a virtual base class of an abstract class is no
       potentially constructed subobject */
    for (BaseClass base : c.bases()) {
        if (base.virtual_ && c.is_abstract())
            continue;
        if (Checked checked = access.destructor_accessible(
                base.where, base.base, AccessRules::Destroyed::Base);
            !checked)
            return checked;
    }
    return access.virtual_bases_accessible(c);
}

/* [dcl.fct.def.delete]/4: "The deleted definition of a function shall be
   the first declaration of the function"; /2: the parameters' and the
   return type's classes may be incomplete */
Analysed<Function>
FunctionDefinitionRules::deleted_definition(syntax::FunctionBody written,
                                            Function function, bool redeclared)
{
    OwnedBuffer read;
    common::buffer_append(read.get(), ": ", 2);
    Optional<Name> message;
    if (SyntaxElement literal = syntax::deleted_message(written)) {
        if (!StaticAssertRules(context).message_text(context, literal,
                                                     read.get()))
            return context.not_yet(literal,
                                   "ext:clang_deleted_function_message",
                                   "a deleted function's message with a "
                                   "prefix or an escape");
        message = context.name_of(read.data());
    }
    if (redeclared) {
        Failed failed = context.ill_formed(
            syntax::deleted_keyword(written), "dcl.fct.def.delete",
            "deleted definition must be first declaration");
        context.note(function.where(), "previous declaration is here");
        return failed;
    }
    function.mark_deleted(context, message);
    return function;
}

/* the class `of` itself, referred to by a reference type `type` (cv
   ignored): a copy or move member's parameter or return type
   ([class.copy.ctor]/2, [class.copy.assign]/1) */
static Optional<ReferenceType> reference_to_class(Type type, Class of)
{
    auto reference = type.as_reference();
    if (!reference)
        return none_value;
    auto c = reference->referred().as_class();
    if (!c || !(*c == of))
        return none_value;
    return reference;
}

/* (clang's words) */
Failed FunctionDefinitionRules::not_defaulted(syntax::FunctionBody written,
                                              bool comparison)
{
    if (comparison)
        return context.ill_formed(syntax::defaulted_keyword(written),
                                  "class.compare.default",
                                  "comparison operator template cannot be "
                                  "defaulted");
    return context.ill_formed(syntax::defaulted_keyword(written),
                              "dcl.fct.def.default",
                              "only special member functions and comparison "
                              "operators may be defaulted");
}

/* [dcl.fct.def.default]/1: `function`, explicitly defaulted, is a special
   member function of `of`, without default arguments, and has the type of
   the implicit one but for a const and an exception specification
   (/2; its reference is const, volatile or neither) */
Checked FunctionDefinitionRules::special_member(syntax::FunctionBody written,
                                                Function function, Class of,
                                                Location at,
                                                bool first_declared)
{
    ParameterList parameters = function.parameters();
    if (function.name().is_destructor())
        return done;
    bool assignment =
        function.name() == Name::operator_of(PreprocessingOpOrPunc::Equal);
    bool constructor = function.is_constructor();
    if (!constructor && !assignment) {
        context.defaulted_in_error.append(function.index());
        return not_defaulted(written);
    }
    uint32_t count = parameters.size();
    Optional<ReferenceType> reference;
    bool by_value = false;
    if (count) {
        Type first = (*parameters.begin()).type;
        reference = reference_to_class(first, of);
        auto c = first.as_class();
        by_value = c && *c == of;
    }
    bool copy = reference && parameters.required() <= 1;
    bool default_ = constructor && !copy && parameters.required() == 0;
    if ((constructor && !copy && !default_) ||
        (assignment && (count != 1 || !(reference || by_value))))
        return not_defaulted(written);
    const char *kind = "default constructor";
    bool move = copy && !reference->is_lvalue();
    if (constructor && copy)
        kind = "copy constructor";
    if (constructor && move)
        kind = "move constructor";
    if (assignment)
        kind = "copy assignment operator";
    if (assignment && move)
        kind = "move assignment operator";
    CvQualifiers object = function.object_qualifiers();
    bool qualified = assignment && (object.const_ || object.volatile_);
    /* ([impl.clang]: whatever its qualifiers) */
    if (by_value && first_declared)
        qualified = false;
    /* /2: "if F is explicitly defaulted on its first declaration, it is
       defined as deleted; otherwise, the program is ill-formed" */
    if ((parameters.variadic() || qualified) && first_declared) {
        function.mark_deleted(context);
        context.warning(at, "defaulted-function-deleted",
                        "explicitly defaulted {} is implicitly deleted", kind);
        return done;
    }
    if (parameters.variadic())
        return context.ill_formed(at, "dcl.fct.def.default",
                                  "an explicitly-defaulted {} cannot be "
                                  "variadic",
                                  kind);
    if (qualified)
        return context.ill_formed(at, "dcl.fct.def.default",
                                  "an explicitly-defaulted {} may not have "
                                  "'const' or 'volatile' qualifiers",
                                  kind);
    if (parameters.required() != count || (default_ && count))
        return context.ill_formed(at, "dcl.fct.def.default",
                                  "an explicitly-defaulted {} cannot have "
                                  "default arguments",
                                  kind);
    if (!assignment)
        return done;
    /* [class.copy.assign]/1, /3: X& X::operator=(const X&), X& or X&& */
    auto returned = reference_to_class(function.return_type(), of);
    if (!returned || !returned->is_lvalue() ||
        returned->referred().qualifiers().any())
        return context.ill_formed(
            at, "dcl.fct.def.default",
            "explicitly-defaulted {} must return '{}'", kind,
            context.reference_to(Type::of_class(of), true));
    if (by_value)
        return context.ill_formed(at, "dcl.fct.def.default",
                                  "the parameter for an explicitly-defaulted "
                                  "copy assignment operator must be an lvalue "
                                  "reference type");
    return done;
}

/* [dcl.fct.def.default]/1: "A function definition whose function-body is
   of the form = default ; is called an explicitly-defaulted definition";
   /2.1: it shall "be a special member function or a comparison operator
   function".  Of them, a default constructor, a copy or move constructor,
   a copy or move assignment operator and a destructor defaulted in their class,
   defined as the implicit ones ([class.default.ctor]/4,
   [class.copy.ctor]/14, [class.copy.assign]/12, [class.dtor]/10) */
Analysed<Function> FunctionDefinitionRules::defaulted_definition(
    syntax::FunctionBody written, Function function, Class of, bool first)
{
    if (ComparisonRules::is_comparison(function.name())) {
        if (Checked declared =
                ComparisonRules(context, of).declared(function, of, first);
            !declared)
            return declared.failure();
        return function;
    }
    if (Checked checked =
            special_member(written, function, of, function.where(), first);
        !checked)
        return checked.failure();
    function.mark_defaulted_in(context, of);
    return function;
}

/* [class.compare.default]/1, [dcl.fct.def.default]/5: "defined at the point
   where it is explicitly defaulted; if such a function is implicitly
   defined as deleted, the program is ill-formed" */
static Analysed<Function> defaulted_comparison(Context &context,
                                               Function function, Location at)
{
    Optional<Class> of = function.object_class();
    for (Parameter parameter : function.parameters()) {
        Type type = parameter.type.without_reference();
        if (!of)
            of = type.as_class();
    }
    if (!of)
        return context.ill_formed(function.where(), "class.compare.default",
                                  "invalid parameter type for non-member "
                                  "defaulted comparison operator; expected "
                                  "class or reference to a constant class");
    if (Checked complete = TemplateRules(context).complete(*of); !complete)
        return complete.failure();
    bool friend_ = static_cast<bool>(function.member_of());
    for (Optional<FriendIndex> f = of->first_friend(); f;)
        if (context.next_friend(f) == Declaration(function))
            friend_ = true;
    if (!friend_ || !of->is_defined())
        return context.ill_formed(function.where(), "class.compare.default",
                                  "{} is not a friend of '{}'",
                                  ComparisonRules::kind_of(function.name()),
                                  *of);
    context.comparisons_declared_before.append(
        {.comparison = function.index(), .at = at});
    if (Checked defined =
            ComparisonRules(context, *of)
                .define_after_declaration(function, *of, function);
        !defined)
        return defined.failure();
    return function;
}

/* [dcl.fct.def.default]/5: "A user-provided explicitly-defaulted function
   (i.e., explicitly defaulted after its first declaration) is defined at
   the point where it is explicitly defaulted; if such a function is
   implicitly defined as deleted, the program is ill-formed." */
Analysed<Function> FunctionDefinitionRules::defaulted_after_declaration(
    syntax::FunctionBody written, Function function,
    FunctionParameters parameters, Location at)
{
    Class of = *function.object_class();
    if (Checked checked = special_member(written, function, of, at, false);
        !checked)
        return checked.failure();
    SpecialMemberRules special(context);
    /* (a template's: each instantiation's, where it is defined) */
    bool pattern = of.members().is_templated();
    if (special.is_copy_member(function) && !pattern) {
        if (Checked defined = special.define_after_declaration(function, at);
            !defined)
            return defined.failure();
        return function;
    }
    bool destructor = function.name().is_destructor();
    if (destructor && !pattern && special.deletes_destructor(of)) {
        Failed failed =
            context.ill_formed(at, "dcl.fct.def.default",
                               "defaulting this destructor would delete it "
                               "after its first declaration");
        special.deleted_destructor_because(of);
        return failed;
    }
    if (destructor && !pattern)
        if (Checked checked = subobject_destructors(context, of); !checked)
            return checked.failure();
    /* [class.dtor]/7, [dcl.fct.def.default]/5 */
    if (destructor && !pattern)
        AllocationRules(context).defaulted_destructor_deallocation(of);
    if (destructor && !pattern && of.lacks_deallocation()) {
        Failed failed =
            context.ill_formed(at, "dcl.fct.def.default",
                               "defaulting this destructor would delete it "
                               "after its first declaration");
        special.missing_deallocation(of);
        return failed;
    }
    if (auto freed = of.deallocation();
        destructor && !pattern && freed && freed->function)
        if (Checked defined = TemplateRules(context).define(*freed->function);
            !defined)
            return defined.failure();
    /* /5: "if such a function is implicitly defined as deleted, the program
       is ill-formed" (clang's words) */
    if (!destructor && !pattern &&
        special.uninitialized_subobject(of, {}, true)) {
        Failed failed = context.ill_formed(
            at, "dcl.fct.def.default",
            "defaulting this default constructor would delete it after its "
            "first declaration");
        special.deleted_default_constructor_because(of);
        return failed;
    }
    FunctionScope scope(context, function.return_type(),
                        context.parameter_list(parameters), function);
    Scope parameter_scope = context.scope();
    if (!destructor && !pattern)
        if (Checked initialized =
                ConstructorInitializerRules(rules).ctor_initializer(function,
                                                                    {}, at);
            !initialized)
            return initialized.failure();
    ScratchFrame<Statement> none(context.scratch);
    function.define(context,
                    new (context) CompoundNode(context.location(written), none),
                    parameters, parameter_scope);
    if (pattern && special.is_copy_member(function))
        function.mark_defaulted_later(context);
    return function;
}

/* `from` and the scopes around it are namespaces, classes that are no
   closure types and template parameter scopes: no function's */
static bool outside_functions(Scope from)
{
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        switch (s->kind()) {
        case ScopeKind::Namespace:
        case ScopeKind::TemplateParameters:
            break;
        case ScopeKind::Class: {
            auto owner = s->owner();
            if (!owner || !owner->as_class() || owner->as_class()->closure())
                return false;
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

/* OPTIMIZATION: the unit that defines an imported function was compiled, its
   errors reported; what imports it needs the bodies of those it uses.  (One
   that is not ready to be called without its body, for its type, does not
   wait.  Nor does any where files share the import's analysis: each would
   make them again) */
bool FunctionDefinitionRules::waits_for_importer(Function defined) const
{
    return !context.leading &&
           context.module_units().current() != own_module_unit &&
           !defined.has_undeduced_return() && !defined.symbol_attributes().used;
}

/* [temp.res]/8: "The program is ill-formed, no diagnostic required, if: no
   valid specialization can be generated for a template ... and the template
   is not instantiated": the body of a templated function that is in no
   function (a function template, a member of a class template) is analysed
   for its first specialization that needs it (TemplateRules::
   analyse_waiting), unless -fcheck-uninstantiated-templates */
/* HACK: an ordinary function's body, for the threads at the end of the unit:
   nothing before asks for it */
static bool hack_later(Context &context, Function defined)
{
    static int wanted = -1;
    if (wanted < 0) {
        const char *late = getenv("HACK_LATE");
        wanted = context.storage_room() && (late ? *late != '0' : hack_width > 1);
    }
    return wanted && !context.hack_first && !hack_sema &&
           !defined.is_templated() && !defined.specialization() && !defined.instantiated_from() &&
           !defined.has_undeduced_return() && defined.constexpr_kind() == ConstexprKind::None &&
           !defined.symbol_attributes().used && !context.hack_c_language();
}

bool FunctionDefinitionRules::waits(syntax::FunctionBody written,
                                    Function defined) const
{
    if (context.checks_uninstantiated_templates() || context.waiting_body)
        return false;
    if (written.defaulted() || written.deleted() || written.unparsed())
        return false;
    if (!defined.is_templated() && !waits_for_importer(defined) && !hack_later(context, defined) &&
        !(context.parts && !defined.has_undeduced_return() &&
          !defined.symbol_attributes().used &&
          ((defined.is_inline() && context.in_system_header(context.location(written))) ||
           hack_foreign(defined.index().hashed()))))
        return false;
    return outside_functions(defined.scope()) &&
           outside_functions(context.scope());
}

Analysed<Statement> FunctionDefinitionRules::function_body(
    syntax::FunctionBody written, Type return_type,
    FunctionParameters parameters, Optional<Function> defined,
    Optional<Location> at)
{
    Location where = context.location(written);
    if (at)
        where = *at;
    else if (defined)
        where = defined->where();
    if (defined && context.parts && !context.waiting_body &&
        !written.defaulted() && !written.deleted() && !written.unparsed() &&
        !defined->is_templated() && !defined->specialization() &&
        !defined->instantiated_from() && !defined->has_undeduced_return() &&
        !defined->symbol_attributes().used &&
        defined->constexpr_kind() == ConstexprKind::None &&
        outside_functions(defined->scope()) &&
        outside_functions(context.scope()) &&
        !(defined->is_inline() &&
          context.in_system_header(context.location(written))))
        hack_mark(defined->index().hashed(),
                  !context.ours(context.location(written).token_number()));
    if (defined && waits(written, *defined)) {
        context.waiting_bodies.try_emplace(
            defined->index().hashed(),
            Context::WaitingBody{.function = *defined,
                                 .body = context.kept_syntax(written),
                                 .return_type = return_type,
                                 .parameters = parameters,
                                 .around = context.scope(),
                                 .at = where,
                                 .next = context.next_declaration(),
                                 .imported = !defined->is_templated(),
                                 .foreign = hack_foreign(defined->index().hashed())});
        /* (where the body is: its declaration may be another unit's) */
        Statement placeholder(new (context) CompoundNode(
            context.location(written),
            ScratchFrame<Statement>(context.scratch)));
        Function(*defined).await_body(context, placeholder);
        if (hack_later(context, *defined) || context.used_undefined_yet.contains(defined->index()))
            TemplateRules(context).define_later(*defined, where);
        return placeholder;
    }
    /* (what its other declarations gave it, the definition has) */
    if (defined && !Declaration(*defined).instantiated_from())
        context.uses(*defined);
    /* (written_signature reads the declarator this body is of) */
    if (defined)
        context.open_definitions.append(
            {.function = *defined, .body = written});
    auto body = function_body_statement(written, return_type, parameters,
                                        defined, where);
    if (defined)
        context.open_definitions.resize(context.open_definitions.size() - 1);
    if (!body && defined)
        Function(*defined).body_failed(context);
    return body;
}

Analysed<Statement> FunctionDefinitionRules::function_body_statement(
    syntax::FunctionBody written, Type return_type,
    FunctionParameters parameters, Optional<Function> defined, Location at)
{
    if (written.defaulted()) {
        if (defined)
            context.defaulted_in_error.append(defined->index());
        return not_defaulted(written, false);
    }
    if (written.deleted())
        return context.not_yet(written, "dcl.fct.def.delete",
                               "a deleted definition");
    if (written.unparsed())
        return context.not_yet(written, "class.mem",
                               "a member function's body");
    /* (the body is analysed all the same, for its own errors) */
    if (defined)
        (void)return_type_complete(context, *defined);
    if (defined)
        if (Checked checked = signature_not_abstract(context, *defined);
            !checked)
            return checked.failure();
    /* [class.dtor]/14, /15: a destructor invokes its members' and bases'
       destructors, which are accessible from it */
    if (defined && defined->name().is_destructor())
        if (Checked checked =
                subobject_destructors(context, *defined->object_class());
            !checked)
            return checked.failure();
    if (defined && defined->name().is_destructor())
        if (Checked checked = constexpr_subobjects(context, *defined); !checked)
            return checked.failure();
    if (defined && defined->name().is_destructor())
        if (Checked chosen = AllocationRules(context).destructor_deallocation(
                *defined->object_class(), at);
            !chosen)
            return chosen.failure();
    if (defined)
        if (Checked checked = no_virtual_bases(context, *defined); !checked)
            return checked.failure();
    if (defined)
        if (Checked checked = literal_signature(
                context, *defined, context.parameter_list(parameters));
            !checked)
            return checked.failure();
    if (defined) {
        SymbolAttributes by_pragma;
        by_pragma.target = context.target_features(
            written, defined->symbol_attributes().target);
        defined->add_symbol_attributes(context, by_pragma);
    }
    bool constructor = defined && defined->is_constructor();
    /* [class.base.init]/1: "In the definition of a constructor for a
       class, initializers for direct and virtual base class subobjects and
       non-static data members can be specified by a ctor-initializer" */
    SyntaxElement initializers = written.any_ctor_initializer();
    if (initializers && !constructor)
        return context.ill_formed(initializers, "class.base.init",
                                  "only constructors take base initializers");

    /* [basic.scope.param]/1: the body is in the function parameter scope */
    FunctionScope scope(context, return_type,
                        context.parameter_list(parameters), defined);
    context.coroutine.definition = at;
    Scope parameter_scope = context.scope();
    /* [class.base.init]/9: what the ctor-initializer does not name is
       default-initialized, which must be possible */
    Optional<Failed> uninitialized;
    if (constructor)
        if (Checked initialized =
                ConstructorInitializerRules(rules).ctor_initializer(
                    *defined, initializers, at);
            !initialized)
            uninitialized = initialized.failure();
    StatementRules statements(context);
    ScopeEntry entry = ScopeEntry::Free;
    if (written.try_handlers()) {
        entry = ScopeEntry::Try;
        /* [impl.clang]: the try block is a block around the body */
        context.count_block();
    }
    auto body = statements.compound_statement(
        syntax::CompoundStatement(written.any_compound_statement()), false,
        entry);
    /* [except.pre]/4: the handlers of a function-try-block, in the scope of
       the parameters ([except.handle]/11) */
    if (SyntaxElement handlers = written.try_handlers()) {
        Restore<bool> of_constructor(context.nesting.constructor_handler,
                                     constructor);
        /* (of a failed body, the handlers for their own failures) */
        Analysed<Statement> handled = body;
        if (!body)
            handled = Statement(new (context) CompoundNode(
                context.location(written),
                ScratchFrame<Statement>(context.scratch)));
        handled = statements.guarded(context.location(written), *handled,
                                     handlers, body && !uninitialized);
        if (body)
            body = handled;
        else if (!handled && handled.unsupported())
            body = handled.failure();
    }
    /* (the mem-initializers' failure, unless the body's is a refusal) */
    if (uninitialized && (body || !body.unsupported()))
        body = *uninitialized;
    /* (one without a return statement is defined all the same) */
    bool returns = true;
    bool parsed = !context.after_syntax_errors ||
                  syntax::statements_parsed(context.scratch, written);
    if (defined)
        returns = static_cast<bool>(constexpr_result(
            Function(*defined), body && parsed,
            !body && !body.unsupported() && !uninitialized && parsed));
    if (!body && defined && !body.unsupported())
        (void)CoroutineRules::finish(context, Function(*defined), false);
    /* [dcl.fct.def.general]: the definition gives the function its body,
       and its parameters' names */
    if (body && defined) {
        Function f(*defined);
        if (f.symbol_attributes().naked)
            if (Checked checked = assembly_alone(*body); !checked)
                return checked.failure();
        if (Checked deduced =
                PlaceholderRules(context).finish_return_deduction(f);
            !deduced)
            return deduced.failure();
        if (Checked checked = CoroutineRules::finish(context, f, true);
            !checked)
            return checked.failure();
        SpecialMemberRules(context).prepare_calls(f);
        if (Checked checked = LocalClassRules(context).definition(f, *body);
            !checked)
            return checked.failure();
        if (Checked checked =
                SpecialMemberRules(context).parameters_destroyed(f);
            !checked)
            return checked.failure();
        f.define(context, *body, parameters, parameter_scope);
        /* ([temp.pre]/8: a friend a class template defines is templated too,
           in the scope of a namespace) */
        if (!context.scope().is_templated())
            ThreadSafetyRules(context).body(f);
        if (returns && f.constexpr_kind() != ConstexprKind::None &&
            !f.specialization())
            if (Checked checked =
                    ConstantExpressionRules(context).definition(f, *body);
                !checked)
                return checked.failure();
    }
    /* (the statement refused is another than a return's) */
    if (!body && defined && defined->has_undeduced_return() &&
        !context.return_refused) {
        Function f(*defined);
        f.refuse_deduction(context);
    }
    return body;
}

/* [dcl.constexpr]/6: "if no argument values exist such that an invocation of
   the function ... could be an evaluated subexpression of a core constant
   expression", no diagnostic required: flowing off the end of a function
   that returns a value ([stmt.return]/2), which clang diagnoses where no
   return statement is written, before C++23 (P2448R2).  A body with errors (`diagnosed`, or a
   coroutine's) says so when it has none that is well-formed */
Checked FunctionDefinitionRules::constexpr_result(Function f, bool complete,
                                                  bool diagnosed)
{
    if (f.constexpr_kind() == ConstexprKind::None || f.is_constructor() ||
        Declaration(f).name().is_destructor() || f.return_type().is_void() ||
        f.return_type().is_instantiation_dependent() ||
        f.declared_return_type().has_placeholder() || f.has_diagnosed_body())
        return done;
    auto coroutine = context.coroutine.failed;
    diagnosed = diagnosed && !context.return_accepted;
    if (context.coroutine.returns && !diagnosed)
        return done;
    if (!complete && !diagnosed &&
        !(coroutine && coroutine->why == Failure::Diagnosed))
        return done;
    if (diagnosed)
        f.mark_diagnosed_body(context);
    /* (clang's: asked of the template alone, whose type may be dependent) */
    if (context.has(LanguageFeature::ConstexprWithoutConstantResult) ||
        f.instantiated_from())
        return done;
    const char *kind = "constexpr";
    if (f.constexpr_kind() == ConstexprKind::Consteval)
        kind = "consteval";
    return context.ill_formed(f.where(), "dcl.constexpr",
                              "no return statement in {} function", kind);
}

} // namespace cplusplus::sema

} // extern "C++"
