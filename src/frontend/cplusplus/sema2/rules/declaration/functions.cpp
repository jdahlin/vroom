/*
 * functions.cpp: [dcl.fct], [over.load], [dcl.fct.default] the function a
 * declarator declares, new or redeclared.
 */
#include "../class/deferred-members.h"
#include "../template/constraint-expressions.h"
#include "../template/template-declaration.h"
#include "../basic/linkage.h"
#include "functions.h"
#include "operator-function.h"
#include "x86-header-functions.h"
#include "declarations.h"
#include "symbol-pragmas.h"
#include "../basic/allocation-functions.h"
#include "../template/templates.h"
#include "../basic/main-function.h"
#include "../../context/exception-specification.h"

namespace cplusplus::sema2
{

static Failed exception_specification_mismatch(Context &context,
                                               SyntaxElement id,
                                               Function earlier);
static bool is_memcpy(Context &context, Function declared);

/* [dcl.fct]/12: a declarator that is no function declarator but gives its
   declarator-id a function type (a typedef-name's, `int (f)(int)`), as the
   function declarator of that type, its parameters unnamed */
DeclaratorMeaning
FunctionRules::through_function_type(const DeclaratorMeaning &meaning)
{
    auto function = meaning.type.as_function_type();
    if (meaning.function || !function)
        return meaning;
    DeclaratorMeaning made = meaning;
    made.type = function->return_type();
    made.function = true;
    made.parameters =
        context.parameters_of(*function, context.location(meaning.id));
    return made;
}

/* a function declarator's declaration */
Checked
FunctionRules::function_declarator(const DeclaratorMeaning &meaning,
                                   const syntax::InitDeclaratorParts &parts,
                                   const DeclSpecifiers &specifiers)
{
    if (Checked checked = rules.not_constinit(specifiers); !checked)
        return checked.failure();
    /* [dcl.fct]: no initializer is grammatical for a function, but the
       parse may still give one (= 0, = delete, = default) */
    if (parts.initializer) {
        return context.not_yet(parts.initializer, "dcl.fct.def",
                               "an initializer of a function declarator");
    }
    Analysed<Function> declared =
        function_declaration(meaning, meaning.type, specifiers);
    if (!declared)
        return declared.failure();
    context.used_by.entity = *declared;
    if (meaning.place.qualified &&
        declared->where() == context.location(meaning.id))
        return rules.no_previous_declaration(meaning, true, false);
    /* [class.mfct]/1, but for an explicit specialization's declaration */
    if (meaning.place.qualified && !meaning.place.template_id &&
        declared->scope().kind() == ScopeKind::Class)
        return context.ill_formed(meaning.id, "class.mfct",
                                  "out-of-line declaration of a member must "
                                  "be a definition");
    /* (its first declaration: where it was declared) */
    return noreturn_declared(meaning, specifiers.attributes,
                             Function(*declared),
                             declared->where() == context.location(meaning.id));
}

Checked FunctionRules::noreturn_declared(const DeclaratorMeaning &meaning,
                                         SyntaxElement leading,
                                         Function function, bool first)
{
    /* [dcl.attr.noreturn]/1: "The first declaration of a function shall
       specify the noreturn attribute if any declaration of that function
       specifies the noreturn attribute." */
    SymbolAttributes asked = meaning.effects.symbol;
    /* ([impl.clang]: the first declaration's alone) */
    if (!first)
        asked.no_specializations = false;
    /* [impl.clang]: written at a definition outside the class template
       alone, a member function's instances do not have it */
    if (auto owner = function.member_of();
        owner && owner->is_pattern() && function.is_declared_outside() &&
        function.scope().kind() == ScopeKind::Class)
        asked = asked.without_visibility();
    if (Checked same = same_abi_tag(context, function, asked,
                                    context.location(meaning.id));
        !same)
        return same;
    if (Checked same = same_asm_label(context, function, asked,
                                      context.location(meaning.id));
        !same)
        return same;
    if (Checked same =
            same_import(context, function, asked, context.location(meaning.id));
        !same)
        return same;
    if (context.is_windows() && asked.asks(SymbolRequest::Imported) &&
        function.has_internal_linkage())
        return context.ill_formed(meaning.id, "ext:microsoft_declspec",
                                  "'{}' must have external linkage when "
                                  "declared 'dllimport'",
                                  function.name());
    function.add_symbol_attributes(context, asked);
    function.add_pragma_visibility(context, context.location(meaning.id));
    SymbolPragmaRules(context).declared(function);
    FunctionAttributes before = function_attributes(context, leading);
    FunctionAttributes after = function_attributes(context, meaning.attributes);
    if (uint64_t nonnull =
            before.nonnull | after.nonnull | meaning.effects.nonnull)
        function.mark_nonnull(context, nonnull);
    if (uint64_t alignments =
            before.alignments | after.alignments | meaning.effects.alignments)
        function.mark_alignment(context, alignments);
    if (before.vendor_noreturn || after.vendor_noreturn ||
        meaning.effects.noreturn)
        function.mark_noreturn(context);
    if (!before.noreturn && !after.noreturn)
        return done;
    if (first)
        function.mark_noreturn(context);
    else if (!function.is_noreturn())
        return context.ill_formed(meaning.id, "dcl.attr.noreturn",
                                  "function declared '[[noreturn]]' after "
                                  "its first declaration");
    return done;
}

/* [ext:microsoft_declspec] (clang's words) */
Checked FunctionRules::import_defined(const DeclaratorMeaning &meaning,
                                      Function defined)
{
    if (!context.is_windows() || defined.is_inline() ||
        !meaning.effects.symbol.asks(SymbolRequest::Imported))
        return done;
    return context.ill_formed(meaning.id, "ext:microsoft_declspec",
                              "dllimport cannot be applied to non-inline "
                              "function definition");
}

/* [dcl.inline]/2: "A function declaration ... with an inline specifier
   declares an inline function" */
Analysed<Function>
FunctionRules::function_declaration(const DeclaratorMeaning &meaning,
                                    Type returns,
                                    const DeclSpecifiers &specifiers)
{
    auto declared = function_entity(meaning, returns, specifiers);
    if (declared && declared->member_of())
        Function(*declared).mark_declared_outside(context);
    if (!declared || !specifiers.inline_)
        return declared;
    /* [dcl.inline]/5: "If a definition of a function or variable is
       reachable at the point of its first declaration as inline, the
       program is ill-formed" */
    if (declared->is_defined() && !declared->is_inline())
        return context.ill_formed(meaning.id, "dcl.inline",
                                  "inline declaration of '{}' follows "
                                  "non-inline definition",
                                  declared->name());
    if (declared->object_class())
        Function(*declared).mark_inline_out_of_class(context);
    else
        Function(*declared).mark_inline(context);
    return declared;
}

/* [over.load]/1, [temp.over.link]/5: one parameter-type-list; a dependent
   expression written again (`W<L>`, `int (&)[L]` in a member's definition
   outside its class) is another node, so the types are compared as written
   alike */
static bool same_parameter_list(Context &context, ParameterList earlier,
                                ParameterList later)
{
    if (earlier == later)
        return true;
    /* (lists of no dependent type differ by more than their types:
       [ext:gnu_attributes]'s pass_object_size) */
    bool dependent = false;
    for (Parameter parameter : later)
        dependent = dependent || parameter.type.is_dependent();
    if (!dependent)
        return false;
    Type nothing = Type::fundamental(FundamentalType::Void);
    return TemplateRules(context).equivalent(
               FunctionSignature{.returns = nothing,
                                 .parameters = earlier,
                                 .constraints = {}},
               FunctionSignature{.returns = nothing,
                                 .parameters = later,
                                 .constraints = {}}) == Equivalence::Same;
}

/* a function a declarator declares, with what its declaration says of it */
struct FunctionRules::WrittenFunction {
    const DeclaratorMeaning &meaning;
    const DeclSpecifiers &specifiers;
    Type returns;
    ParameterList parameters;
    Name name;
    /* (not a class member's, whose static is another) */
    bool static_ = false;
};

/* [dcl.fct]/6: "A function type with a cv-qualifier-seq or a
   ref-qualifier (including a type named by typedef-name ([dcl.typedef],
   [temp.param])) shall appear only as: the function type for a
   non-static member function, ..." */
Checked FunctionRules::no_object_qualifiers(const DeclaratorMeaning &meaning,
                                            Type returns)
{
    SyntaxElement id = meaning.id;
    if (meaning.parameters.of_object() && !meaning.object_cv_written) {
        auto function = rules.function_type(id, returns, meaning.parameters);
        if (!function)
            return function.failure();
        return rules
            .unqualified_function(id, *function, "non-member function of type")
            .failure();
    }
    if (meaning.parameters.of_object())
        return context.ill_formed(meaning.object_cv_written, "dcl.fct",
                                  "non-member function cannot have '{}' "
                                  "qualifier",
                                  meaning.parameters.object_qualifiers());
    return done;
}

/* [basic.start.main]: whether the function is main, declared as it may be */
Analysed<bool> FunctionRules::declares_main(const WrittenFunction &written)
{
    SyntaxElement id = written.meaning.id;
    MainFunction main(context);
    if (!main.names(id))
        return false;
    if (Checked checked =
            main.check_return_type(context.location(id), written.returns);
        !checked)
        return checked.failure();
    /* [basic.start.main]/3: "A program that ... declares main to be
       inline, static, or constexpr is ill-formed" (consteval too: an
       immediate function cannot be called at run time) */
    if (written.specifiers.constexpr_.kind != ConstexprKind::None)
        return context.ill_formed(written.specifiers.constexpr_.at,
                                  "basic.start.main",
                                  "main declared constexpr or consteval");
    if (written.static_)
        return context.ill_formed(written.specifiers.storage.at,
                                  "basic.start.main", "main declared static");
    if (written.specifiers.inline_)
        return context.ill_formed(written.specifiers.inline_,
                                  "basic.start.main",
                                  "'main' is not allowed to be declared "
                                  "inline");
    if (Checked checked =
            main.check_parameters(context.location(id), written.parameters);
        !checked)
        return checked.failure();
    return true;
}

/* [over.dcl]/1: the function that `previous`, found by `entry` in the same
   region, and `written` both declare; none: they are overloads, or the
   function hides it */
Analysed<Optional<Function>>
FunctionRules::same_function(const WrittenFunction &written,
                             Declaration previous, LookupEntry entry)
{
    SyntaxElement id = written.meaning.id;
    const Optional<Function> different = none_value;
    /* [namespace.udecl]/14: a function a using-declaration introduced
       is overloaded by one of another parameter-type-list; of the same
       the program is ill-formed (clang's words) */
    bool introduced = entry.is_using();
    if (introduced) {
        auto function = previous.as_function();
        auto t = previous.as_template();
        if ((function && !(function->parameters() == written.parameters)) ||
            (t && t->templated() == DeclarationKind::Function))
            return different;
        /* [dcl.link]/6: one function with C language linkage, whatever
           the namespaces */
        bool c_function = function && context.c_linkage() &&
                          function->has_c_language_linkage();
        if (!c_function && !previous.as_class() && !previous.as_enumeration())
            return using_conflict(context, context.location(id), entry);
    }
    /* [basic.scope.declarative]/4: declarations of one name in one
       declarative region "shall all refer to the same entity, or all
       refer to functions and function templates" */
    /* [basic.scope.hiding]/2: the function's name hides a class's or
       enumeration's */
    if (previous.as_class() || previous.as_enumeration())
        return different;
    /* [namespace.udecl]/14: functions of a dependent base beside it, which
       it hides or overloads once they are known */
    if (previous.as_base_using())
        return different;
    /* [temp.over.link]/1: a function and a function template of one
       name are always two, overloads of each other */
    if (auto earlier = previous.as_template())
        if (earlier->templated() == DeclarationKind::Function)
            return different;
    auto function = previous.as_function();
    if (!function)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* [over.load]/1: another parameter-type-list, an overload;
       [class.conv.fct]/1: another type, another conversion function */
    if (!same_parameter_list(context, function->parameters(),
                             written.parameters) ||
        (written.name.is_conversion() &&
         TemplateRules(context).equivalent(function->declared_return_type(),
                                           written.returns) !=
             Equivalence::Same)) {
        /* [dcl.link]/6: one function has the name with C language
           linkage */
        if (context.c_linkage() && !written.static_ && !introduced &&
            !written.meaning.effects.symbol.overloadable &&
            !Declaration(*function).symbol_attributes().overloadable &&
            function->has_c_language_linkage() &&
            !function->is_failed_coroutine() &&
            !Declaration(*function).has_internal_linkage()) {
            Failed failed = context.ill_formed(
                id, "dcl.link", "conflicting types for '{}'", written.name);
            context.note(function->where(), "previous declaration is here");
            return failed;
        }
        return different;
    }
    auto same_constraints =
        ConstraintRules(rules).same_constraint(*function, written.meaning);
    if (!same_constraints)
        return same_constraints.failure();
    if (!*same_constraints)
        return different;
    return function;
}

/* [basic.link]/11: `written` declares `earlier` again: what the two shall
   agree on */
Checked FunctionRules::redeclared_function(const WrittenFunction &written,
                                           Function earlier)
{
    SyntaxElement id = written.meaning.id;
    if (!written.static_)
        if (Checked same = LinkageRules(context).redeclared(id, earlier); !same)
            return same;
    /* [temp.over.link]/5: a return type written alike is the same one,
       whose dependent expressions are not the same nodes (a member of a
       class template, declared out of it) */
    bool same_return = earlier.declared_return_type() == written.returns;
    if (!(earlier.return_type() == written.returns) &&
        earlier.return_type().is_dependent() &&
        written.returns.is_dependent()) {
        Equivalence alike = TemplateRules(context).equivalent(
            earlier.return_type(), written.returns);
        if (alike == Equivalence::Unknown)
            return context.not_yet(id, "temp.over.link",
                                   "a redeclaration whose return type has "
                                   "this dependent expression");
        same_return = same_return || alike == Equivalence::Same;
    }
    /* [over.load]/2.1: "Function declarations that differ only in the
       return type ... cannot be overloaded" */
    if (!same_return && !written.specifiers.type_unknown)
        return context.ill_formed(id, "over.load",
                                  "functions that differ only in their "
                                  "return type cannot be overloaded");
    if (Checked same = same_constexpr(context, id, earlier,
                                      written.specifiers.constexpr_.kind);
        !same)
        return same;
    /* [dcl.fct]/8: "the exception specification ... are part of the
       function type"; [basic.link]/11: "the types specified by all
       declarations referring to a given variable or function shall be
       identical" */
    if (Checked same = same_exception_specification(
            id, earlier, written.parameters,
            written.meaning.effects.symbol.nothrow);
        !same)
        return same;
    /* [ext:gnu_attributes]: a later declaration may leave the calling
       convention out, the type being the first one's, but add none */
    if (CallingConvention asked = written.parameters.declared().convention;
        asked != CallingConvention::Standard &&
        asked != earlier.parameters().declared().convention) {
        Failed failed = context.ill_formed(
            id, "ext:gnu_attributes",
            "function declared '{}' here was previously declared without "
            "calling convention",
            convention_attribute(asked));
        context.note(earlier.where(), "previous declaration is here");
        return failed;
    }
    /* [dcl.stc]/6: "each declaration declaring ... the same
       overloading of a function name shall imply the same linkage"
       (one without static keeps the earlier's: [basic.link]/3.1) */
    if (written.static_ && !earlier.has_internal_linkage()) {
        if (!context.microsoft_layout())
            return context.ill_formed(id, "dcl.stc",
                                      "a static declaration after a "
                                      "non-static one");
        /* [impl.msvc]: internal from here on, for the uses before it too
           (cl's C4211) */
        context.pedantic_extension(context.location(id),
                                   "microsoft-redeclare-static",
                                   "redeclaring non-static '{}' as static is "
                                   "a Microsoft extension",
                                   Declaration(earlier));
        Declaration(earlier).mark_internal(context);
    }
    /* [basic.def]/1: a redeclaration of the function (its parameters
       are kept: a definition's names are its own) */
    if (Checked merged = merge_default_arguments(context, earlier,
                                                 written.meaning.parameters);
        !merged)
        return merged;
    if (Checked again = redeclared_in_module(context, id, earlier); !again)
        return again;
    return done;
}

/* [namespace.memdef]/3: `written` introduces the name of `hidden`, a function
   a friend declaration first declared */
Checked FunctionRules::revealed_friend(const WrittenFunction &written,
                                       Function hidden)
{
    SyntaxElement id = written.meaning.id;
    if (Checked same = LinkageRules(context).redeclared(id, hidden); !same)
        return same;
    /* [dcl.fct.default]/4: "that declaration shall be a definition and
       shall be the only declaration of the function ... in the
       translation unit" (clang's words) */
    bool defaulted = false;
    for (Parameter parameter : hidden.parameters())
        defaulted = defaulted || parameter.has_default;
    if (defaulted && hidden.is_defined()) {
        Failed failed = context.ill_formed(
            id, "dcl.fct.default",
            "friend declaration specifying a default argument must be the "
            "only declaration");
        context.note(hidden.where(), "previous declaration is here");
        return failed;
    }
    if (!(hidden.declared_return_type() == written.returns) &&
        !written.specifiers.type_unknown)
        return context.ill_formed(id, "over.load",
                                  "functions that differ only in their "
                                  "return type cannot be overloaded");
    if (Checked same = same_constexpr(context, id, hidden,
                                      written.specifiers.constexpr_.kind);
        !same)
        return same;
    if (written.static_)
        return context.ill_formed(id, "dcl.stc",
                                  "a static declaration after a "
                                  "non-static one");
    if (Checked same = same_exception_specification(
            id, hidden, written.parameters,
            written.meaning.effects.symbol.nothrow);
        !same)
        return same;
    if (Checked merged = merge_default_arguments(context, hidden,
                                                 written.meaning.parameters);
        !merged)
        return merged;
    context.reveal(hidden);
    return done;
}

/* `written` declares a function the region has none of */
Analysed<Function>
FunctionRules::first_declared_function(const WrittenFunction &written,
                                       bool is_main)
{
    SyntaxElement id = written.meaning.id;
    /* [dcl.meaning]/3: a qualified one that redeclares none is in error (the
       caller says so): no overload beside those there are */
    if (written.meaning.place.qualified &&
        context.declarations_here(written.name).first())
        return context.declare_hidden_function(
            context.scope(), context.location(id), written.name,
            written.returns, written.meaning.parameters,
            written.specifiers.constexpr_.kind);
    if (!written.static_)
        if (Checked checked =
                LinkageRules(context).c_conflict(id, written.name, true);
            !checked)
            return checked.failure();
    Function declared = context.declare_function(
        context.location(id), written.name, written.returns,
        written.meaning.parameters, is_main, written.specifiers.constexpr_.kind,
        written.static_);
    if (!written.static_) {
        LinkageRules(context).declared(declared);
        LinkageRules(context).c_declared(declared);
    }
    AllocationRules(context).recognize(declared);
    if (context.c_linkage()) {
        size_t length = 0;
        const char *spelled = context.spelling(written.name, &length);
        declared.mark_header_instruction(
            context, x86_header_operation({spelled, length}, declared));
        if (std::string_view(spelled, length) == "memcpy" &&
            context.builtin_memcpy() && is_memcpy(context, declared))
            declared.mark_library_builtin(context, BuiltinId::MemCpy);
        /* [impl.clang]: what vadefs.h's va_start and setjmp.h's setjmp call */
        std::string_view name(spelled, length);
        if (name == "__va_start" && context.microsoft_layout())
            declared.mark_library_builtin(context, BuiltinId::VaStart);
        if ((name == "_setjmp" || name == "_setjmpex") &&
            context.microsoft_layout())
            declared.mark_library_builtin(context, BuiltinId::Setjmp);
    }
    if (Checked checked = alloca_declared(written.meaning, declared); !checked)
        return checked.failure();
    if (Checked merged = merge_default_arguments(context, declared,
                                                 written.meaning.parameters);
        !merged)
        return merged.failure();
    return declared;
}

Analysed<Function>
FunctionRules::function_entity(const DeclaratorMeaning &meaning, Type returns,
                               const DeclSpecifiers &specifiers)
{
    SyntaxElement id = meaning.id;
    if (specifiers.auto_storage)
        return context.ill_formed(specifiers.auto_storage, "dcl.stc",
                                  "illegal storage class on function");
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    if (Checked checked = rules.not_thread_local(specifiers); !checked)
        return checked.failure();
    /* [dcl.stc]/8: mutable only on a non-static data member */
    if (specifiers.storage.kind == StorageClass::Mutable)
        return context.ill_formed(specifiers.storage.at, "dcl.stc",
                                  "a mutable function");
    /* [dcl.stc]/4: "There can be no static function declarations within a
       block" */
    if (static_ && context.scope().is_block())
        return context.ill_formed(specifiers.storage.at, "dcl.stc",
                                  "a static function declared in a block");
    if (context.scope().is_block())
        return block_function(meaning, returns, specifiers);
    Optional<Declaration> owner = context.scope().owner();
    bool member = owner && owner->as_class();
    /* [class.static.mfct]/... (clang: "'static' can only be specified
       inside the class definition"): a member declared out of its class
       ([dcl.stc]/4 has static on class members alone) */
    if (member) {
        TemplateDeclarationRules(rules).storage_outside_class(
            specifiers, *owner->as_class(), DeclarationKind::Function);
        static_ = false;
    } else if (Checked checked = no_object_qualifiers(meaning, returns);
               !checked)
        return checked.failure();
    Name name = rules.declared_name(meaning);
    ParameterList parameters = context.parameter_list(meaning.parameters);
    WrittenFunction written{.meaning = meaning,
                            .specifiers = specifiers,
                            .returns = returns,
                            .parameters = parameters,
                            .name = name,
                            .static_ = static_};
    auto is_main = declares_main(written);
    if (!is_main)
        return is_main.failure();
    if (name.is_allocation() && !member)
        if (Checked checked = AllocationRules(context).declaration(
                id, name, returns, parameters, static_, specifiers.inline_);
            !checked)
            return checked.failure();
    bool refused = false;
    if (name.is_operator() || name.is_literal_operator())
        /* (one ill-formed is declared too: [impl.clang], the calls of it are
           no errors of their own) */
        if (Checked checked = OperatorFunctionRules(context).operator_function(
                context.location(id), name, parameters, member, false);
            !checked) {
            if (checked.failure().why != Failure::Diagnosed)
                return checked.failure();
            refused = true;
        }
    LookupResult here = context.declarations_here(name);
    for (auto entry = here.begin(); entry != here.end(); ++entry) {
        auto same = same_function(written, *entry, entry.entry());
        if (!same)
            return same.failure();
        if (!*same)
            continue;
        if (Checked checked = redeclared_function(written, **same); !checked)
            return checked.failure();
        return **same;
    }
    if (auto hidden =
            context.hidden_friend(context.scope(), name, parameters)) {
        if (Checked checked = revealed_friend(written, *hidden); !checked)
            return checked.failure();
        return *hidden;
    }
    auto first = first_declared_function(written, *is_main);
    if (first && refused) {
        Function ill_formed = *first;
        ill_formed.mark_refused(context);
    }
    return first;
}

/* [ext:gnu_library_builtins]: of the C library's signature, void
   *(void *, const void *, size_t) */
static bool is_memcpy(Context &context, Function declared)
{
    ParameterList parameters = declared.parameters();
    if (parameters.size() != 3 || parameters.variadic())
        return false;
    Type pointer = context.pointer_to(Type::fundamental(FundamentalType::Void));
    Type source = context.pointer_to(context.qualified(
        Type::fundamental(FundamentalType::Void), {.const_ = true}));
    const std::array<Type, 3> wanted = {pointer, source,
                                        Type::fundamental(context.size_type())};
    uint32_t i = 0;
    bool same = declared.return_type() == pointer;
    for (Parameter parameter : parameters)
        same = parameter.type.unqualified() == wanted[i++] && same;
    return same;
}

/* [impl.clang]: <malloc.h>'s _alloca with Microsoft's extensions, mangled or
   not, and in a GNU mode <alloca.h>'s alloca, void *(size_t):
   __builtin_alloca, since no library has a function of these */
Checked FunctionRules::alloca_declared(const DeclaratorMeaning &meaning,
                                       Function declared)
{
    Scope region = declared.scope();
    bool c = Declaration(declared).has_c_language_linkage();
    if (region.kind() != ScopeKind::Namespace || (!region.is_global() && !c) ||
        !declared.name().is_identifier() || declared.declared_internal())
        return done;
    size_t length = 0;
    const char *spelled = context.spelling(declared.name(), &length);
    std::string_view name(spelled, length);
    bool microsoft = name == "_alloca" && context.microsoft_extensions();
    if (!microsoft && !(name == "alloca" && c && context.builtin_alloca() &&
                        !context.microsoft_layout()))
        return done;
    Type pointer = context.pointer_to(Type::fundamental(FundamentalType::Void));
    Type size = Type::fundamental(context.size_type());
    ParameterList parameters = declared.parameters();
    bool same = parameters.size() == 1 && !parameters.variadic() &&
                declared.return_type() == pointer &&
                (*parameters.begin()).type.unqualified() == size;
    if (!same && microsoft && c)
        return context.ill_formed(meaning.id, "ext:gnu_library_builtins",
                                  "conflicting types for '{}'",
                                  declared.name());
    if (same)
        declared.mark_library_builtin(context, BuiltinId::Alloca);
    return done;
}

Checked defaults_to_the_end(Context &context, ParameterList parameters)
{
    Failures failed;
    /* /4: "In a given function declaration, each parameter subsequent to a
       parameter with a default argument shall have a default argument
       supplied in this or a previous declaration, unless the parameter was
       expanded from a parameter pack, or shall be a function parameter
       pack." */
    bool defaulted = false;
    for (Parameter parameter : parameters) {
        if (defaulted && !parameter.has_default &&
            !parameter.type.as_pack_expansion())
            failed.add(
                context.ill_formed(parameter.where, "dcl.fct.default",
                                   "missing default argument on parameter"));
        defaulted = defaulted || parameter.has_default;
    }
    if (failed)
        return failed.failed();
    return done;
}

Checked merge_default_arguments(Context &context, Function function,
                                FunctionParameters redeclared)
{
    Failures failed;
    if (Checked added = add_default_arguments(context, function, redeclared);
        !added)
        failed.add(added.failure());
    if (Checked all = defaults_to_the_end(context, function.parameters()); !all)
        failed.add(all.failure());
    if (failed)
        return failed.failed();
    return done;
}

void merge_null_arguments(Context &context, Function function,
                          FunctionParameters redeclared)
{
    if (!redeclared.null_arguments)
        return;
    ParameterList kept = function.parameters();
    auto known = kept.begin();
    uint32_t i = 0;
    for (Parameter later : context.parameter_list(redeclared)) {
        if ((*known).null_argument == NullArgument::Unsaid &&
            later.null_argument != NullArgument::Unsaid)
            function.mark_null_argument(context, i, later.null_argument);
        ++known;
        i++;
    }
}

Checked add_default_arguments(Context &context, Function function,
                              FunctionParameters redeclared)
{
    merge_null_arguments(context, function, redeclared);
    ParameterList kept = function.parameters();
    ParameterList added = context.parameter_list(redeclared);
    auto given = added.begin();
    uint32_t i = 0;
    /* (each parameter's errors are its own) */
    Failures failed;
    for (Parameter parameter : kept) {
        Parameter later = *given;
        ++given;
        uint32_t at = i++;
        /* (the function's own list: nothing to add) */
        if (!later.has_default ||
            later.default_argument == parameter.default_argument)
            continue;
        if (parameter.has_default) {
            failed.add(context.ill_formed(later.where, "dcl.fct.default",
                                          "redefinition of default argument"));
            continue;
        }
        /* /6: "Default arguments for a member function of a class template
           shall be specified on the initial declaration of the member
           function within the class template." */
        if (context.nesting.member_defined &&
            Declaration(function).is_pattern()) {
            failed.add(context.ill_formed(later.where, "dcl.fct.default",
                                          "a default argument added outside "
                                          "the class template"));
            continue;
        }
        context.set_default_argument(function, at, later.default_argument);
    }
    if (failed)
        return failed.failed();
    return done;
}

/* what a declaration of `function` with these parameters says: [except.spec]/8,
   a destructor without a noexcept-specifier has the one its class's subobjects
   give it ([impl.clang]: in a class template the two are compared as
   written) */
static bool declared_non_throwing(Function function, ParameterList parameters)
{
    auto of = function.object_class();
    if (of && !Declaration(*of).is_pattern() &&
        function.name().is_destructor() && !parameters.noexcept_written())
        return destructor_implied_non_throwing(*of);
    return parameters.non_throwing();
}

Checked FunctionRules::same_exception_specification(SyntaxElement id,
                                                    Function earlier,
                                                    ParameterList later,
                                                    bool nothrow)
{
    TemplateRules templates(context);
    /* (a friend's, which waits for the class it is in) */
    if (later.exception_state() == ExceptionState::Unparsed && deferred &&
        deferred->redeclares(id, earlier, later.declared()))
        return done;
    if (Checked known = templates.exception_needed(earlier); !known)
        return known.failure();
    ParameterList first = earlier.parameters();
    bool known = first.exception_state() == ExceptionState::Known;
    bool later_known = later.exception_state() == ExceptionState::Known;
    if (known && later_known) {
        bool later_non_throwing = declared_non_throwing(earlier, later);
        /* [impl.clang]: <mm_malloc.h> declares glibc's posix_memalign again
           without its noexcept: a function of C a system header declared, or
           a builtin, keeps its specification */
        if (first.non_throwing() && !later_non_throwing &&
            Declaration(earlier).has_c_language_linkage() &&
            (context.in_system_header(earlier.where()) ||
             is_library_function(context, earlier.name())))
            return done;
        /* (a defaulted one's is what it calls: [except.spec]/8) */
        bool non_throwing = declared_non_throwing(earlier, first);
        if (earlier.is_defaulted())
            non_throwing = sema2::non_throwing(earlier);
        /* ([ext:gnu_attributes]: the attribute says it as noexcept does, and
           a later declaration may leave it out) */
        if (!later_non_throwing && !nothrow &&
            earlier.symbol_attributes().nothrow && !non_throwing) {
            context.extension_warning(context.location(id),
                                      "missing-exception-spec",
                                      "'{}' is missing exception specification "
                                      "'__attribute__((nothrow))'",
                                      Declaration(earlier));
            context.note(earlier.where(), "previous declaration is here");
            return done;
        }
        non_throwing = non_throwing || earlier.symbol_attributes().nothrow;
        if (non_throwing != (later_non_throwing || nothrow))
            return exception_specification_mismatch(context, id, earlier);
        return done;
    }
    if (first.exception_state() == ExceptionState::Dependent &&
        later.exception_state() == ExceptionState::Dependent) {
        /* [temp.over.link]/5: equivalent expressions */
        switch (templates.equivalent(first.dependent_exception(),
                                     later.dependent_exception())) {
        case Equivalence::Same:
            return done;
        case Equivalence::Different:
            return exception_specification_mismatch(context, id, earlier);
        case Equivalence::Unknown:
            return context.not_yet(id, "except.spec",
                                   "a redeclaration with this dependent "
                                   "exception specification");
        }
    }
    if ((known && later.exception_state() == ExceptionState::Dependent) ||
        (later_known && first.exception_state() == ExceptionState::Dependent))
        return exception_specification_mismatch(context, id, earlier);
    return ExpressionRules(context).exception_unknown(context.location(id),
                                                      earlier);
}

/* clang's messages of a redeclaration whose exception specification is
   not the earlier one's */
static Failed exception_specification_mismatch(Context &context,
                                               SyntaxElement id,
                                               Function earlier)
{
    Failed failed = Failed();
    if (earlier.parameters().exception_state() == ExceptionState::Known &&
        earlier.parameters().non_throwing())
        failed = context.ill_formed(
            id, "except.spec",
            "'{}' is missing exception specification 'noexcept'",
            Declaration(earlier));
    else
        failed = context.ill_formed(id, "except.spec",
                                    "exception specification in declaration "
                                    "does not match previous {}",
                                    "declaration");
    context.note(earlier.where(), "previous declaration is here");
    return failed;
}

} // namespace cplusplus::sema2
