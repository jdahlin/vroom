/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"

#include <algorithm>
#include <array>
#include <string_view>
#include "linkage.h"
#include "../context/encodable.h"
#include "../context/equivalence.h"
#include "../context/restore.h"
#include "../context/specializations.h"
#include "../model/type-trait.h"

#include "common/fail.h"
#include "common/keep-extremum.h"
#include "frontend/cplusplus/print.h"

#include <array>
#include <ranges>
#include <string.h>

namespace cplusplus::sema2
{

/* its `i`th argument is char */
static bool is_char(Specialization s, uint32_t i)
{
    return s.argument(i).kind == TemplateArgumentKind::Type &&
           s.argument_type(i) == Type::fundamental(FundamentalType::Char);
}

/* the arguments written after the name of `entity`: `dependent`'s, or a
   class template specialization's */
static Optional<Specialization>
written_specialization(Declaration entity, Optional<Specialization> dependent)
{
    if (dependent)
        return dependent;
    if (auto c = entity.as_class())
        return c->specialization();
    return none_value;
}
static constexpr std::array<char, 13> unnamed_namespace = {"_GLOBAL__N_1"};

/*
 * [abi:mangling-structure]: the section exempts the names of entities with
 * C language linkage and of variables of the global namespace: their
 * symbol is the identifier.  main is not mangled either: its symbol is the
 * one the C run time calls ([basic.start.main]/1; every Itanium
 * implementation spells it main).
 */
bool Mangler::is_exempt(Declaration entity) const
{
    /* [dcl.link]/1: C language linkage, of external linkage */
    if (entity.has_c_symbol() && !entity.symbol_attributes().overloadable)
        return true;
    if (auto function = entity.as_function())
        return function->is_main();
    /* (a variable template's specialization is named by its template-id) */
    if (auto variable = entity.as_variable();
        variable && variable->specialization())
        return false;
    /* (a structured binding declaration's variable has no name) */
    if (Context::is_bound_variable(entity))
        return false;
    /* ([impl.clang]: a variable with abi tags is mangled) */
    if (!entity.scope().is_global() || entity.declared_internal() ||
        entity.abi_tag() || module_member(entity))
        return false;
    auto variable = entity.as_variable();
    return !variable || !type_has_tags(variable->type());
}

void Mangler::implicit_member_symbol(Class c, itanium::Terminal variant)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    implicit_member_encoding(c, variant);
}

/* the class or enumeration of a block that `entity` is or is in; a closure
   type is named by its context: in the initializer of a data member of a
   local class it is in that class, _ZZ1fvEN1S1mMUlvE_E */
static Optional<Declaration> local_class(Declaration entity)
{
    auto local = entity.local_type();
    if (local)
        if (auto c = local->as_class(); c && c->is_closure()) {
            auto within = c->closure()->context();
            if (within && (within->as_data_member() || within->as_class()))
                return local_class(*within);
            return none_value;
        }
    return local;
}

void Mangler::implicit_member_encoding(Class c, itanium::Terminal variant)
{
    auto local = local_class(c);
    if (auto closure = local_closure(c)) {
        closure_scope(*closure);
        local = none_value;
    } else if (local) {
        local_function(*local);
    }
    writer.write(itanium::Terminal::NNestedName);
    prefix(c);
    writer.write(variant);
    writer.write(itanium::Terminal::EEnd);
    if (local)
        local_discriminator(*local);
    writer.write(itanium::Builtin::Void);
}

void Mangler::call_offset(int64_t constant, int64_t entry)
{
    if (entry)
        writer.write(itanium::Terminal::VVirtualOffset);
    else
        writer.write(itanium::Terminal::HNonVirtualOffset);
    writer.signed_number(constant);
    writer.write(itanium::Terminal::Underscore);
    if (!entry)
        return;
    writer.signed_number(entry);
    writer.write(itanium::Terminal::Underscore);
}

/* a covariant thunk's adjustments of `this`, then of the result */
void Mangler::thunk_symbol(Optional<Function> function, Class of,
                           itanium::Terminal variant, const Thunk &thunk)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::TThunk);
    if (thunk.adjusts_result())
        writer.write(itanium::Terminal::CCovariant);
    call_offset(thunk.this_constant, thunk.this_entry);
    if (thunk.adjusts_result())
        call_offset(thunk.result_constant, thunk.result_entry);
    if (!function) {
        implicit_member_encoding(of, variant);
        return;
    }
    deleting_destructor = variant == itanium::Terminal::D0DeletingDestructor;
    complete_constructor = variant == itanium::Terminal::D1CompleteDestructor;
    encoding(*function);
}

void Mangler::construction_vtable_symbol(Class c, uint64_t offset, Class base)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::TCConstructionVirtualTable);
    type(Type::of_class(c));
    writer.number(offset);
    writer.write(itanium::Terminal::Underscore);
    type(Type::of_class(base));
}

/* [abi:mangling-special-vtables]: the <special-name> of a virtual table
   (TV <type>), a typeinfo structure (TI <type>) and a typeinfo name (TS
   <type>) */
void Mangler::special_symbol(itanium::Terminal which, Class c)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(which);
    type(Type::of_class(c));
}

TypeInfoName::TypeInfoName(Context &context, Type type)
{
    Mangler mangler(context, encoding.get());
    mangler.type_name(type);
    names_unit_local = mangler.unit_local();
}

TypeInfoName::TypeInfoName(std::string_view encoding)
{
    common::buffer_append(this->encoding.get(), encoding.data(),
                          encoding.size());
}

/* (the <type> is the first of both encodings: its substitutions are
   numbered alike) */
void TypeInfoName::symbol(itanium::Terminal which, OwnedBuffer &out) const
{
    itanium::Writer writer(out.get());
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(which);
    common::buffer_append(out.get(), encoding.data(), encoding.size());
}

void Mangler::type_name(Type of)
{
    type(of);
}

void Mangler::symbol(Declaration entity)
{
    named_at = entity.where();
    if (auto variable = entity.as_variable();
        variable && variable->parameter_object()) {
        writer.write(itanium::Terminal::UnderscoreZMangledName);
        parameter_object(*variable);
        return;
    }
    /* [ext:gnu_asm_labels]: the name given, as it is */
    if (auto label = entity.symbol_attributes().asm_label) {
        size_t length = 0;
        const char *given = context.spelling(*label, &length);
        common::buffer_append(out, given, length);
        return;
    }
    if (is_exempt(entity)) {
        size_t length = 0;
        const char *identifier =
            context.spelling(Context::symbol_name(entity), &length);
        common::buffer_append(out, identifier, length);
        return;
    }
    mangled_name(entity);
}

/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *     <discriminator> ::= _ <non-negative number>
 *
 * "the first occurrence of an entity name is not given a discriminator,
 * the second _0, the third _1"; the name is a <mangled-name>'s <encoding>
 * (a <data name>)
 */
void Mangler::local_symbol(Function function, Declaration entity,
                           uint32_t earlier)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    find_derived_tags(entity, function);
    function_scope(function);
    unqualified_name(entity);
    if (earlier)
        writer.discriminator(earlier - 1);
}

/* Z <function encoding> E */
void Mangler::function_scope(Function function)
{
    size_t used = written_tags.used.size();
    size_t spelled = written_tags.spelled.size();
    writer.write(itanium::Terminal::ZLocalName);
    function_encoding(function);
    /* [impl.clang]: the entity in it has the tags the encoding spells, not
       those of the namespaces it names */
    written_tags.used.truncate(used);
    for (size_t i = spelled; i < written_tags.spelled.size(); i++)
        written_tags.used.append(written_tags.spelled[i]);
    writer.write(itanium::Terminal::EEnd);
}

/* whether two types are written alike: the same type, or template
   parameters of one index ([abi:mangle.template-param]: <template-param>
   has no depth, and the parameters of a generic lambda in a template's
   instantiation follow none of the template's), through pointers,
   references and arrays */
static bool written_alike(Type a, Type b)
{
    if (a == b)
        return true;
    if (!(a.qualifiers() == b.qualifiers()) || !a.is_dependent() ||
        !b.is_dependent())
        return false;
    if (auto x = a.as_reference()) {
        auto y = b.as_reference();
        return y && x->is_lvalue() == y->is_lvalue() &&
               written_alike(x->referred(), y->referred());
    }
    if (auto x = a.as_pointer()) {
        auto y = b.as_pointer();
        return y && written_alike(x->pointee(), y->pointee());
    }
    if (auto x = a.as_array()) {
        auto y = b.as_array();
        return y && x->has_bound() && y->has_bound() &&
               x->bound() == y->bound() &&
               written_alike(x->element(), y->element());
    }
    /* (an array's cv-qualifiers are its elements') */
    if (b.as_array())
        return false;
    auto p = a.unqualified().as_template_parameter();
    auto q = b.unqualified().as_template_parameter();
    return p && q && p->index == q->index;
}

Optional<Closure> Mangler::local_closure(Declaration entity)
{
    Optional<Declaration> at = entity;
    while (at) {
        if (auto c = at->as_class(); c && c->is_closure()) {
            Closure closure = *c->closure();
            auto within = closure.context();
            /* (not a default argument's that the unit alone has: it is as
               a namespace's) */
            if (within && within->as_function() &&
                !(closure.default_argument_of() &&
                  !Context::closure_numbered(closure)))
                return closure;
        }
        Scope region = at->scope().outside_template_parameters();
        at = region.owner();
    }
    return none_value;
}

/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *
 * [abi:closure-types]:
 *
 *     <local-name> ::= Z <function encoding> Ed [ <parameter number> ] _ <entity name>
 *
 * of a closure type of the function, or a member of one
 */
void Mangler::local_name(Closure closure, Declaration entity,
                         Optional<Specialization> dependent)
{
    closure_scope(closure);
    if (entity == Declaration(closure.type()))
        entity_name(entity, dependent);
    else
        nested_name(entity, dependent);
}

/* ... what its <entity name> follows */
void Mangler::closure_scope(Closure closure)
{
    function_scope(*closure.context()->as_function());
    if (uint32_t parameter = closure.default_argument_of()) {
        writer.write(itanium::Terminal::DDefaultArgument);
        if (parameter > 1)
            writer.number(parameter - 2);
        writer.write(itanium::Terminal::Underscore);
    }
}

static bool same_signature(Closure a, Closure b)
{
    ParameterList x = a.call_function()->parameters();
    ParameterList y = b.call_function()->parameters();
    if (x.size() != y.size() || x.variadic() != y.variadic())
        return false;
    bool alike = true;
    for (auto [p, q] : std::views::zip(x, y))
        alike =
            alike && written_alike(p.type.unqualified(), q.type.unqualified());
    return alike;
}

/* [abi:closure-types]: whether two closures' <lambda-sig>s begin with the
   same <template-param-decl>s and requires-clause */
bool Mangler::same_template_head(Closure a, Closure b) const
{
    auto x = a.call_operator()->as_template();
    auto y = b.call_operator()->as_template();
    if (!x || !y)
        return !x && !y;
    Template first = x->constraints_written();
    Template second = y->constraints_written();
    if (!same_constraint(first.requires_clause(), second.requires_clause()))
        return false;
    uint32_t i = 0;
    uint32_t j = 0;
    while (true) {
        while (i < first.parameter_count() && first.parameter(i).invented)
            i++;
        while (j < second.parameter_count() && second.parameter(j).invented)
            j++;
        if (i == first.parameter_count() || j == second.parameter_count())
            return i == first.parameter_count() &&
                   j == second.parameter_count();
        TemplateParameter p = first.parameter(i++);
        TemplateParameter q = second.parameter(j++);
        if (p.kind != q.kind || p.pack != q.pack ||
            !same_constraint(constraint_of(p), constraint_of(q)))
            return false;
        if (p.kind == TemplateParameterKind::NonType && p.type != q.type)
            return false;
    }
}

/* whether `closure`, of a class's member declaration, is in a
   requires-expression of it: that one's region is a block of no function */
static bool in_requires_expression(Closure closure)
{
    auto context = closure.context();
    if (!context || !context->as_class())
        return false;
    Scope region = Declaration(closure.type()).scope();
    return region.outside_template_parameters().is_block();
}

/*
 * [abi:closure-types]:
 *
 *     <closure-type-name> ::= Ul <lambda-sig> E [ <nonnegative number> ] _
 *     <lambda-sig> ::= <parameter type>+
 *
 * "The number is omitted for the first closure type with a given
 * <lambda-sig> in a given context; it is n-2 for the nth closure type (in
 * lexical order) with that same <lambda-sig> and context."; [impl.clang]:
 * one unique to the translation unit is the <source-name> $_N, and a
 * generic lambda's <lambda-sig> begins with its written template
 * parameters' <template-param-decl>s
 */
void Mangler::closure_type_name(Closure closure)
{
    if (!context.closure_numbered(closure)) {
        names_unit_local = true;
        OwnedBuffer written;
        print(written.get(), "$_",
              static_cast<unsigned long long>(
                  context.unit_number(closure.type())));
        writer.source_name(written.data(), written.size());
        return;
    }
    /* [impl.clang] (the ABI's later <closure-prefix>): in the initializer of
       a variable or data member, its name and M */
    if (auto entity = closure.context();
        !entity->as_function() && !entity->as_class()) {
        /* (a variable template's specialization: its arguments too) */
        source_name(entity->name());
        if (auto variable = entity->as_variable())
            if (auto made = variable->specialization()) {
                candidates.append({.declaration = made->of().index()});
                template_args(*made);
            }
        writer.write(itanium::Terminal::MClosurePrefix);
        candidates.append({.declaration = entity->index()});
    }
    writer.write(itanium::Terminal::UlClosureType);
    if (auto generic = closure.call_operator()->as_template())
        for (uint32_t i = 0; i < generic->parameter_count(); i++) {
            TemplateParameter parameter = generic->parameter(i);
            if (parameter.invented)
                continue;
            /* (an instantiation's parameters keep their pattern's
               type-constraints and requires-clause) */
            parameter.type_constraint =
                generic->constraints_written().parameter(i).type_constraint;
            template_param_decl(parameter);
        }
    /* [impl.clang]: its requires-clause after them */
    if (auto generic = closure.call_operator()->as_template())
        if (auto clause = generic->constraints_written().requires_clause()) {
            Restore<bool> levels(in_constraint, true);
            writer.write(itanium::Terminal::QRequiresClause);
            expression(*clause);
        }
    bare_function_type(*closure.call_function());
    writer.write(itanium::Terminal::EEnd);
    /* [impl.clang]: one of a requires-expression has no number, nor do the
       others count it */
    uint64_t earlier = 0;
    Optional<Closure> before = closure.previous();
    if (in_requires_expression(closure))
        before = none_value;
    for (auto other = before; other; other = other->previous())
        if (!in_requires_expression(*other) &&
            other->default_argument_of() == closure.default_argument_of() &&
            other->call_operator() && same_signature(*other, closure) &&
            same_template_head(*other, closure))
            earlier++;
    if (earlier)
        writer.number(earlier - 1);
    writer.write(itanium::Terminal::Underscore);
}

/* the <function encoding> of a <local-name> */
void Mangler::function_encoding(Function function)
{
    /* [impl.clang] (and GCC): the encoding of main, and of a function of C
       language linkage, is its name alone, as its symbol is
       ([abi:mangling-structure] exempts it): _ZZ4mainE1k; of a constructor
       or destructor, the complete object one's */
    if (is_exempt(function)) {
        name(function);
        return;
    }
    Restore<bool> complete(complete_constructor, true);
    Restore<bool> deleting(deleting_destructor, false);
    encoding(function);
}

/* [abi:mangling-scope]: a <local-name>: the entity relative to the
   closest function around it */
void Mangler::local_name(Declaration entity, Declaration local,
                         Optional<Specialization> dependent)
{
    local_function(local);
    if (entity == local)
        unqualified_name(entity);
    else
        nested_name(entity, dependent);
    local_discriminator(local);
}

/* ... Z <function encoding> E, of the function `local` is a class or
   enumeration of */
void Mangler::local_function(Declaration local)
{
    auto function = local.scope().function();
    if (!function) {
        context.not_yet(local.where(), "abi:mangling-scope",
                        "a local class of a template in a mangled name");
        return;
    }
    function_scope(*function);
}

/* ... its <discriminator> (an unnamed one's number is in its name) */
void Mangler::local_discriminator(Declaration local)
{
    if (local.name() == Name(0))
        return;
    /* [impl.clang]: one of this translation unit alone, which no other names,
       is numbered as its members are met: of a function of external linkage
       by its body's uses, of another by the classes' definitions */
    uint32_t number = 0;
    if (finding_tags)
        return;
    bool unit = has_local_symbol(local);
    if (unit && !has_local_symbol(*local.scope().function()))
        number = context.local_unit_number(local);
    else
        number = context.local_number(local, unit);
    if (number)
        writer.discriminator(number - 1);
}

/*
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 */
void Mangler::mangled_name(Declaration entity)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    encoding(entity);
}

/*
 * [abi:mangling-structure]:
 *
 *     <encoding> ::= <function name> <bare-function-type>
 *                ::= <data name>
 *                ::= <special-name>
 */
void Mangler::encoding(Declaration entity)
{
    Restore<Optional<Declaration>> outer(derived_for);
    Restore<bool> outer_type(type_tagged);
    OwnedArray<Name> outer_tags = std::move(derived_tags);
    find_derived_tags(entity, none_value);
    encoding_with_tags(entity);
    derived_tags = std::move(outer_tags);
}

void Mangler::encoding_with_tags(Declaration entity)
{
    /* [impl.clang]: a template parameter object, TA and its value */
    if (auto object = entity.as_variable();
        object && object->parameter_object()) {
        parameter_object(*object);
        return;
    }
    /* [impl.clang] (and GCC): the encoding of a function that the section
       exempts, in another's symbol, is its name alone */
    if (entity.as_function() && is_exempt(entity)) {
        name(entity);
        return;
    }
    if (auto function = entity.as_function()) {
        if (auto specialization = function->specialization()) {
            specialization_encoding(*specialization, *function);
            return;
        }
        /* a constructor template's specialization inherited: as the
           template, of the derived class */
        Function inherited = *function;
        while (auto from = inherited.inherited_from())
            inherited = *from;
        if (auto specialization = inherited.specialization()) {
            specialization_encoding(*specialization, inherited, function);
            return;
        }
    }
    /* (a variable template's specialization: its template's name and
       arguments) */
    if (auto variable = entity.as_variable())
        if (auto specialization = variable->specialization()) {
            name(specialization->of(), *specialization);
            return;
        }
    name(entity);
    if (auto function = entity.as_function()) {
        Restore<bool> plain(plain_signature, plain_signature || type_tagged);
        enable_if_qualifier(*function);
        bare_function_type(*function);
        /* ([impl.clang]: an explicit specialization of a class template's
           member is written without the member's) */
        if (function->explicitly() != Explicitly::Specialized)
            requires_clause(function->trailing_requires_clause(), *function);
    }
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <unscoped-template-name> <template-args>
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <template-prefix> <template-args> E
 *     <unscoped-template-name> ::= <unscoped-name>
 *                              ::= <substitution>
 *
 * [abi:mangle.function-type]: "the return types of template functions
 * are encoded" (the first <type> of the <bare-function-type>); the
 * signature is the template's, its parameters written T_, T0_, ...
 * ([abi:mangle.template-param])
 */
void Mangler::specialization_encoding(Specialization specialization,
                                      Function made,
                                      Optional<Function> inheriting)
{
    Template of = specialization.of();
    Function pattern = *of.pattern()->as_function();
    /* [impl.clang]: a generic closure type's static __invoke and its
       conversion function are written as specializations of its
       operator() */
    Function named = pattern;
    if (!(made.name() == pattern.name()))
        named = made;
    Restore<uint16_t> signature(signature_depth, of.depth());
    Restore<Optional<Function>> own(signature_of, pattern);
    Restore<Optional<Template>> parameters_of(signature_template, of);
    Scope region = of.scope();
    if (inheriting)
        region = inheriting->scope();
    /* (a generic lambda's operator() in a function, or in the initializer of
       a data member of a local class) */
    Optional<Declaration> local;
    if (auto closure = local_closure(of))
        closure_scope(*closure);
    else if (region.outside_template_parameters().owner())
        local = local_class(*region.outside_template_parameters().owner());
    if (local)
        local_function(*local);
    bool nested = !region.is_global() && !is_std(region);
    /* [impl.clang]: of a friend template defined in a class, one whose
       constraint names a parameter of a template around it is member-like
       ([temp.friend]/9): F <unqualified-name>, in a <nested-name> of its
       class.  A trailing requires-clause alone makes the name a
       <nested-name> too, of the namespace's (N 1f E in the global one); in
       the global namespace and ::std a member-like one without it stays an
       <unscoped-template-name> */
    Function declared = pattern;
    if (auto defined = of.definition().pattern())
        declared = *defined->as_function();
    Optional<Class> member_like;
    if (declared.friend_constraint_enclosing())
        member_like = declared.friend_of_instance();
    if (of.constraints_written().trailing_requires_clause() &&
        (declared.friend_of_instance() || declared.is_befriended_pattern()))
        nested = true;
    if (nested) {
        writer.write(itanium::Terminal::NNestedName);
        /* [abi:mangle.name]: a member function template's
           <CV-qualifiers> */
        if (named.object_class()) {
            cv_qualifiers(named.object_qualifiers());
            ref_qualifier(named.ref_qualifier());
        } else if (named.has_explicit_object()) {
            writer.write(itanium::Terminal::HExplicitObject);
        }
    }
    /* [abi:mangling-compression]: "<unscoped-template-name>" and
       "<template-prefix>" are substitution candidates: one written before,
       as in an <expr-primary> of an earlier specialization, stands for the
       whole */
    if (!is_candidate(of) || !substitution(of)) {
        if (nested && member_like)
            prefix(*member_like);
        else if (nested && !region.is_global())
            prefix(*region.owner());
        else if (!nested && is_std(region))
            writer.write(itanium::Terminal::StStdPrefix);
        if (member_like)
            writer.write(itanium::Terminal::FMemberLikeFriend);
        /* [impl.clang]: a nested template's name has no tag from its type */
        if (nested)
            derived_for = none_value;
        unqualified_name(inheriting.value_or(named));
        candidates.append({.declaration = of.index()});
    }
    /* [impl.clang]: the constraints of a generic lambda's head are part of
       its closure type's name alone */
    Optional<Template> constrained = of;
    if (auto c = pattern.object_class(); c && c->is_closure())
        constrained = none_value;
    template_args(specialization, constrained);
    if (nested)
        writer.write(itanium::Terminal::EEnd);
    if (local)
        local_discriminator(*local);
    Restore<bool> plain(plain_signature, plain_signature || type_tagged);
    enable_if_qualifier(made);
    /* (a generic closure type's: its pattern is the operator()'s) */
    if (named.name().is_conversion() && !pattern.name().is_conversion()) {
        bare_function_type(named);
        return;
    }
    /* [abi:mangle.function-type]: "The exceptions mentioned in (1) and (2)
       above, for which the return type is never included, are":
       "Constructors.", conversion operator functions */
    if (!pattern.is_constructor() && !pattern.name().is_conversion())
        type(pattern.declared_return_type());
    {
        Restore<bool> parameters(in_parameters, true);
        bare_function_type(pattern);
    }
    /* [impl.clang]: a trailing requires-clause, Q <expression> after the
       function's type */
    Restore<bool> specialized(in_specialized_head,
                              !(of.constraints_written() == of.origin()));
    requires_clause(of.constraints_written().trailing_requires_clause(),
                    pattern);
}

void Mangler::requires_clause(Optional<Expression> trailing, Function of)
{
    /* (as of a decltype's operand) */
    Restore<bool> named_before(names_unit_local, names_unit_local);
    if (!trailing)
        return;
    Restore<bool> levels(in_constraint, true);
    Restore<Optional<Class>> within(clause_class, none_value);
    if (auto owner = of.scope().owner())
        clause_class = owner->as_class();
    /* (a class template's member's names its own parameters) */
    Restore<Optional<Function>> own(signature_of, of);
    writer.write(itanium::Terminal::QRequiresClause);
    expression(*trailing);
}

/*
 * [abi:mangle.template-arg]:
 *
 *     <template-args> ::= I <template-arg>+ E
 *     <template-arg> ::= <type>
 *                    ::= <expr-primary>
 *
 * [abi:mangling.literal]: "<expr-primary> ::= L <type> <value number> E",
 * "false and true ... are encoded as 0 and 1"
 */
/* its encoding is an <expr-primary>, "<template-arg> ::= <expr-primary>" */
static bool is_primary(Expression e)
{
    while (e.kind() == ExpressionKind::LvalueToRvalue ||
           (e.kind() == ExpressionKind::Conversion && !e.is_explicit()))
        e = e.operand();
    return e.kind() == ExpressionKind::Literal ||
           e.kind() == ExpressionKind::Enumerator ||
           (e.kind() == ExpressionKind::SizeOf && !e.is_value_dependent() &&
            !e.counts_pack()) ||
           (e.kind() == ExpressionKind::Name && e.named().as_variable() &&
            e.named().scope().kind() != ScopeKind::Block);
}

void Mangler::template_arg(TemplateArgument argument, bool exact)
{
    /* [abi:mangling-type]: "<type> ::= Dp <type>  # pack expansion" */
    if (argument.expansion && argument.kind == TemplateArgumentKind::Type) {
        type(context.pack_expansion(context.bound_type(argument.type)));
        return;
    }
    if (argument.expansion && argument.kind != TemplateArgumentKind::Expression)
        writer.write(itanium::Terminal::DpPackExpansion);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
        type(context.bound_type(argument.type));
        return;
    case TemplateArgumentKind::Value:
        value_argument(context.bound_type(argument.type),
                       context.value_of(argument), exact);
        return;
    /* [abi:mangle.template-arg]: "<template-arg> ::= X <expression>
       E", of a template parameter its <template-param> */
    case TemplateArgumentKind::Expression: {
        /* (as of a decltype's operand) */
        Restore<bool> named_before(names_unit_local, names_unit_local);
        if (!argument.expansion &&
            is_primary(context.expression(*argument.dependent))) {
            expression(context.expression(*argument.dependent));
            return;
        }
        writer.write(itanium::Terminal::XTemplateArgExpression);
        if (argument.expansion)
            writer.write(itanium::Terminal::SpPackExpansionExpression);
        expression(context.expression(*argument.dependent));
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    case TemplateArgumentKind::Template:
        template_name(context.named_template(argument));
        return;
    /* [impl.clang]: an <unresolved-name>, sr <type> <source-name> */
    case TemplateArgumentKind::DependentTemplate: {
        Type member = context.bound_type(argument.type);
        if (template_prefix(member))
            return;
        auto named = member.as_dependent_name();
        unresolved_scope(named->qualifier, {});
        source_name(named->name);
        /* (and a candidate, as a <template-prefix> of it is) */
        candidates.append({.is_type = true,
                           .type = argument.type,
                           .leveled = in_constraint,
                           .signature_depth = signature_depth,
                           .prefix = true});
        return;
    }
    /* [abi:mangle.template-arg]: "<template-arg> ::= J <template-arg>*
       E", an argument pack */
    case TemplateArgumentKind::Pack:
        writer.write(itanium::Terminal::JTemplateArgPack);
        for (TemplateArgument element : context.elements(argument).arguments())
            template_arg(element, exact);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
}

/* [abi:mangle.template-arg]: a template template-argument, the <name> of
   its template, a <type> ([abi:mangling-type]: "<class-enum-type> ::=
   <name>", "<type> ::= <template-param>") and a substitution candidate */
void Mangler::template_name(Template of)
{
    if (auto position = of.parameter_position()) {
        template_parameter(*position, true);
        return;
    }
    if (substitution(of))
        return;
    Scope region = of.scope();
    if (region.is_global() || is_std(region)) {
        if (is_std(region))
            writer.write(itanium::Terminal::StStdPrefix);
        unqualified_name(of);
    } else {
        writer.write(itanium::Terminal::NNestedName);
        prefix(*region.owner());
        unqualified_name(of);
        writer.write(itanium::Terminal::EEnd);
    }
    candidates.append({.declaration = of.index()});
}

/* [abi:mangle.template-param]: "<template-param> ::= T_  # first template
   parameter", "::= T <parameter-2 non-negative number> _", a template
   template-parameter's a substitution candidate */
void Mangler::template_parameter(TemplateParameterPosition position,
                                 bool names_template)
{
    TemplateParameterPosition encoded = encoded_position(position);
    /* [abi:mangling-compression]: a pack of an enclosing class template in
       an expansion of the function template's own packs too, which its
       class's arguments do not expand (an extension of clang's and GCC's:
       _SUBSTPACK_) */
    bool enclosing =
        !in_constraint && position.pack && position.depth < signature_depth;
    /* (no parameter written by its index) */
    if (enclosing)
        encoded = {.depth = UINT16_MAX, .index = position.index, .pack = true};
    /* ([impl.clang]: the name of a member template's template
       template-parameter is another in its constraint) */
    bool leveled = names_template && signature_depth > 0 && in_constraint &&
                   !in_specialized_head;
    for (uint32_t i = 0; i < candidates.size(); i++)
        if (candidates[i].parameter == encoded &&
            candidates[i].names_template == names_template &&
            candidates[i].leveled == leveled) {
            writer.substitution(i);
            return;
        }
    if (enclosing)
        writer.write(itanium::Terminal::UnderscoreSUBSTPACKSubstitutedPack);
    else
        write_parameter(position);
    candidates.append({.leveled = leveled,
                       .parameter = encoded,
                       .names_template = names_template});
}

/* the parameter's place in its own template-head alone, but in a
   constraint */
TemplateParameterPosition
Mangler::encoded_position(TemplateParameterPosition position) const
{
    /* (a pack is another parameter than one that is none) */
    TemplateParameterPosition encoded{.index = position.index,
                                      .pack = position.pack};
    if (in_constraint && !in_specialized_head)
        encoded.depth = position.depth;
    return encoded;
}

/* [abi:mangle.template-param]:
 *
 *     <template-param> ::= T_                                     # first template parameter
 *                      ::= T <parameter-2 non-negative number> _
 *
 * and in a constraint, [impl.clang], TL <L-1> __ or TL <L-1> _ <index-2> _ of
 * a parameter of level L
 */
void Mangler::write_parameter(TemplateParameterPosition position)
{
    TemplateParameterPosition encoded = encoded_position(position);
    if (encoded.depth) {
        writer.write(itanium::Terminal::TLLeveledTemplateParam);
        writer.number(encoded.depth - 1U);
        writer.write(itanium::Terminal::Underscore);
    } else {
        writer.write(itanium::Terminal::TTemplateParam);
    }
    writer.ordinal_underscore(encoded.index);
}

bool Mangler::same_constraint(Optional<Expression> a,
                              Optional<Expression> b) const
{
    if (!a || !b)
        return !a && !b;
    return equivalent(context, *a, *b) == Equivalence::Same;
}

Optional<Expression>
Mangler::constraint_of(const TemplateParameter &parameter) const
{
    if (!parameter.type_constraint)
        return none_value;
    return context.expression(*parameter.type_constraint);
}

/* whether the template template-parameter `parameter` declares the same
   parameters as its argument's template ([impl.clang]: the first of a
   pack's) */
bool Mangler::takes_parameters_of(Template parameter,
                                  const TemplateArgument &argument) const
{
    if (argument.kind == TemplateArgumentKind::Pack) {
        Specialization elements = context.elements(argument);
        return elements.argument_count() &&
               takes_parameters_of(parameter, elements.argument(0));
    }
    Template given = context.named_template(argument);
    if (parameter.parameter_count() != given.parameter_count())
        return false;
    /* (their constraints too, each written with its own parameters) */
    ComparedDepths compared(context, parameter.depth(), given.depth());
    if (!same_constraint(parameter.requires_clause(),
                         given.constraints_written().requires_clause()))
        return false;
    for (uint32_t i = 0; i < parameter.parameter_count(); i++) {
        TemplateParameter a = parameter.parameter(i);
        TemplateParameter b = given.parameter(i);
        if (a.kind != b.kind || a.pack != b.pack ||
            (a.kind == TemplateParameterKind::NonType &&
             equivalent(context, context.bound_type(a.type),
                        context.bound_type(b.type)) != Equivalence::Same))
            return false;
        if (!same_constraint(constraint_of(a), constraint_of(b)))
            return false;
        if (a.kind == TemplateParameterKind::Template &&
            !takes_parameters_of(context.parameter_template(a),
                                 TemplateArgument::of_template(
                                     context.parameter_template(b).index())))
            return false;
    }
    return true;
}

/* [impl.clang] a <template-param-decl>: Ty of a type parameter, or Tk
   <type-constraint> of a constrained one, Tn <type> of a non-type one, Tt
   <template-param-decl>* [Q <requires-clause expression>] E of a template
   one, each Tp before it of a pack */
void Mangler::template_param_decl(const TemplateParameter &parameter)
{
    /* (each parameter that the expansion of a pack made) */
    if (parameter.expanded) {
        for (TemplateArgument element :
             context.specialization(*parameter.expanded).arguments()) {
            TemplateParameter one = parameter;
            one.expanded = none_value;
            one.pack = false;
            if (parameter.kind == TemplateParameterKind::NonType)
                one.type = element.type;
            else
                one.template_ = element.template_index();
            template_param_decl(one);
        }
        return;
    }
    if (parameter.pack)
        writer.write(itanium::Terminal::TpPackParameterDecl);
    switch (parameter.kind) {
    case TemplateParameterKind::Type:
        if (auto constraint = constraint_of(parameter)) {
            Restore<bool> levels(in_constraint, true);
            writer.write(itanium::Terminal::TkConstrainedParameterDecl);
            concept_name(*constraint);
            return;
        }
        writer.write(itanium::Terminal::TyTypeParameterDecl);
        return;
    case TemplateParameterKind::NonType:
        writer.write(itanium::Terminal::TnNonTypeParameterDecl);
        non_type_parameter_type(parameter);
        return;
    case TemplateParameterKind::Template:
        writer.write(itanium::Terminal::TtTemplateParameterDecl);
        for (TemplateParameter own :
             context.parameter_template(parameter).parameters())
            template_param_decl(own);
        if (auto clause =
                context.parameter_template(parameter).requires_clause()) {
            Restore<bool> levels(in_constraint, true);
            writer.write(itanium::Terminal::QRequiresClause);
            Restore<bool> head(in_template_head, true);
            expression(*clause);
        }
        writer.write(itanium::Terminal::EEnd);
        return;
    }
}

/* the type a non-type template-parameter is declared with */
void Mangler::non_type_parameter_type(const TemplateParameter &parameter)
{
    Restore<Optional<Expression>> constrained(placeholder_constraint,
                                              none_value);
    if (parameter.type_constraint)
        placeholder_constraint = context.expression(*parameter.type_constraint);
    type(context.bound_type(parameter.type));
}

/* the qualifier and name of a member of a dependent type, and the
   arguments of its template-id; of one with arguments, the
   <template-prefix> before them is a substitution candidate of its own */
void Mangler::dependent_member(const Type::DependentNameParts &parts)
{
    if (!parts.arguments) {
        nested_prefix(parts.qualifier);
        source_name(parts.name);
        return;
    }
    Type named = context.dependent_name_type(parts.qualifier, parts.name, {});
    if (!template_prefix(named)) {
        nested_prefix(parts.qualifier);
        source_name(parts.name);
        candidates.append({.is_type = true,
                           .type = named.stored(),
                           .leveled = in_constraint,
                           .signature_depth = signature_depth,
                           .prefix = true});
    }
    written_args(context.specialization(*parts.arguments), 0, UINT32_MAX);
}

/* ... `named` written before as a <template-prefix> */
bool Mangler::template_prefix(Type named)
{
    if (in_full)
        return false;
    /* (as substitution() has it) */
    bool levels = named.is_dependent() && signature_depth > 0;
    Restore<bool> by_index(context.equivalent_by_index, !in_constraint);
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.prefix &&
            (!levels || candidate.leveled == in_constraint) &&
            equivalent(context, context.bound_type(candidate.type), named) ==
                Equivalence::Same) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    return false;
}

void Mangler::dependent_unqualified(const Type::DependentNameParts &parts)
{
    source_name(parts.name);
    if (parts.arguments)
        written_args(context.specialization(*parts.arguments), 0, UINT32_MAX);
}

void Mangler::written_args(Specialization written, uint32_t from,
                           uint32_t count, Optional<Expression> id)
{
    common::keep_min(count, written.written_argument_count());
    writer.write(itanium::Terminal::ITemplateArgs);
    for (uint32_t i = from; i < count; i++) {
        TemplateArgument argument = written.argument(i);
        if (argument.kind == TemplateArgumentKind::Value &&
            written.of().is_concept()) {
            auto value = context.written_value(written.index(), i);
            if (id)
                value = context.written_value(*id, i);
            if (value && encodable(context, *value))
                argument = TemplateArgument::of_expression(value->type(),
                                                           value->index());
        }
        if (argument.kind != TemplateArgumentKind::Pack) {
            template_arg(argument);
            continue;
        }
        for (TemplateArgument element : written.elements(i).arguments())
            template_arg(element);
    }
    writer.write(itanium::Terminal::EEnd);
}

void Mangler::template_args(Specialization specialization,
                            Optional<Template> constrained, uint32_t from)
{
    /* (a member template's constraints are its declaration's in the class
       template, [temp.constr.decl]) */
    Optional<Template> declared;
    Restore<bool> specialized(in_specialized_head, false);
    if (constrained) {
        declared = constrained->constraints_written();
        in_specialized_head = !(*declared == constrained->origin());
    }
    /* [impl.clang] the types of a dependent __type_pack_element<N, T...> are
       one argument pack */
    const bool packed = context.builtin_template_of(specialization.of()) ==
                        BuiltinTemplate::TypePackElement;
    writer.write(itanium::Terminal::ITemplateArgs);
    for (uint32_t i = from; i < specialization.argument_count(); i++) {
        if (packed && i == 1)
            writer.write(itanium::Terminal::JTemplateArgPack);
        /* [impl.clang]: <template-arg> ::= Tk <type-constraint> <type>, of
           a parameter declared with a type-constraint */
        if (constrained &&
            declared->parameter(i).kind != TemplateParameterKind::NonType)
            if (auto constraint = declared->parameter(i).type_constraint) {
                Restore<bool> levels(in_constraint, true);
                if (declared->parameter(i).pack)
                    writer.write(itanium::Terminal::TpPackParameterDecl);
                writer.write(itanium::Terminal::TkConstrainedParameterDecl);
                concept_name(context.expression(*constraint));
            }
        /* [impl.clang]: <template-arg> ::= Tn <type> <template-arg>, of a
           function template's non-type parameter whose type depends on
           others (Tp before it: of a pack), or that is a pack of no
           arguments; a template template-parameter unlike its argument */
        if (constrained) {
            TemplateParameter parameter = constrained->parameter(i);
            TemplateArgument argument = specialization.argument(i);
            /* [temp.param]/17 ([impl.clang]): of an expansion of an
               enclosing pack, each element's type */
            bool expanded =
                parameter.kind == TemplateParameterKind::NonType &&
                context.bound_type(parameter.type).as_pack_expansion();
            if (expanded)
                for (TemplateArgument element :
                     context.elements(argument).arguments()) {
                    writer.write(itanium::Terminal::TnNonTypeParameterDecl);
                    type(context.bound_type(element.type));
                }
            if (!expanded && parameter.kind == TemplateParameterKind::NonType &&
                (parameter.type_written_dependent ||
                 context.value_type(parameter).is_dependent() ||
                 (argument.kind == TemplateArgumentKind::Pack &&
                  !context.elements(argument).argument_count())))
                template_param_decl(parameter);
            if (parameter.kind == TemplateParameterKind::Template &&
                (parameter.expanded ||
                 !takes_parameters_of(context.parameter_template(parameter),
                                      argument)))
                template_param_decl(parameter);
        }
        template_arg(specialization.argument(i),
                     static_cast<bool>(constrained));
    }
    /* [impl.clang]: <template-args> ::= I <template-arg>+ Q
       <requires-clause expression> E */
    if (constrained)
        if (Optional<Expression> clause = declared->requires_clause()) {
            Restore<bool> levels(in_constraint, true);
            Restore<bool> named_before(names_unit_local, names_unit_local);
            writer.write(itanium::Terminal::QRequiresClause);
            Restore<bool> head(in_template_head, true);
            expression(*clause);
        }
    if (packed)
        writer.write(itanium::Terminal::EEnd);
    writer.write(itanium::Terminal::EEnd);
}

/* [impl.clang]: <type-constraint> ::= <name> [<template-args>]: the
   concept's name (resolved: St of ::std's, else a <nested-name> of a
   namespace's), the arguments after the constrained parameter */
void Mangler::concept_name(Expression constraint)
{
    concept_name(context.specialization(constraint.written_variable()),
                 constraint);
}

void Mangler::concept_name(Specialization written, Optional<Expression> id)
{
    /* (as of a decltype's operand) */
    Restore<bool> named_before(names_unit_local, names_unit_local);
    Template concept_ = written.of();
    Scope region = concept_.scope();
    bool any = false;
    for (uint32_t i = 1; i < written.written_argument_count(); i++)
        any = any || written.argument(i).kind != TemplateArgumentKind::Pack ||
              written.elements(i).argument_count() != 0;
    bool nested = !is_std(region) && !region.is_global();
    if (nested)
        writer.write(itanium::Terminal::NNestedName);
    /* [abi:mangling-compression]: the name of one with arguments is a
       <template-prefix>, a candidate */
    Declaration named(concept_);
    if (!any || !substitution(named)) {
        if (is_std(region))
            writer.write(itanium::Terminal::StStdPrefix);
        else if (nested)
            prefix(*region.owner());
        module_prefix(named);
        source_name(concept_.name());
        if (any)
            candidates.append({.declaration = named.index()});
    }
    if (any)
        written_args(written, 1, UINT32_MAX, id);
    if (nested)
        writer.write(itanium::Terminal::EEnd);
}

/* [abi:mangling.literal]: "<expr-primary> ::= L <type> <value number> E" */
void Mangler::expr_primary(Type of, ConstantValue held)
{
    writer.write(itanium::Terminal::LExprPrimary);
    type(of);
    FundamentalType representation = of.representation();
    if (has_two_words(representation)) {
        common::Int128 number = context.integer_of(held, representation);
        bool negative = context.is_signed(representation) && number < 0;
        auto magnitude = static_cast<common::UInt128>(number);
        if (negative)
            magnitude = 0 - magnitude;
        writer.value_number(negative, magnitude);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    uint64_t value = held.low;
    unsigned width = context.width(representation);
    if (context.is_signed(representation) && width < 64 &&
        (value >> (width - 1) & 1) != 0)
        value |= ~uint64_t{0} << width;
    if (context.is_signed(representation))
        writer.signed_number(static_cast<int64_t>(value));
    else
        writer.number(value);
    writer.write(itanium::Terminal::EEnd);
}

/* the namespace or class around `closure`, a closure type of no context */
static Scope unit_region(Declaration closure)
{
    Scope region = closure.scope();
    while (region.kind() != ScopeKind::Namespace &&
           region.kind() != ScopeKind::Class)
        region = *region.enclosing();
    return region;
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <nested-name>
 *            ::= <unscoped-name>
 *            ::= <unscoped-template-name> <template-args>
 *            ::= <local-name>
 *
 * a member of the global namespace or of ::std is an <unscoped-name>, of
 * another namespace a <nested-name>
 */
void Mangler::name(Declaration entity, Optional<Specialization> dependent)
{
    if (auto closure = local_closure(entity)) {
        local_name(*closure, entity, dependent);
        return;
    }
    Scope region = entity.scope();
    /* (a closure type of a default argument that no function scopes) */
    if (region.kind() == ScopeKind::FunctionParameters)
        region = region.namespace_or_block();
    /* (the function a template declares, around a local entity that a
       constraint in its body names) */
    while (region.kind() == ScopeKind::TemplateParameters)
        region = *region.enclosing();
    /* [dcl.link]/6: one entity, whatever namespace declares it */
    if ((entity.as_function() || entity.as_variable()) &&
        entity.has_c_language_linkage() && !entity.has_internal_linkage())
        region = context.global_scope();
    /* [impl.clang]: a constrained friend, "member-like"
       ([temp.friend]/9), is F <unqualified-name> of its class (a
       template's: specialization_encoding) */
    if (auto function = entity.as_function();
        function && function->trailing_requires_clause())
        if (auto befriending = function->friend_of_instance()) {
            writer.write(itanium::Terminal::NNestedName);
            prefix(*befriending);
            writer.write(itanium::Terminal::FMemberLikeFriend);
            entity_name(entity, dependent);
            writer.write(itanium::Terminal::EEnd);
            return;
        }
    if (auto c = entity.as_class(); c && c->is_closure()) {
        /* (an inline variable's is a member of the <closure-prefix>) */
        auto within = c->closure()->context();
        /* (a function's default argument's that the unit alone has is as a
           namespace's) */
        if (within && !(c->closure()->default_argument_of() &&
                        !Context::closure_numbered(*c->closure()))) {
            if (auto local = local_class(entity))
                local_name(entity, *local, dependent);
            else
                nested_name(entity, dependent);
            return;
        }
        if (!within)
            region = unit_region(entity);
    }
    if (auto variable = entity.as_variable();
        variable && region.is_block() && variable->is_defined()) {
        function_scope(*region.function());
        unqualified_name(entity);
        if (variable->storage_duration() == StorageDuration::Automatic)
            return;
        if (uint32_t earlier = context.local_static_number(*variable))
            writer.discriminator(earlier - 1);
        return;
    }
    if (auto local = local_class(entity))
        local_name(entity, *local, dependent);
    else if (region.is_global() || is_std(region))
        unscoped_name(entity, dependent);
    else
        nested_name(entity, dependent);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-name> ::= <unqualified-name>
 *                     ::= St <unqualified-name>   # ::std::
 */
void Mangler::unscoped_name(Declaration entity,
                            Optional<Specialization> dependent)
{
    auto with = written_specialization(entity, dependent);
    if (is_std(entity.scope()) && (!with || !is_candidate(with->of())))
        writer.write(itanium::Terminal::StStdPrefix);
    entity_name(entity, dependent);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-template-name> <template-args>
 *     <template-prefix> <template-args>
 *
 * a class template specialization's name: the template's (a
 * substitution candidate, [abi:mangling-compression]) and its arguments;
 * another entity's <unqualified-name>
 */
void Mangler::entity_name(Declaration entity,
                          Optional<Specialization> dependent)
{
    auto specialization = written_specialization(entity, dependent);
    if (!specialization) {
        unqualified_name(entity);
        return;
    }
    Template of = specialization->of();
    if (!substitution(of)) {
        /* (a dependent specialization's tags are its class's; a template
           template-argument has none, [impl.clang]) */
        Optional<Name> tag = entity.abi_tag();
        if (auto pattern = of.pattern(); pattern && entity.as_template())
            tag = pattern->abi_tag();
        unqualified_name_without_tags(entity);
        abi_tags(entity, tag);
        candidates.append({.declaration = of.index()});
    }
    template_args(*specialization);
}

/* the region whose owner is the <prefix> of `entity`: of a closure type in
   the initializer of a variable or data member, that one's
   (<closure-prefix>) */
static Scope enclosing_region(Declaration entity)
{
    auto c = entity.as_class();
    if (!c || !c->is_closure())
        return entity.scope();
    auto within = c->closure()->context();
    if (within && within->as_class())
        return within->as_class()->members();
    if (within && !within->as_function())
        return within->scope();
    /* (in a default argument outside a class or in a requires-expression: no
       context of its own, so the namespace or class it is written in) */
    if (!within)
        return unit_region(entity);
    return entity.scope();
}

/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *
 * the <CV-qualifiers> and <ref-qualifier> of a non-static member function
 */
void Mangler::nested_name(Declaration entity,
                          Optional<Specialization> dependent)
{
    /* [impl.clang]: a nested template's name has no tag from its type */
    if (dependent)
        derived_for = none_value;
    writer.write(itanium::Terminal::NNestedName);
    if (auto function = entity.as_function();
        function && function->object_class()) {
        cv_qualifiers(function->object_qualifiers());
        ref_qualifier(function->ref_qualifier());
    } else if (function && function->has_explicit_object()) {
        writer.write(itanium::Terminal::HExplicitObject);
    }
    Scope region = enclosing_region(entity);
    if (region.is_template_parameters())
        region = *region.enclosing();
    /* (a <template-prefix> written before stands for the whole of it) */
    if (auto with = written_specialization(entity, dependent);
        with && is_candidate(with->of())) {
        entity_name(entity, dependent);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    if (auto owner = region.owner())
        prefix(*owner);
    entity_name(entity, dependent);
    writer.write(itanium::Terminal::EEnd);
}

/*
 * [abi:mangle.name]:
 *
 *     <prefix> ::= <unqualified-name>
 *              ::= <prefix> <unqualified-name>
 *              ::= <substitution>
 *
 * the namespaces and classes around the entity, outermost first; ::std is
 * the <substitution> St ([abi:mangling-compression]).  An inline namespace
 * is written as any other.  Each prefix is a substitution candidate: one
 * written before is its <substitution>.
 */
/* the template-id of the partial specialization `c` is the pattern of */
static Optional<Type> partial_specialization(Class c)
{
    auto primary = c.class_template();
    if (!primary)
        return none_value;
    for (auto partial = primary->first_partial(); partial;
         partial = partial->next_partial())
        if (partial->pattern() == Declaration(c))
            return partial->partial_of();
    return none_value;
}

void Mangler::prefix(Declaration enclosing)
{
    Scope region = enclosing_region(enclosing);
    /* ([impl.clang]: the name alone of a template a member of whose own
       class is named) */
    if (region.is_template_parameters())
        region = *region.enclosing();
    if (is_std(enclosing)) {
        writer.write(itanium::Terminal::StStdPrefix);
        return;
    }
    /* (a partial specialization's own members: its template-id) */
    if (auto c = enclosing.as_class())
        if (auto of = partial_specialization(*c)) {
            nested_prefix(*of);
            return;
        }
    if (substitution(enclosing))
        return;
    /* (a closure type or a class of a function: the <local-name>'s first) */
    bool local = false;
    if (auto c = enclosing.as_class(); c && c->is_closure()) {
        auto within = c->closure()->context();
        local = within && within->as_function();
    }
    auto with = written_specialization(enclosing, none_value);
    if (auto owner = region.owner(); owner && !region.is_global() && !local &&
                                     (!with || !is_candidate(with->of())))
        prefix(*owner);
    entity_name(enclosing);
    candidates.append({.declaration = enclosing.index()});
}

/*
 * [abi:mangling-compression]:
 *
 *     <substitution> ::= S_
 *                    ::= S <seq-id> _
 *
 * "Logically, the substitutable components of a mangled name are
 * considered left-to-right ... each component is numbered": the first is
 * S_, the next S0_
 */
/* [abi:mangling-compression]:
 *
 *     <substitution> ::= Sa # ::std::allocator
 *     <substitution> ::= Sb # ::std::basic_string
 *     <substitution> ::= Ss # ::std::basic_string < char, ::std::char_traits<char>, ::std::allocator<char> >
 *     <substitution> ::= Si # ::std::basic_istream<char,  std::char_traits<char> >
 *     <substitution> ::= So # ::std::basic_ostream<char,  std::char_traits<char> >
 *     <substitution> ::= Sd # ::std::basic_iostream<char, std::char_traits<char> >
 */
Optional<itanium::Terminal> Mangler::abbreviation(Declaration entity) const
{
    if (!is_std(entity.scope()))
        return none_value;
    if (entity.as_template()) {
        if (is_named(entity, "allocator"))
            return itanium::Terminal::SaStdAllocator;
        if (is_named(entity, "basic_string"))
            return itanium::Terminal::SbStdBasicString;
        return none_value;
    }
    auto c = entity.as_class();
    if (!c || !c->specialization())
        return none_value;
    Specialization s = *c->specialization();
    static constexpr std::array traits = {"char_traits", "allocator"};
    uint32_t count = s.argument_count();
    if (count < 2 || count > 3 || !is_char(s, 0))
        return none_value;
    for (uint32_t i = 1; i < count; i++) {
        if (s.argument(i).kind != TemplateArgumentKind::Type)
            return none_value;
        auto of = s.argument_type(i).as_class();
        if (!of || !of->specialization() || !is_std(of->scope()) ||
            !is_named(*of, traits[i - 1]) ||
            of->specialization()->argument_count() != 1 ||
            !is_char(*of->specialization(), 0))
            return none_value;
    }
    if (count == 3 && is_named(*c, "basic_string"))
        return itanium::Terminal::SsStdString;
    if (count == 3)
        return none_value;
    if (is_named(*c, "basic_istream"))
        return itanium::Terminal::SiStdIstream;
    if (is_named(*c, "basic_ostream"))
        return itanium::Terminal::SoStdOstream;
    if (is_named(*c, "basic_iostream"))
        return itanium::Terminal::SdStdIostream;
    return none_value;
}

bool Mangler::is_named(Declaration entity, const char *spelled) const
{
    size_t length = 0;
    const char *own = context.spelling(entity.name(), &length);
    return length == strlen(spelled) && !memcmp(own, spelled, length);
}

bool Mangler::is_candidate(Declaration entity) const
{
    bool found = abbreviation(entity).has_value();
    for (const Candidate &candidate : candidates)
        found = found || (!candidate.is_type && !candidate.parameter &&
                          candidate.declaration == entity.index());
    return found;
}

bool Mangler::substitution(Declaration entity)
{
    if (auto standard = abbreviation(entity)) {
        writer.write(*standard);
        return true;
    }
    /* (its number: the candidates before it) */
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (!candidate.is_type && !candidate.parameter &&
            candidate.declaration == entity.index()) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    return false;
}

/* a type made of a dependent expression, or that may be: an array's bound,
   a vector's size, a template argument */
static bool may_name_expression(Type type)
{
    while (!type.as_array()) {
        type = type.unqualified();
        if (auto pointer = type.as_pointer())
            type = pointer->pointee();
        else if (auto reference = type.as_reference())
            type = reference->referred();
        else
            break;
    }
    return type.is_instantiation_dependent() && !type.as_template_parameter();
}

/* `written` without <substitution>s, as part of the signature this mangler
   writes: its expressions name that function's parameters */
void Mangler::write_in_full(Type written, common::Buffer *to)
{
    Mangler full(context, to);
    full.in_full = true;
    full.signature_of = signature_of;
    full.signature_template = signature_template;
    full.signature_depth = signature_depth;
    full.in_parameters = in_parameters;
    full.prototypes = prototypes;
    full.in_constraint = in_constraint;
    full.in_template_head = in_template_head;
    for (Expression requires_ : requirements)
        full.requirements.append(requires_);
    full.type(written);
}

/* `earlier` where it was written, `b` here */
bool Mangler::same_encoding(const Candidate &earlier, Type b)
{
    Type a = context.bound_type(earlier.type);
    if (a.qualifiers() != b.qualifiers() || a.form() != b.form())
        return false;
    OwnedBuffer of_a, of_b;
    {
        Restore<bool> levels(in_constraint, earlier.leveled);
        Restore<uint16_t> signature(signature_depth, earlier.signature_depth);
        write_in_full(a, of_a.get());
    }
    write_in_full(b, of_b.get());
    return of_a.size() == of_b.size() &&
           !memcmp(of_a.data(), of_b.data(), of_a.size());
}

/* (the types of one storage are interned: equal types are one stored
   value, but for the expressions in a dependent one, [temp.type]/1) */
bool Mangler::substitution(Type written)
{
    if (in_full)
        return false;
    bool dependent = written.is_dependent();
    /* (T_ in a member template's constraint is another parameter than in
       its type) */
    bool levels = dependent && signature_depth > 0;
    Restore<bool> by_index(context.equivalent_by_index, !in_constraint);
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.is_type && !candidate.prefix &&
            (!levels || candidate.leveled == in_constraint) &&
            (candidate.type == written.stored() ||
             (dependent &&
              equivalent(context, context.bound_type(candidate.type),
                         written) == Equivalence::Same))) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    if (!may_name_expression(written))
        return false;
    number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.is_type && !candidate.prefix) {
            Type earlier = context.bound_type(candidate.type);
            /* (void_t<T> and void_t<T, int>, one void, are two types) */
            if (may_name_expression(earlier) &&
                equivalent(context, earlier, written) !=
                    Equivalence::Different &&
                same_encoding(candidate, written)) {
                writer.substitution(number);
                return true;
            }
        }
        number++;
    }
    return false;
}

/* [abi:mangling-compression]: "<substitution> ::= St # ::std::" */
bool Mangler::is_std(Scope region) const
{
    auto owner = region.owner();
    return owner && is_std(*owner);
}

bool Mangler::is_std(Declaration entity) const
{
    auto region = entity.as_namespace();
    return region && region->is_std();
}

/* the name of the first named data member of the anonymous union `c`, one of
   an anonymous struct or union in it in its place */
static Optional<Name> first_member_name(Class c)
{
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (!(member->name() == Name(0)))
            return member->name();
        if (auto inner = member->anonymous_class())
            if (auto name = first_member_name(*inner))
                return name;
    }
    return none_value;
}

/*
 * [abi:mangle.name]:
 *
 *     <unqualified-name> ::= <operator-name> [<abi-tags>]
 *                        ::= <ctor-dtor-name>
 *                        ::= <source-name>
 *                        ::= <unnamed-type-name>
 *                        ::= DC <source-name>+ E
 *
 * a name that is an identifier: <source-name>; [impl.clang] (and GCC):
 * L before the name of a function or variable of internal linkage, so
 * that it differs from an external one of another unit
 */
void Mangler::unqualified_name(Declaration entity)
{
    unqualified_name_without_tags(entity);
    abi_tags(entity, entity.abi_tag());
}

/* whether the names in a type have tags */
bool Mangler::type_has_tags(Type of) const
{
    if (of.is_void())
        return false;
    OwnedBuffer unread;
    Mangler trial(context, unread.get());
    trial.finding_tags = true;
    trial.type(of);
    return !trial.written_tags.used.empty();
}

/* [impl.clang]: derived_tags: those of the type of `entity`, or of its
   return type, that its encoding does not write elsewhere.  As clang does,
   both are written to see which tags they have, and taken back: what is a
   substitution, or a template parameter in the signature of a
   specialization, brings none */
void Mangler::find_derived_tags(Declaration entity, Optional<Function> local_to)
{
    derived_tags.clear();
    derived_for = none_value;
    type_tagged = false;
    if (finding_tags || plain_signature)
        return;
    Optional<Type> of;
    Optional<Specialization> made;
    if (auto variable = entity.as_variable()) {
        of = variable->type();
        made = variable->specialization();
    } else if (auto function = entity.as_function()) {
        Name name = function->name();
        if (!name.is_constructor() && !name.is_destructor() &&
            !name.is_conversion())
            of = function->return_type();
        made = function->specialization();
    }
    if (!of || of->is_void())
        return;
    /* (a template's own variable of a type to deduce has none yet) */
    if (!of->as_array() && of->unqualified().is_undeduced())
        return;
    Restore<bool> finding(finding_tags, true);
    Restore<bool> unit(names_unit_local);
    size_t bytes = writer.written();
    uint32_t seen = candidates.size();
    size_t used = written_tags.used.size();
    size_t spelled = written_tags.spelled.size();
    type(*of);
    OwnedArray<Name> of_type;
    for (size_t i = used; i < written_tags.used.size(); i++)
        of_type.append_unique(written_tags.used[i]);
    writer.rewind(bytes);
    candidates.truncate(seen);
    written_tags.truncate(used, spelled);
    if (of_type.empty())
        return;
    if (local_to) {
        function_scope(*local_to);
        unqualified_name(entity);
    } else {
        encoding_with_tags(entity);
    }
    writer.rewind(bytes);
    candidates.truncate(seen);
    type_tagged = true;
    derived_tags.clear();
    for (Name tag : of_type) {
        bool present = false;
        for (size_t i = used; i < written_tags.used.size(); i++)
            present = present || written_tags.used[i] == tag;
        if (!present)
            derived_tags.append(tag);
    }
    written_tags.truncate(used, spelled);
    derived_for = entity;
    if (made && entity.as_variable())
        derived_for = made->of();
    else if (made)
        derived_for = *made->of().pattern();
}

/*
 * [abi:mangle.abi-tag]:
 *
 *     <abi-tags> ::= <abi-tag> [<abi-tags>]
 *     <abi-tag> ::= B <source-name>
 *
 * sorted, each once.  [impl.clang] (and GCC): a function or variable also
 * has the tags of its return type or its type that neither its scopes nor
 * its parameters have (`S f()` is _Z1fB1tv for a tagged S)
 */
void Mangler::abi_tags(Declaration entity, Optional<Name> own)
{
    if (own)
        written_tags.used.append(*own);
    if (entity.as_namespace())
        return;
    OwnedArray<Name> written;
    if (own)
        written.append(*own);
    if (derived_for == entity) {
        for (Name tag : derived_tags) {
            written.append(tag);
            written_tags.used.append(tag);
        }
        derived_for = none_value;
    }
    for (Name tag : written)
        written_tags.spelled.append(tag);
    auto spelled = [this](Name tag) {
        size_t length = 0;
        const char *text = context.spelling(tag, &length);
        return std::string_view(text, length);
    };
    std::sort(written.begin(), written.end(),
              [&](Name a, Name b) { return spelled(a) < spelled(b); });
    for (Name tag : written) {
        writer.write(itanium::Terminal::BAbiTag);
        source_name(tag);
    }
}

/* [impl.clang]: what `entity` is named in a namespace as, when that is
   attached to a named module and other units can name it: its template for a
   specialization, else itself */
Optional<Declaration> Mangler::module_member(Declaration entity) const
{
    Optional<Specialization> made;
    if (auto c = entity.as_class())
        made = c->specialization();
    else if (auto function = entity.as_function())
        made = function->specialization();
    else if (auto variable = entity.as_variable())
        made = variable->specialization();
    Declaration named = entity;
    if (made)
        named = made->of();
    /* (a function template's encoding is of its pattern) */
    else if (signature_template && signature_of &&
             Declaration(*signature_of) == entity)
        named = *signature_template;
    if (!named.is_attached_to_module() || named.as_namespace() ||
        has_local_symbol(named))
        return none_value;
    return named;
}

/*
 * [impl.clang]:
 *
 *     <unqualified-name> ::= [<module-name>] ...
 *     <module-name> ::= <module-subname>
 *                   ::= <module-name> <module-subname>
 *                   ::= <substitution>
 *     <module-subname> ::= W <source-name>
 *
 * the module a namespace's member is attached to, without its partition: a
 * <module-subname> for each identifier between dots, and each beginning of
 * the module's name a substitution candidate
 */
void Mangler::module_name(Name module)
{
    size_t length = 0;
    const char *spelled = context.spelling(module, &length);
    std::string_view name(spelled, length);
    name = name.substr(0, name.find(':'));
    module_subnames(module, name);
}

/* ... ahead of `entity`'s <unqualified-name>, where it has one */
void Mangler::module_prefix(Declaration entity)
{
    auto member = module_member(entity);
    if (!member)
        return;
    const ModuleUnits &units = context.module_units();
    module_name(*units.module_of(units.unit_of(member->index())));
}

void Mangler::module_subnames(Name module, std::string_view name)
{
    size_t number = 0;
    for (const Candidate &candidate : candidates) {
        if (candidate.module_length == name.size()) {
            size_t length = 0;
            const char *written = context.spelling(*candidate.module, &length);
            if (std::string_view(written, name.size()) == name) {
                writer.substitution(number);
                return;
            }
        }
        number++;
    }
    size_t dot = name.rfind('.');
    std::string_view last = name;
    if (dot != std::string_view::npos) {
        module_subnames(module, name.substr(0, dot));
        last = name.substr(dot + 1);
    }
    writer.write(itanium::Terminal::WModuleName);
    writer.source_name(last.data(), last.size());
    candidates.append({.module = module,
                       .module_length = static_cast<uint32_t>(name.size())});
}

/* [impl.clang]: _ZGI <module-name>, the initializer of a module unit; a
   partition's name after it as W P <source-name> */
void Mangler::module_initializer_symbol(Name module)
{
    common::buffer_string_append(out, "_ZGI");
    module_name(module);
    size_t length = 0;
    const char *spelled = context.spelling(module, &length);
    std::string_view partition(spelled, length);
    size_t colon = partition.find(':');
    if (colon == std::string_view::npos)
        return;
    partition.remove_prefix(colon + 1);
    /* (each identifier between dots is one here too, the first with P) */
    bool first = true;
    while (!partition.empty()) {
        size_t dot = partition.find('.');
        std::string_view one = partition.substr(0, dot);
        if (first)
            writer.write(itanium::Terminal::WPModulePartition);
        else
            writer.write(itanium::Terminal::WModuleName);
        first = false;
        writer.source_name(one.data(), one.size());
        if (dot == std::string_view::npos)
            return;
        partition.remove_prefix(dot + 1);
    }
}

void Mangler::unqualified_name_without_tags(Declaration entity)
{
    module_prefix(entity);
    /* [abi:mangling-special-ctor-dtor]: "<ctor-dtor-name> ::= C1  #
       complete object constructor ::= C2  # base object constructor" */
    if (entity.name().is_constructor()) {
        Function inherited = *entity.as_function();
        while (auto from = inherited.inherited_from())
            inherited = *from;
        /* "::= CI1 <base class type>", "::= CI2 <base class type>": the
           class that declares the inherited one */
        if (Declaration(inherited) != entity) {
            if (complete_constructor)
                writer.write(
                    itanium::Terminal::CI1CompleteInheritingConstructor);
            else
                writer.write(itanium::Terminal::CI2BaseInheritingConstructor);
            /* ([impl.clang]: its name, never a <substitution>, nor one
               later) */
            name(*inherited.object_class());
            return;
        }
        if (complete_constructor)
            writer.write(itanium::Terminal::C1CompleteConstructor);
        else
            writer.write(itanium::Terminal::C2BaseConstructor);
        return;
    }
    /* "::= D1  # complete object destructor ::= D2  # base object
       destructor" */
    if (entity.name().is_destructor()) {
        if (deleting_destructor)
            writer.write(itanium::Terminal::D0DeletingDestructor);
        else if (complete_constructor)
            writer.write(itanium::Terminal::D1CompleteDestructor);
        else
            writer.write(itanium::Terminal::D2BaseDestructor);
        return;
    }
    if (auto c = entity.as_class(); c && c->is_closure()) {
        closure_type_name(*c->closure());
        return;
    }
    /* [abi:mangle.name], [impl.clang]: an unnamed namespace's name */
    if (entity.as_namespace() && entity.name() == Name(0)) {
        names_unit_local = true;
        writer.source_name(unnamed_namespace.data(),
                           unnamed_namespace.size() - 1);
        return;
    }
    if ((entity.as_class() || entity.as_enumeration()) &&
        entity.name() == Name(0)) {
        unnamed_type_name(entity);
        return;
    }
    /* ([basic.link]: a name this translation unit alone has) */
    bool internal = entity.declared_internal();
    if (auto t = entity.as_template())
        if (auto pattern = t->pattern())
            internal = pattern->declared_internal();
    if (internal && !entity.scope().in_unnamed_namespace())
        names_unit_local = true;
    /* ([impl.clang]: one internal by its type alone is not named so) */
    if (entity.is_without_linkage())
        internal = false;
    if (entity.name().is_allocation()) {
        writer.write(allocation_name(entity.name()));
        return;
    }
    /* [abi:mangling-operator]: "<operator-name>": an operator function's
       name, by its operator and (of + - * &) whether it is unary */
    if (entity.name().is_operator()) {
        Function f = *entity.as_function();
        uint32_t operands = f.parameters().size();
        if (f.object_class())
            operands++;
        writer.write(operator_name(f.name(), operands));
        return;
    }
    /* "::= li <source-name>  # literal operator" */
    if (entity.name().is_literal_operator()) {
        size_t length = 0;
        const char *spelled = context.spelling(entity.name(), &length);
        writer.write(itanium::Terminal::LiLiteralOperator);
        writer.source_name(spelled + 10, length - 10);
        return;
    }
    /* "::= cv <type>  # (cast)", a conversion function's */
    if (entity.name().is_conversion()) {
        writer.write(itanium::Terminal::CvCast);
        type(converted_type(*entity.as_function()));
        return;
    }
    /* [abi:mangle.name]: "<unqualified-name> ::= DC <source-name>+ E", the
       variable of a structured binding declaration: its bindings' names,
       declared after it */
    if (entity.as_variable() && !entity.as_variable()->binding() &&
        !entity.as_variable()->held_binding()) {
        bool bindings = false;
        for (Declaration next : entity.scope().members_after(entity)) {
            auto variable = next.as_variable();
            if (variable && variable->held_binding())
                continue;
            if (!variable || !variable->binding())
                break;
            if (!bindings)
                writer.write(itanium::Terminal::DCStructuredBinding);
            bindings = true;
            source_name(next.name());
        }
        if (bindings) {
            writer.write(itanium::Terminal::EEnd);
            return;
        }
    }
    /* [impl.clang]: L for one declared so, not for a member of an unnamed
       namespace, an anonymous union's variable nor one without a
       source-name */
    bool plain = !(entity.as_variable() && entity.name() == Name(0));
    if (internal && plain && !entity.scope().in_unnamed_namespace())
        writer.write(itanium::Terminal::LInternalLinkage);
    /* [impl.clang]: an anonymous union variable has its first named member's
       name */
    if (auto variable = entity.as_variable();
        variable && entity.name() == Name(0)) {
        auto union_ = variable->type().as_class();
        Optional<Name> first;
        if (union_ && union_->anonymous_object())
            first = first_member_name(*union_);
        if (first) {
            source_name(*first);
            return;
        }
    }
    if (entity.name() == Name(0)) {
        context.not_yet(entity.where(), "abi:mangling-unnamed",
                        "an unnamed class or enumeration in a mangled name");
        return;
    }
    source_name(Context::symbol_name(entity));
}

/* the <type> of a conversion function's name; of a template's specialization
   the template's, of a generic closure type's its operator()'s */
Type Mangler::converted_type(Function f)
{
    auto specialization = f.specialization();
    auto of = f.object_class();
    if (!specialization || !of || !of->is_closure())
        return f.declared_return_type();
    Function pattern = *specialization->of().pattern()->as_function();
    /* (a pointer to the function alone: no const of the operator()) */
    FunctionParameters parameters = pattern.declared_parameters();
    parameters.object_cv = {};
    return context.pointer_to(
        context.function_type(pattern.declared_return_type(), parameters));
}

/* [abi:mangling.named]: "<unnamed-type-name> ::= Ut [ <nonnegative number> ]
   _", numbered in its class or function; [impl.clang]: one of this
   translation unit alone is $_N, in the order symbols name them */
void Mangler::unnamed_type_name(Declaration entity)
{
    Scope in = entity.scope();
    if (in.kind() == ScopeKind::Namespace ||
        (in.is_block() && has_local_symbol(entity))) {
        names_unit_local = true;
        /* (`$_` and at most ten digits) */
        std::array<char, 16> spelled{'$', '_'};
        size_t length = 2;
        uint32_t number = context.unit_number(entity);
        uint32_t scale = 1;
        while (number / scale >= 10)
            scale *= 10;
        for (; scale; scale /= 10)
            spelled[length++] = static_cast<char>('0' + number / scale % 10);
        writer.source_name(spelled.data(), length);
        return;
    }
    uint64_t before = 0;
    if (in.is_block()) {
        writer.write(itanium::Terminal::UtUnnamedType);
        writer.ordinal_underscore(context.local_number(entity, false));
        return;
    }
    for (Declaration other : in) {
        if (other == entity)
            break;
        if (other.name() == Name(0) &&
            (other.as_class() || other.as_enumeration()))
            before++;
    }
    writer.write(itanium::Terminal::UtUnnamedType);
    writer.ordinal_underscore(before);
}

/* the preprocessing_op_or_punc each operator of operators.h is written
   with, in its order (Count: none, an allocation function or co_await, a
   keyword) */
struct OperatorToken {
    itanium::OperatorName name;
    PreprocessingOpOrPunc token;
};

static constexpr auto operator_tokens = std::to_array<OperatorToken>({
    {.name = itanium::OperatorName::NwNew,
     .token = PreprocessingOpOrPunc::Count},
    {.name = itanium::OperatorName::NaNewArray,
     .token = PreprocessingOpOrPunc::Count},
    {.name = itanium::OperatorName::DlDelete,
     .token = PreprocessingOpOrPunc::Count},
    {.name = itanium::OperatorName::DaDeleteArray,
     .token = PreprocessingOpOrPunc::Count},
    {.name = itanium::OperatorName::AwCoAwait,
     .token = PreprocessingOpOrPunc::Count},
    {.name = itanium::OperatorName::PsUnaryPlus,
     .token = PreprocessingOpOrPunc::Plus},
    {.name = itanium::OperatorName::NgNegate,
     .token = PreprocessingOpOrPunc::Minus},
    {.name = itanium::OperatorName::AdAddressOf,
     .token = PreprocessingOpOrPunc::Ampersand},
    {.name = itanium::OperatorName::DeDereference,
     .token = PreprocessingOpOrPunc::Star},
    {.name = itanium::OperatorName::CoComplement,
     .token = PreprocessingOpOrPunc::Tilde},
    {.name = itanium::OperatorName::PlPlus,
     .token = PreprocessingOpOrPunc::Plus},
    {.name = itanium::OperatorName::MiMinus,
     .token = PreprocessingOpOrPunc::Minus},
    {.name = itanium::OperatorName::MlMultiply,
     .token = PreprocessingOpOrPunc::Star},
    {.name = itanium::OperatorName::DvDivide,
     .token = PreprocessingOpOrPunc::Slash},
    {.name = itanium::OperatorName::RmRemainder,
     .token = PreprocessingOpOrPunc::Percent},
    {.name = itanium::OperatorName::AnBitwiseAnd,
     .token = PreprocessingOpOrPunc::Ampersand},
    {.name = itanium::OperatorName::OrBitwiseOr,
     .token = PreprocessingOpOrPunc::Bar},
    {.name = itanium::OperatorName::EoExclusiveOr,
     .token = PreprocessingOpOrPunc::Caret},
    {.name = itanium::OperatorName::ASAssign,
     .token = PreprocessingOpOrPunc::Equal},
    {.name = itanium::OperatorName::PLPlusAssign,
     .token = PreprocessingOpOrPunc::PlusEqual},
    {.name = itanium::OperatorName::MIMinusAssign,
     .token = PreprocessingOpOrPunc::MinusEqual},
    {.name = itanium::OperatorName::MLMultiplyAssign,
     .token = PreprocessingOpOrPunc::StarEqual},
    {.name = itanium::OperatorName::DVDivideAssign,
     .token = PreprocessingOpOrPunc::SlashEqual},
    {.name = itanium::OperatorName::RMRemainderAssign,
     .token = PreprocessingOpOrPunc::PercentEqual},
    {.name = itanium::OperatorName::ANAndAssign,
     .token = PreprocessingOpOrPunc::AmpersandEqual},
    {.name = itanium::OperatorName::OROrAssign,
     .token = PreprocessingOpOrPunc::BarEqual},
    {.name = itanium::OperatorName::EOExclusiveOrAssign,
     .token = PreprocessingOpOrPunc::CaretEqual},
    {.name = itanium::OperatorName::LsLeftShift,
     .token = PreprocessingOpOrPunc::LessLess},
    {.name = itanium::OperatorName::RsRightShift,
     .token = PreprocessingOpOrPunc::GreaterGreater},
    {.name = itanium::OperatorName::LSLeftShiftAssign,
     .token = PreprocessingOpOrPunc::LessLessEqual},
    {.name = itanium::OperatorName::RSRightShiftAssign,
     .token = PreprocessingOpOrPunc::GreaterGreaterEqual},
    {.name = itanium::OperatorName::EqEqual,
     .token = PreprocessingOpOrPunc::EqualEqual},
    {.name = itanium::OperatorName::NeNotEqual,
     .token = PreprocessingOpOrPunc::ExclamationEqual},
    {.name = itanium::OperatorName::LtLess,
     .token = PreprocessingOpOrPunc::Less},
    {.name = itanium::OperatorName::GtGreater,
     .token = PreprocessingOpOrPunc::Greater},
    {.name = itanium::OperatorName::LeLessEqual,
     .token = PreprocessingOpOrPunc::LessEqual},
    {.name = itanium::OperatorName::GeGreaterEqual,
     .token = PreprocessingOpOrPunc::GreaterEqual},
    {.name = itanium::OperatorName::SsThreeWayCompare,
     .token = PreprocessingOpOrPunc::Spaceship},
    {.name = itanium::OperatorName::NtLogicalNot,
     .token = PreprocessingOpOrPunc::Exclamation},
    {.name = itanium::OperatorName::AaLogicalAnd,
     .token = PreprocessingOpOrPunc::AmpersandAmpersand},
    {.name = itanium::OperatorName::OoLogicalOr,
     .token = PreprocessingOpOrPunc::BarBar},
    {.name = itanium::OperatorName::PpIncrement,
     .token = PreprocessingOpOrPunc::PlusPlus},
    {.name = itanium::OperatorName::MmDecrement,
     .token = PreprocessingOpOrPunc::MinusMinus},
    {.name = itanium::OperatorName::CmComma,
     .token = PreprocessingOpOrPunc::Comma},
    {.name = itanium::OperatorName::PmPointerToMember,
     .token = PreprocessingOpOrPunc::ArrowStar},
    {.name = itanium::OperatorName::PtArrow,
     .token = PreprocessingOpOrPunc::Arrow},
    {.name = itanium::OperatorName::DsDotStar,
     .token = PreprocessingOpOrPunc::DotStar},
    {.name = itanium::OperatorName::ClCall,
     .token = PreprocessingOpOrPunc::LeftParenthesis},
    {.name = itanium::OperatorName::IxSubscript,
     .token = PreprocessingOpOrPunc::LeftBracket},
    {.name = itanium::OperatorName::QuConditional,
     .token = PreprocessingOpOrPunc::Question},
});

/* row i is the row of the operator of value i, as operators.h's */
static consteval bool operator_tokens_in_order()
{
    for (size_t i = 0; i < operator_tokens.size(); i++)
        if (operator_tokens[i].name != itanium::operator_encodings[i].kind)
            return false;
    return true;
}
static_assert(operator_tokens.size() == itanium::operator_encodings.size(),
              "operator_tokens: a row for each operator");
static_assert(operator_tokens_in_order(),
              "operator_tokens: a row out of OperatorName's order");

/* the <operator-name> of the operator function `f`: the row of
   operators.h of its operator and operand count (the object operand of
   a non-static member function counted); () and [] by their first
   token */
itanium::OperatorName Mangler::operator_name(Name name, uint32_t operands)
{
    PreprocessingOpOrPunc token = name.operator_token();
    Optional<itanium::OperatorName> any;
    for (size_t i = 0; i < operator_tokens.size(); i++) {
        if (operator_tokens[i].token != token)
            continue;
        itanium::OperatorName candidate = operator_tokens[i].name;
        if (itanium::operator_encodings[i].arity == operands)
            return candidate;
        if (!any)
            any = candidate;
    }
    if (!any)
        VBUG("an operator function of no operator name");
    return *any;
}

/* [abi:mangling-operator]: nw, na, dl or da, of an allocation or
   deallocation function */
itanium::OperatorName Mangler::allocation_name(Name name)
{
    if (name.is_deallocation() && name.is_array_allocation())
        return itanium::OperatorName::DaDeleteArray;
    if (name.is_deallocation())
        return itanium::OperatorName::DlDelete;
    if (name.is_array_allocation())
        return itanium::OperatorName::NaNewArray;
    return itanium::OperatorName::NwNew;
}

/*
 * [abi:mangle.name]:
 *
 *     <source-name> ::= <positive length number> <identifier>
 */
void Mangler::nested_prefix(Type qualifier)
{
    if (auto inner = qualifier.as_dependent_name()) {
        if (substitution(qualifier))
            return;
        dependent_member(*inner);
        candidates.append({.is_type = true,
                           .type = qualifier.stored(),
                           .leveled = in_constraint,
                           .signature_depth = signature_depth});
        return;
    }
    /* (a member template's template-id: within the N ... E around it) */
    if (auto written = qualifier.as_dependent_specialization()) {
        Specialization s = context.specialization(*written);
        Scope region = s.of().scope();
        if (!s.of().parameter_position() && !region.is_global() &&
            !is_std(region)) {
            if (substitution(qualifier))
                return;
            if (!is_candidate(s.of()))
                prefix(*region.owner());
            entity_name(s.of(), s);
            candidates.append({.is_type = true,
                               .type = qualifier.stored(),
                               .leveled = in_constraint,
                               .signature_depth = signature_depth});
            return;
        }
    }
    type(qualifier);
}

void Mangler::source_name(Name identifier)
{
    size_t length = 0;
    const char *spelled = context.spelling(identifier, &length);
    writer.source_name(spelled, length);
}

/*
 * [abi:mangle.function-type]:
 *
 *     <bare-function-type> ::= <signature type>+
 *
 * "the types of the function's parameters ... When the function takes no
 * parameters, ... a single v is used."  The return type is not encoded for
 * a function that is no template.
 */
void Mangler::bare_function_type(Function function)
{
    ParameterList parameters = function.parameters();
    if (parameters.empty() && !parameters.variadic()) {
        writer.write(itanium::Builtin::Void);
        return;
    }
    /* [abi:mangle.function-type]: "cv-qualifiers ... on parameter types
       are not part of the function type" ([dcl.fct]/5) */
    for (Parameter parameter : parameters) {
        if (parameter.written_by_alias) {
            Restore<bool> aliases(in_written_parameter, true);
            type(context.written_parameter(parameter.where).unqualified());
        } else {
            type(parameter.type.unqualified());
        }
        pass_object_size_qualifier(parameter.object_size);
    }
    /* [abi:mangling-builtin]: "<builtin-type> ::= z  # ellipsis" */
    if (parameters.variadic())
        writer.write(itanium::Terminal::ZEllipsis);
}

/* [ext:gnu_attributes]: the vendor qualifier after the parameter's
   type */
void Mangler::pass_object_size_qualifier(uint8_t object_size)
{
    if (!object_size)
        return;
    const char *stem = "pass_object_size";
    if (Parameter::object_size_is_dynamic(object_size))
        stem = "pass_dynamic_object_size";
    std::array<char, 32> spelled{};
    int length = snprintf(
        spelled.data(), spelled.size(), "%s%u", stem,
        static_cast<unsigned>(Parameter::object_size_type(object_size)));
    writer.write(itanium::Terminal::UVendorQualifier);
    writer.source_name(spelled.data(), static_cast<size_t>(length));
}

/* [abi:mangling-builtin]: the code of a fundamental type sema2 declares
   ([dcl.type.simple] Table 14) */
static itanium::Builtin builtin(FundamentalType which)
{
    switch (which) {
    case FundamentalType::Void:
        return itanium::Builtin::Void;
    case FundamentalType::WcharT:
        return itanium::Builtin::WcharT;
    case FundamentalType::Bool:
        return itanium::Builtin::Bool;
    case FundamentalType::Char:
        return itanium::Builtin::Char;
    case FundamentalType::SignedChar:
        return itanium::Builtin::SignedChar;
    case FundamentalType::UnsignedChar:
        return itanium::Builtin::UnsignedChar;
    case FundamentalType::ShortInt:
        return itanium::Builtin::ShortInt;
    case FundamentalType::UnsignedShortInt:
        return itanium::Builtin::UnsignedShortInt;
    case FundamentalType::Int:
        return itanium::Builtin::Int;
    case FundamentalType::UnsignedInt:
        return itanium::Builtin::UnsignedInt;
    case FundamentalType::LongInt:
        return itanium::Builtin::LongInt;
    case FundamentalType::UnsignedLongInt:
        return itanium::Builtin::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return itanium::Builtin::LongLongInt;
    case FundamentalType::UnsignedLongLongInt:
        return itanium::Builtin::UnsignedLongLongInt;
    /* [ext:gnu_int128] */
    case FundamentalType::Int128:
        return itanium::Builtin::Int128;
    case FundamentalType::UnsignedInt128:
        return itanium::Builtin::UnsignedInt128;
    case FundamentalType::Float:
        return itanium::Builtin::Float;
    case FundamentalType::Double:
        return itanium::Builtin::Double;
    case FundamentalType::LongDouble:
        return itanium::Builtin::LongDouble;
    /* [ext:clang_float16]: DF16_ (Itanium's DF <number> _) and DF16b */
    case FundamentalType::Float16:
        return itanium::Builtin::Float16;
    case FundamentalType::Bfloat16:
        return itanium::Builtin::Bfloat16;
    /* [ext:clang_float16] */
    case FundamentalType::Fp16:
        return itanium::Builtin::Fp16;
    /* [ext:gnu_float128] */
    case FundamentalType::Float128:
        return itanium::Builtin::Float128;
    case FundamentalType::Char32T:
        return itanium::Builtin::Char32T;
    case FundamentalType::Char16T:
        return itanium::Builtin::Char16T;
    case FundamentalType::Char8T:
        return itanium::Builtin::Char8T;
    case FundamentalType::StdNullptrT:
        return itanium::Builtin::StdNullptrT;
    default:
        VBUG("a fundamental type Table 14 has no row of");
    }
}

/*
 * [abi:mangling-type]:
 *
 *     <type> ::= <builtin-type>
 *            ::= <qualified-type>
 *            ::= <function-type>
 *            ::= <class-enum-type>
 *            ::= <array-type>
 *            ::= P <type>        # pointer
 *            ::= R <type>        # l-value reference
 *            ::= O <type>        # r-value reference (C++11)
 *            ::= <substitution>
 *
 * [abi:mangle.qualified-type]:
 *
 *     <qualified-type> ::= <qualifiers> <type>
 *     <CV-qualifiers> ::= [r] [V] [K]
 *
 * [abi:mangling-compression]: "<builtin-type> is not a substitution
 * candidate"; every other type is, once written, its parts first: a
 * cv-qualified type after its unqualified one.  [abi:mangling.named]:
 * "<class-enum-type> ::= <name>"; a class type is the candidate of its
 * declaration, as when it is a prefix.  An array's cv-qualifiers are its
 * element's ([basic.type.qualifier]/3).
 */
void Mangler::type(Type written)
{
    if (named_at && !is_encodable && !encodable(context, written)) {
        context.not_yet(*named_at, "abi:mangling-type",
                        "this type in a mangled name");
        return;
    }
    Restore<bool> parts(is_encodable, true);
    if (in_written_parameter)
        if (auto kept = context.written_by_alias(written)) {
            written_by_alias(written, *kept);
            return;
        }
    CvQualifiers cv = written.qualifiers();
    bool qualified = cv.any() && !written.as_array();
    /* [abi:mangling-builtin]: Da is auto, Dc is decltype(auto) */
    if (auto constraint = written.placeholder_constraint();
        constraint && !qualified) {
        if (written.is_decltype_auto())
            writer.write(itanium::Terminal::DKConstrainedDecltypeAutoType);
        else
            writer.write(itanium::Terminal::DkConstrainedAutoType);
        concept_name(context.specialization(*constraint));
        return;
    }
    if (written.is_placeholder() && !qualified) {
        /* [impl.clang]: Dk <type-constraint> of a constrained one */
        if (placeholder_constraint) {
            Restore<bool> levels(in_constraint, true);
            writer.write(itanium::Terminal::DkConstrainedAutoType);
            concept_name(*placeholder_constraint);
            return;
        }
        writer.write(itanium::Terminal::DaAutoType);
        return;
    }
    if (written.is_decltype_auto() && !qualified) {
        writer.write(itanium::Terminal::DcDecltypeAutoType);
        return;
    }
    if (written.form() == TypeForm::Fundamental && !qualified &&
        !is_bit_int(written.fundamental_type())) {
        /* [impl.clang]: arm64's __bf16 is AAPCS64's vendor type, which is
           no substitution */
        if (written.fundamental_type() == FundamentalType::Bfloat16 &&
            !context.is_x86_64()) {
            writer.write(itanium::Terminal::UVendorType);
            writer.source_name("__bf16", 6);
            return;
        }
        if (written.is_externref()) {
            writer.write(itanium::Terminal::UVendorType);
            writer.source_name("externref_t", 11);
            return;
        }
        writer.write(builtin(written.fundamental_type()));
        return;
    }
    if ((written.form() == TypeForm::Class ||
         written.form() == TypeForm::Enumeration) &&
        !qualified) {
        Optional<Declaration> named;
        if (auto class_ = written.as_class()) {
            /* [impl.clang]: a class template's class within itself is a
               candidate after the template-id it is */
            if (auto own = Specializations(context).within_itself(*class_)) {
                if (substitution(*class_))
                    return;
                type(*own);
                candidates.append({.declaration = class_->index()});
                return;
            }
            named = *class_;
        }
        if (auto enumeration = written.as_enumeration())
            named = *enumeration;
        if (substitution(*named))
            return;
        name(*named);
        candidates.append({.declaration = named->index()});
        return;
    }
    if (!qualified)
        if (auto position = written.as_template_parameter()) {
            template_parameter(*position);
            return;
        }
    /* (its template's <name> is the candidate, not the placeholder) */
    if (!qualified)
        if (auto of = written.as_deduced_class()) {
            template_name(*of);
            return;
        }
    if (substitution(written))
        return;
    if (qualified) {
        cv_qualifiers(cv);
        type(written.unqualified());
    } else {
        compound_type(written);
    }
    candidates.append({.is_type = true,
                       .type = written.stored(),
                       .leveled = in_constraint,
                       .signature_depth = signature_depth});
}

/* [impl.clang]: a type written with an alias template's specialization is
   encoded as written, but for one with cv-qualifiers.  A class
   is the substitution candidate of its declaration; another type written so
   is none for a later one */
void Mangler::written_by_alias(Type written,
                               const Context::WrittenByAlias &kept)
{
    Type plain = context.bound_type(kept.plain);
    if (written.qualifiers().any() && !written.as_array()) {
        if (!plain.as_class()) {
            type(context.qualified(plain, written.qualifiers()));
            return;
        }
        cv_qualifiers(written.qualifiers());
        type(plain);
        candidates.append({});
        return;
    }
    auto class_ = plain.as_class();
    if (kept.template_id && class_) {
        if (substitution(*class_))
            return;
        Specialization id = context.specialization(*kept.template_id);
        name(id.of(), id);
        candidates.append({.declaration = class_->index()});
        return;
    }
    if (written.as_transformation() || written.as_dependent_specialization()) {
        type(plain);
        return;
    }
    compound_type(written);
    candidates.append({});
}

/* the <type> of an unqualified compound type, its own production */
void Mangler::compound_type(Type written)
{
    /* [abi:mangling-builtin]: DB <number> _, unsigned DU <number> _ (a
       substitution candidate, as clang has it) */
    if (written.form() == TypeForm::Fundamental &&
        is_bit_int(written.fundamental_type())) {
        FundamentalType which = written.fundamental_type();
        if (bit_int_is_unsigned(which))
            writer.write(itanium::Terminal::DUUnsignedBitInt);
        else
            writer.write(itanium::Terminal::DBBitInt);
        writer.number(bit_int_width(which));
        writer.write(itanium::Terminal::Underscore);
        return;
    }
    if (written.is_dependent_bit_int()) {
        if (written.bit_int_expression_unsigned())
            writer.write(itanium::Terminal::DUUnsignedBitInt);
        else
            writer.write(itanium::Terminal::DBBitInt);
        expression(context.expression(written.bit_int_width_expression()));
        writer.write(itanium::Terminal::Underscore);
        return;
    }
    if (auto pointer = written.as_pointer()) {
        writer.write(itanium::Terminal::PPointer);
        type(pointer->pointee());
        return;
    }
    /* [ext:clang_blocks] [abi:mangling-type]'s vendor extended type
       qualifier, on the function type */
    if (auto block = written.as_block_pointer()) {
        writer.write(itanium::Terminal::UVendorQualifier);
        writer.source_name("block_pointer", strlen("block_pointer"));
        type(*block);
        return;
    }
    /* [abi:mangle.pointer-to-member-type]:
     *
     *     <pointer-to-member-type> ::= M <class type> <member type>
     */
    if (auto member = written.as_member_pointer()) {
        writer.write(itanium::Terminal::MPointerToMember);
        type(member->class_type());
        /* [abi:mangling-compression]: a non-static member function's type
           is another component than a function's that looks the same: it is
           numbered, and never written as a substitution ([impl.clang]) */
        if (member->member_type().as_function_type()) {
            compound_type(member->member_type());
            candidates.append({});
            return;
        }
        type(member->member_type());
        return;
    }
    /* [abi:mangling-type]: "<type> ::= C <type>  # complex pair (C99)" */
    if (auto complex = written.as_complex()) {
        writer.write(itanium::Terminal::CComplexPair);
        type(complex->part());
        return;
    }
    /* [abi:mangling-type]'s vendor extended type qualifier, as clang
       mangles _Atomic(T) ([ext:clang_atomic]) */
    if (auto atomic = written.as_atomic()) {
        writer.write(itanium::Terminal::UVendorQualifier);
        writer.source_name("_Atomic", strlen("_Atomic"));
        type(atomic->value());
        return;
    }
    /* [abi:mangling-type], [impl.clang]: a vector is Dv, its number of
       elements (or an expression between underscores), _ and the element
       type; either kind of vector the same */
    if (auto vector = written.as_vector()) {
        writer.write(itanium::Terminal::DvVector);
        if (vector->has_dependent_size())
            expression(context.expression(vector->dependent_size()));
        else
            writer.number(vector->lanes());
        writer.write(itanium::Terminal::Underscore);
        type(vector->element());
        return;
    }
    if (auto reference = written.as_reference()) {
        if (reference->is_lvalue())
            writer.write(itanium::Terminal::RLvalueReference);
        else
            writer.write(itanium::Terminal::ORvalueReference);
        type(reference->referred());
        return;
    }
    /* [abi:mangle.array-type]:
     *
     *     <array-type> ::= A [<array bound number>] _ <element type>
     *                  ::= A <instantiation-dependent array bound expression> _ <element type>
     *
     * (a value-dependent bound as its expression, a template parameter
     * T_: context/encodable.h's, checked where the template is declared)
     */
    if (auto array = written.as_array()) {
        writer.write(itanium::Terminal::AArrayType);
        if (array->has_dependent_bound()) {
            /* (as of a decltype's operand) */
            Restore<bool> named_before(names_unit_local, names_unit_local);
            expression(context.expression(array->dependent_bound()));
        } else if (array->has_bound())
            writer.number(array->bound());
        writer.write(itanium::Terminal::Underscore);
        type(array->element());
        return;
    }
    if (auto function = written.as_function_type()) {
        function_type(*function);
        return;
    }
    /* [abi:mangling.named]: "<class-enum-type> ::= <name>", a dependent
       simple-template-id's the template's name and its arguments */
    if (auto specialization = written.as_dependent_specialization()) {
        Specialization s = context.specialization(*specialization);
        /* ("<template-template-param> <template-args>") */
        if (auto position = s.of().parameter_position()) {
            template_parameter(*position, true);
            template_args(s);
            return;
        }
        name(s.of(), s);
        return;
    }
    /* [abi:mangle.name]: "<nested-name> ::= N <prefix>
       <unqualified-name> E", "<prefix> ::= <template-param>" (and a
       dependent template-id's class, its <template-prefix> and
       <template-args>): typename T::type is NT_4typeE */
    if (auto dependent = written.as_dependent_name()) {
        switch (dependent->keyword) {
        case ElaboratedKeyword::None:
            break;
        case ElaboratedKeyword::Class:
            writer.write(itanium::Terminal::TsElaboratedClass);
            break;
        case ElaboratedKeyword::Union:
            writer.write(itanium::Terminal::TuElaboratedUnion);
            break;
        case ElaboratedKeyword::Enum:
            writer.write(itanium::Terminal::TeElaboratedEnum);
            break;
        }
        writer.write(itanium::Terminal::NNestedName);
        dependent_member(*dependent);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    /* [abi:mangling-type]: "<type> ::= Dp <type>  # pack expansion" */
    if (auto pattern = written.as_pack_expansion()) {
        writer.write(itanium::Terminal::DpPackExpansion);
        type(*pattern);
        return;
    }
    /* [ext:clang_pack_indexing], clang's: "Dy <type> <expression>" */
    if (auto pattern = written.as_pack_indexed()) {
        writer.write(itanium::Terminal::DyPackIndexing);
        type(*pattern);
        expression(context.expression(written.pack_index()));
        return;
    }
    if (auto operand = written.as_dependent_decltype()) {
        decltype_type(context.expression(*operand));
        return;
    }
    /* [abi:mangling-type]: "<type> ::= u <source-name> [<template-args>]"
       (clang's, of a transformation) */
    if (auto made = written.as_transformation()) {
        /* ([impl.clang]: a typeof as the decltype of its operand) */
        if (made->which == TypeTransformation::Typeof) {
            type(made->operand);
            return;
        }
        writer.write(itanium::Terminal::UVendorType);
        const char *keyword = type_transformation_name(made->which);
        writer.source_name(keyword, strlen(keyword));
        writer.write(itanium::Terminal::ITemplateArgs);
        type(made->operand);
        writer.write(itanium::Terminal::EEnd);
        return;
    }
    VBUG("a compound type the mangler has no production for");
}

/*
 * [abi:mangle.function-type]:
 *
 *     <function-type> ::= [<CV-qualifiers>] [<exception-spec>] [Dx] F [Y] <bare-function-type> [<ref-qualifier>] E
 *     <exception-spec> ::= Do
 *
 * "the return type ... is the first <type> of the <bare-function-type>"
 * of a function type; no parameters is v, the ellipsis z; Do a
 * non-throwing exception specification
 */
void Mangler::function_type(FunctionType function)
{
    /* [abi:mangle.function-type]: "<CV-qualifiers>, if present, are ...
       of the implicit object parameter's", and the ref-qualifier last */
    FunctionQualifiers of = function.qualifiers();
    cv_qualifiers(of.cv);
    if (of.dependent_noexcept) {
        /* <exception-spec> ::= DO <expression> E */
        writer.write(itanium::Terminal::DOComputedNoexcept);
        expression(context.expression(function.dependent_exception()));
        writer.write(itanium::Terminal::EEnd);
    } else if (of.non_throwing)
        writer.write(itanium::Terminal::DoNonThrowing);
    writer.write(itanium::Terminal::FFunctionType);
    Deeper nested(prototypes);
    Restore<bool> result(in_parameters, false);
    type(function.return_type());
    in_parameters = true;
    FunctionType::ParameterTypes parameters = function.parameter_types();
    if (parameters.empty() && !function.is_variadic())
        writer.write(itanium::Builtin::Void);
    for (Type parameter : parameters)
        type(parameter);
    if (of.variadic)
        writer.write(itanium::Terminal::ZEllipsis);
    ref_qualifier(of.ref);
    writer.write(itanium::Terminal::EEnd);
}

/* [abi:mangle.qualified-type]: <CV-qualifiers> ::= [r] [V] [K] */
void Mangler::cv_qualifiers(CvQualifiers cv)
{
    /* [abi:mangle.qualified-type]: a vendor extended qualifier precedes
       the CV-qualifiers ([ext:microsoft_unaligned], clang's name) */
    if (cv.space) {
        std::array<char, 8> name{};
        snprintf(name.data(), name.size(), "AS%d", cv.space - 1);
        writer.write(itanium::Terminal::UVendorQualifier);
        writer.source_name(name.data());
    }
    if (cv.unaligned_) {
        writer.write(itanium::Terminal::UVendorQualifier);
        writer.source_name("__unaligned");
    }
    if (cv.restrict_)
        writer.write(itanium::Terminal::RRestrictQualifier);
    if (cv.volatile_)
        writer.write(itanium::Terminal::VVolatileQualifier);
    if (cv.const_)
        writer.write(itanium::Terminal::KConstQualifier);
}

/* [abi:mangle.name]: "<ref-qualifier> ::= R # & ref-qualifier ::= O #
   && ref-qualifier" */
void Mangler::ref_qualifier(RefQualifier ref)
{
    if (ref == RefQualifier::Lvalue)
        writer.write(itanium::Terminal::RLvalueReference);
    if (ref == RefQualifier::Rvalue)
        writer.write(itanium::Terminal::ORvalueReference);
}

} // namespace cplusplus::sema2
