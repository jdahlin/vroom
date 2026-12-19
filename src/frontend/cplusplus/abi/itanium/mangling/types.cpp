/*
 * mangling/types.cpp: [abi:mangling-type] <type> and its alternatives.
 */
#include <array>
#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *     <prefix> ::= <template-param>
 *     <prefix> ::= <prefix> <unqualified-name>
 *
 * typename Q::name ([temp.res]/3) for a dependent Q: N, the template-param
 * Q is made of and each name after it, E.  [abi:mangling-compression]:
 * each prefix is a candidate, the same one as the type it names (Q::a in
 * Q::a::b, as clang 23); the type as a whole is the one type() adds.
 */
bool ItaniumMangler::nested_name_of_dependent_member(sema::Declared e)
{
    enc.write(Terminal::NNestedName);
    if (!prefix_of_dependent_member(
            type_index_in(analysis.entity_table[e].value)))
        return false;
    if (!source_name(analysis.entity_table[e].name))
        return false;
    enc.write(Terminal::EEnd);
    return true;
}

bool ItaniumMangler::prefix_of_dependent_member(TypeIndex q)
{
    QualifiedType t = QualifiedType::make(q, cv_none);
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::TemplateParameter)
        return type(t);
    if (r.kind != Type::Kind::Dependent)
        return false;

    const Entity &prefix = analysis.entity_table[r.entity];
    /* typename __remove_cvref(T)::name: the transformation's own <type>,
       as clang writes it */
    if (prefix.kind == Entity::Kind::TypeTransformation)
        return type(t);
    /* typename decltype(e)::name: the <decltype>, [abi:mangle.name] */
    if (prefix.kind == Entity::Kind::DependentWritten) {
        auto written = SyntaxRef(NodeIndex(
            static_cast<uint32_t>(analysis.entity_table[r.entity].value)));
        if (written.is(SyntaxKind::NestedNameSpecifier))
            return nested_name_of_written(t, written);
        return type(t);
    }
    if (prefix.kind != Entity::Kind::TemplateSpecialization &&
        prefix.kind != Entity::Kind::DependentMember)
        return false;
    if (substitution(t))
        return true;

    if (prefix.kind == Entity::Kind::TemplateSpecialization) {
        EntityIndex c = record(t).entity;
        /* (a template template-parameter's specialization, TT<args>::name:
           [abi:mangle.template-param], written as the type is) */
        bool of_parameter = prefix.instantiation &&
                            analysis.template_template_parameter(
                                analysis.specialized_template(c).value());
        if (prefix.enclosing.is_global() || is_std(prefix.enclosing) ||
            of_parameter) {
            if (!class_enum_type(t))
                return false;
        } else if (analysis.entity_table[prefix.enclosing].kind !=
                       Entity::Kind::NamespaceEntity &&
                   analysis.entity_table[prefix.enclosing].kind !=
                       Entity::Kind::ClassType) {
            /* (a member class template of a class: the class's <prefix>
               the same way, typename sp<int>::get<Y>::type) */
            return false;
        } else if (prefix.instantiation &&
                   substitution(analysis.specialized_template(c).value())) {
            /* ns::Q<args> with ns::Q seen: its <substitution>, then the
               arguments */
            if (!template_args(c))
                return false;
        } else {
            /* ns::Q<args> in the enclosing <nested-name>: the namespace's
               <prefix>, Q (a candidate as the template-prefix), the
               arguments */
            if (!this->prefix(prefix.enclosing) ||
                !unqualified_name(analysis.declared_of(c)) ||
                !class_template_args(analysis.declared_of(c)))
                return false;
        }
    } else {
        if (!prefix_of_dependent_member(type_index_in(prefix.value)))
            return false;
        if (!source_name(prefix.name))
            return false;
    }
    add_candidate(t);
    return true;
}

/*
 * [abi:mangling.named]:
 *
 *     <class-enum-type> ::= <name>
 *
 * A class or an enumeration of namespace or class scope: its name, as an
 * entity's.  One of a block scope: its <local-name>'s scope first
 * ([abi:mangling-scope]).
 */
bool ItaniumMangler::class_enum_type(QualifiedType t)
{
    EntityIndex c = record(t).entity;
    const Entities &table = analysis.entity_table;
    const Entity &x = table[c];
    if (!is_class_entity(c) && !is_enum_entity(c) &&
        x.kind != Entity::Kind::TemplateSpecialization)
        return false;
    EntityIndex local_class = 0;
    EntityIndex local = local_function(c, local_class);
    /* [abi:mangling-compression]: a template's name seen before, with its
       prefix, is a <substitution> before the arguments */
    if (x.instantiation && !x.enclosing.is_global() && !is_std(x.enclosing) &&
        !local &&
        !analysis.template_template_parameter(
            analysis.specialized_template(c).value())) {
        /* [abi:mangle.name]:

               <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <template-prefix> <template-args> E

           with the <template-prefix> a <substitution> */
        size_t seen = candidate_of(analysis.specialized_template(c).value());
        if (seen != no_candidate) {
            enc.write(Terminal::NNestedName);
            enc.substitution(seen);
            if (!template_args(c))
                return false;
            enc.write(Terminal::EEnd);
            return true;
        }
    } else if (x.instantiation &&
               substitution(analysis.specialized_template(c).value())) {
        return template_args(c);
    }
    if (x.instantiation && analysis.template_template_parameter(
                               analysis.specialized_template(c).value())) {
        /* [abi:mangling-type]: a template template-parameter's
           specialization,

               <type> ::= <template-template-param> <template-args>

           [abi:mangle.template-param]:

               <template-template-param> ::= <template-param>

           the parameter a candidate */
        sema::Declared t2 = analysis.specialized_template(c).value();
        /* [impl.clang] in the requires-clause of a member template, the
           template's own parameter by its level (TL0__, as a type
           parameter's), a candidate apart from the T_ the signature names
           (V8's OrderedHashTable<..>::Shrink<HandleType>: clang's objects
           named another symbol than vcc's) */
        if (leveled_template &&
            constraint_level(analysis.declared_of(leveled_template)) &&
            analysis.constraint_parameter_is_own(
                analysis.template_name_of(leveled_template), t2)) {
            if (!template_param_of_constraint(leveled_template, t2))
                return false;
            Candidate y;
            y.scope = t2;
            y.level_of = leveled_template;
            enc.add_candidate(y);
            return template_args(c);
        }
        template_param(table[t2].value);
        Candidate y;
        y.scope = t2;
        enc.add_candidate(y);
        return template_args(c);
    }
    if (x.instantiation && is_std(x.enclosing) &&
        !in_inline_namespace(analysis.declared_of(c))) {
        /* [abi:mangling-compression]:
         *
         *     <substitution> ::= Sa
         *     <substitution> ::= Sb
         *
         * ::std::allocator and ::std::basic_string, not candidates
         * themselves; the abbreviations of whole specializations (Ss, Si,
         * So, Sd) are not made, so those are not mangled */
        size_t length = 0;
        const char *identifier = spelling(x.name, &length);
        if (length == 9 && !memcmp(identifier, "allocator", 9)) {
            enc.write(Terminal::SaStdAllocator);
            return template_args(c);
        }
        /* <substitution> ::= Ss # std::basic_string<char,
                                    std::char_traits<char>, std::allocator<char> >
                          ::= Si # std::basic_istream<char, std::char_traits<char> >
                          ::= So # std::basic_ostream<char, std::char_traits<char> >
                          ::= Sd # std::basic_iostream<char, std::char_traits<char> >
           the whole specialization (std_substitution); another
           basic_string is Sb and its arguments, another stream its
           name */
        Terminal whole = std_substitution(c);
        if (whole != Terminal::EEnd) {
            enc.write(whole);
            return true;
        }
        if (length == 12 && !memcmp(identifier, "basic_string", 12)) {
            enc.write(Terminal::SbStdBasicString);
            return template_args(c);
        }
    }
    /* [impl.clang] a closure type of a namespace-scope inline variable's
       initializer: its <data-member-prefix> makes it a <nested-name>,
       N <source-name> M Ul... E */
    if (!local && x.details().closure_variable) {
        enc.write(Terminal::NNestedName);
        if (!unqualified_name(analysis.declared_of(c)))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    if (x.enclosing.is_global() || is_std(x.enclosing))
        return unscoped_name(analysis.declared_of(c)) &&
               class_template_args(analysis.declared_of(c));
    /* [impl.clang] a closure type of a default argument of a function that
       is neither inline nor a specialization is unique to the translation
       unit, $_N: its scope is the function's parameter scope, in a
       namespace and no other scope (a template's has the template's
       around it) */
    if (!local && x.details().lambda && !closure_numbered(c) &&
        table[x.enclosing].kind == Entity::Kind::BlockScope &&
        (table[x.enclosing].enclosing.is_global() ||
         table[table[x.enclosing].enclosing].kind ==
             Entity::Kind::NamespaceEntity)) {
        const sema::Scope space = table[x.enclosing].enclosing;
        if (space.is_global() || is_std(space))
            return unqualified_name(analysis.declared_of(c));
        enc.write(Terminal::NNestedName);
        if (!prefix(space) || !unqualified_name(analysis.declared_of(c)))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    if (local) {
        /* [abi:mangling-scope]: a local class, or one nested in it */
        if (!local_name_scope(analysis.function_of(local)))
            return false;
        default_argument_scope(local_class);
        if (c == local_class) {
            if (!unqualified_name(analysis.declared_of(c), true))
                return false;
            local_class_discriminator(local_class, local);
            return true;
        }
    } else if (!is_class_entity(x.enclosing) &&
               table[x.enclosing].kind != Entity::Kind::NamespaceEntity)
        return false;
    /* <nested-name>: the prefix and the name; the type as a whole is the
       candidate type() adds */
    enc.write(Terminal::NNestedName);
    if (!prefix(x.enclosing))
        return false;
    if (!unqualified_name(analysis.declared_of(c)))
        return false;
    if (!class_template_args(analysis.declared_of(c)))
        return false;
    enc.write(Terminal::EEnd);
    if (local)
        local_class_discriminator(local_class, local);
    return true;
}

/*
 * [abi:mangle.function-type]:
 *
 *     <bare-function-type> ::= <signature type>+
 *
 * A non-template function's name encodes its parameter types and not its
 * return type; an empty parameter list is the single type v, and an
 * ellipsis is z after the parameters ([abi:mangling-builtin]'s z).  The
 * parameter types are those of the function's type, top-level
 * cv-qualifiers already gone ([dcl.fct]/5).
 */
bool ItaniumMangler::bare_function_type(QualifiedType t)
{
    ScopedValue<const char *> in_types(mangling_part,
                                       "the parameter or return types");
    ScopedValue<uint32_t> deeper(function_type_depth, function_type_depth + 1);
    ScopedValue<bool> parameter_types(in_result_type, false);
    const struct Type &f = record(t);
    if (f.kind != Type::Kind::Function)
        return false;
    CheckedSpan<const QualifiedType> parameters =
        analysis.type_table.parameters(t.unqualified());
    for (uint32_t i = 0; i < f.parameter_count; i++)
        if (!type(parameters[i]))
            return false;
    if (f.variadic)
        enc.write(Terminal::ZEllipsis);
    else if (!f.parameter_count)
        enc.builtin_type(FundamentalType::Void);
    return true;
}

bool ItaniumMangler::result_type(QualifiedType t)
{
    ScopedValue<uint32_t> deeper(function_type_depth, function_type_depth + 1);
    ScopedValue<bool> in_result(in_result_type, true);
    return type(t);
}

/*
 * [abi:mangling-type]:
 *
 *     <type> ::= <builtin-type>
 *            ::= <qualified-type>
 *            ::= <function-type>
 *            ::= <class-enum-type>
 *            ::= <array-type>
 *            ::= <pointer-to-member-type>
 *            ::= <template-param>
 *            ::= <template-template-param> <template-args>
 *            ::= <decltype>
 *            ::= P <type>
 *            ::= R <type>
 *            ::= O <type>
 *            ::= C <type>
 *            ::= <substitution>
 *
 * P, R and O encode pointers and the two kinds of reference. C encodes
 * a complex pair, and Dp wraps a pack expansion. Substitutable types are
 * entered after their components, in the order they are encoded
 * ([abi:mangling-compression]).  First the forms that are no candidate
 * (a builtin type) or that are their own (the vendor's va_list types),
 * then <substitution>, then the alternatives that are candidates
 * (type_alternative).
 */
bool ItaniumMangler::type(QualifiedType t, EntityIndex member_class)
{
    if (analysis.substituted_pack_type && !t.cv() &&
        t.unqualified() == analysis.substituted_pack_type) {
        /* [impl.clang] a substitution candidate itself */
        if (substitution(t, member_class))
            return true;
        enc.write(Terminal::UnderscoreSUBSTPACKSubstitutedPack);
        add_candidate(t);
        return true;
    }
    const struct Type &r = record(t);
    /* [impl.clang] an alias template's specialization kept for its
       dependent arguments ([temp.alias]/4) whose type-id is not dependent
       (void_t<T>): that type.  In a dependent value (And<void_t<T>>::value)
       clang has the value too, which the analysis does not: not mangled
       there */
    if (r.kind == Type::Kind::Dependent && analysis.entity_table[r.entity]
                                               .details()
                                               .alias_expansion.unqualified()) {
        if (dependent_value_depth && !alias_value_trial) {
            alias_value_refused = true;
            return refuse("an alias template's specialization of dependent "
                          "arguments and a non-dependent type in a "
                          "value-dependent template argument (clang "
                          "evaluates it)");
        }
        QualifiedType x =
            analysis.entity_table[r.entity].details().alias_expansion;
        /* (its value arguments that name the alias's parameters kept,
           Impl<sizeof...(R) != 0>: alias_mangled_expansion_of; in a
           value-dependent argument clang has the value) */
        QualifiedType kept = analysis.alias_mangled_expansion_of(
            analysis.declared_or_none(r.entity));
        if (!dependent_value_depth && kept.unqualified())
            x = kept;
        return type(QualifiedType::make(x.unqualified(), x.cv() | t.cv()),
                    member_class);
    }
    if (r.kind == Type::Kind::Fundamental && !t.cv() &&
        (r.fundamental == FundamentalType::BuiltinVaList ||
         r.fundamental == FundamentalType::BuiltinVaListTag))
        return va_list_type(t);
    /* [abi:mangling-type] <type> ::= <builtin-type> */
    if (r.kind == Type::Kind::Fundamental && !t.cv())
        return builtin_type(r.fundamental);
    if (r.kind == Type::Kind::Placeholder && !t.cv())
        return placeholder_type(r);
    /* (a leveled parameter is a candidate of its own, not the type the
       specialization's T_ names) */
    /* (an enclosing template's parameter in a constraint's type: T_ as
       the specialization names it) */
    if (!t.cv() && r.kind == Type::Kind::TemplateParameter)
        for (const auto &o : analysis.outer_parameters)
            if (analysis.index_of(o.stand_in) == r.entity) {
                ScopedValue<EntityIndex> unleveled(leveled_template, 0);
                return type(analysis.entity_table[o.parameter].type);
            }
    /* (a partial specialization's parameter, in its class's member alias:
       apart from an own parameter's T_ when only one is a pack) */
    if (!t.cv() && r.kind == Type::Kind::TemplateParameter &&
        partial_alias_pattern) {
        EntityIndex pattern = partial_alias_pattern;
        ScopedValue<EntityIndex> written(partial_alias_pattern, 0);
        return template_param_of_constraint(pattern,
                                            analysis.declared_of(r.entity));
    }
    if (!t.cv() && r.kind == Type::Kind::TemplateParameter &&
        leveled_template) {
        Optional<sema::Declared> own = analysis.constraint_own_type_parameter(
            analysis.template_name_of(leveled_template),
            analysis.entity_table[r.entity].value);
        if (!own)
            return refuse("a template parameter in a constraint's type");
        return template_param_of_constraint(leveled_template, own.value());
    }
    /* [abi:mangling-type] <type> ::= <substitution> */
    if (substitution(t, member_class))
        return true;
    bool qualified = t.cv() && r.kind != Type::Kind::Array;
    if (!qualified && r.kind == Type::Kind::Dependent &&
        analysis.entity_table[r.entity].kind == Entity::Kind::DependentWritten)
        return type_of_written(t, member_class);
    if (!type_alternative(t, member_class))
        return refuse(type_kind_description(r.kind));
    /* [abi:mangling-compression]: a standard abbreviation of a whole
       specialization (So, Si, Sd, Ss) is no candidate (_Z1fRSoS_: S_ is
       the reference) */
    if (r.kind == Type::Kind::ClassType &&
        std_substitution(r.entity) != Terminal::EEnd)
        return true;
    add_candidate(t, member_class);
    return true;
}

/* (what kind of type the mangler has no rule for, for refuse) */
const char *ItaniumMangler::type_kind_description(Type::Kind kind)
{
    static const struct {
        Type::Kind kind;
        const char *text;
    } kinds[] = {
        {.kind = Type::Kind::ClassType, .text = "a class type"},
        {.kind = Type::Kind::Enumeration, .text = "an enumeration type"},
        {.kind = Type::Kind::Dependent, .text = "a dependent type"},
        {.kind = Type::Kind::Placeholder, .text = "a placeholder type"},
        {.kind = Type::Kind::Function, .text = "a function type"},
        {.kind = Type::Kind::PointerToMember,
         .text = "a pointer-to-member type"},
        {.kind = Type::Kind::PackExpansion, .text = "a pack expansion type"},
    };
    const char *what = "a type of a kind it has no rule for";
    for (const auto &k : kinds)
        if (kind == k.kind)
            what = k.text;
    return what;
}

/* the <type> alternatives that are substitution candidates, the
   candidate added by type(); false for a type with no rule */
bool ItaniumMangler::type_alternative(QualifiedType t, EntityIndex member_class)
{
    const struct Type &r = record(t);
    /* [abi:mangling-type] <type> ::= <qualified-type> */
    if (t.cv() && r.kind != Type::Kind::Array)
        return cv_qualified_type(t);
    switch (r.kind) {
    /* [abi:mangling-type] <type> ::= P <type> */
    case Type::Kind::Pointer:
        enc.write(Terminal::PPointer);
        return type(r.operand);
    /* [abi:mangling-type] <type> ::= R <type> */
    case Type::Kind::LvalueReference:
        enc.write(Terminal::RLvalueReference);
        return type(r.operand);
    /* [abi:mangling-type] <type> ::= O <type> */
    case Type::Kind::RvalueReference:
        enc.write(Terminal::ORvalueReference);
        return type(r.operand);
    /* [abi:mangling-type] <type> ::= C <type>  # complex pair (C99) */
    case Type::Kind::Complex:
        enc.write(Terminal::CComplexPair);
        return type(r.operand);
    case Type::Kind::PointerToMember:
        return pointer_to_member_type(t);
    case Type::Kind::BlockPointer:
        /* [abi:mangling-type]'s vendor extended type qualifier, as clang
           mangles a block pointer ([ext:clang_blocks]) */
        enc.write(Terminal::UVendorQualifier);
        enc.source_name("block_pointer");
        return type(r.operand);
    case Type::Kind::Atomic:
        /* [abi:mangling-type]'s vendor extended type qualifier, as clang
           mangles _Atomic(T) ([ext:clang_atomic]) */
        enc.write(Terminal::UVendorQualifier);
        enc.source_name("_Atomic");
        return type(r.operand);
    case Type::Kind::BitInt:
        return bit_int_type(r);
    case Type::Kind::PackExpansion:
        /* [abi:mangle.function-type]: a pack expansion,

               <type> ::= Dp <type>
        */
        enc.write(Terminal::DpPackExpansion);
        return type(r.operand);
    case Type::Kind::Function:
        /* [abi:mangling-type] <type> ::= <function-type> */
        return function_type(t);
    case Type::Kind::Array:
        /* [abi:mangling-type] <type> ::= <array-type> */
        return array_type(t);
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
        /* [abi:mangling-type] <type> ::= <class-enum-type> */
        return class_enum_type(t);
    case Type::Kind::Dependent:
        if (analysis.entity_table[r.entity].kind ==
            Entity::Kind::DependentMember)
            return nested_name_of_dependent_member(
                analysis.declared_of(r.entity));
        if (analysis.entity_table[r.entity].kind ==
            Entity::Kind::TypeTransformation)
            return type_transformation(r);
        return class_enum_type(t);
    case Type::Kind::TemplateParameter:
        /* [abi:mangling-type] <type> ::= <template-param> */
        template_param(analysis.entity_table[r.entity].value);
        return true;
    case Type::Kind::Matrix:
        return matrix_type(r);
    default:
        if (is_vector_kind(r.kind))
            return vector_type(r);
        return false;
    }
}

/* [impl.clang] the vendor's va_list types, each a <substitution>
   candidate as a <class-enum-type>: AAPCS64's std::__va_list (C++ ABI for
   the Arm 64-bit Architecture, 4.2.2), and x86-64 System V's struct
   __va_list_tag, a <source-name> (a va_list parameter is
   P13__va_list_tag) */
bool ItaniumMangler::va_list_type(QualifiedType t)
{
    if (substitution(t))
        return true;
    if (record(t).fundamental == FundamentalType::BuiltinVaList) {
        enc.write(Terminal::StStdPrefix);
        enc.source_name("__va_list");
    } else
        enc.source_name("__va_list_tag");
    add_candidate(t);
    return true;
}

/* [abi:mangling-builtin]: a template's declared return type auto or
   decltype(auto), a builtin type:

       <builtin-type> ::= Da
                      ::= Dc

   Constrained by a concept C ([dcl.spec.auto]/1), Dk (DK of
   decltype(auto)) then C's <name>, as clang (the ABI's <type-constraint>,
   later than the version fetched) */
bool ItaniumMangler::placeholder_type(const struct Type &r)
{
    static constexpr Terminal codes[2][2] = {
        {Terminal::DaAutoType, Terminal::DcDecltypeAutoType},
        {Terminal::DkConstrainedAutoType,
         Terminal::DKConstrainedDecltypeAutoType}};
    const Type::PlaceholderParts parts = r.placeholder();
    const uint32_t at = parts.number;
    /* [impl.clang]: a placeholder for a deduced class type is mangled as
       the template's name (<class-enum-type>) */
    if (parts.form == Type::PlaceholderForm::ClassTemplate)
        return template_template_arg(
            analysis.declared_of(
                analysis.deduced_template_name(EntityIndex{at})),
            0);
    Optional<sema::Declared> concept_entity;
    if (at)
        concept_entity = analysis.placeholder_concept(at);
    /* (a type-constraint with arguments or a qualifier: no rule yet) */
    if (at && !concept_entity)
        return false;
    enc.write(
        codes[at != 0][parts.form == Type::PlaceholderForm::DecltypeAuto]);
    return !at || name(concept_entity.value());
}

/* [abi:mangle.pointer-to-member-type]: "Pointer-to-member types encode the
   class and member types":

       <pointer-to-member-type> ::= M <class type> <member type>

   a member function type is a candidate of its class (member_class) */
bool ItaniumMangler::pointer_to_member_type(QualifiedType t)
{
    const struct Type &r = record(t);
    enc.write(Terminal::MPointerToMember);
    /* [temp.dep.type]/9: a template's own declaration may have a dependent
       type for the class (types::dependent_pointer_to_member, bound), a
       template parameter or a member of one: T::type::* */
    TypeIndex cls = analysis.entity_table[r.entity].type.unqualified();
    if (!r.entity && r.bound)
        cls = type_index_in(r.bound);
    bool class_ok = false;
    if (cls) {
        class_ok = type(QualifiedType::make(cls, cv_none));
    } else if (encoding_template) {
        /* (a class that is a template parameter: its candidate, or its
           <template-param>) */
        bool subst = false;
        uint64_t param_pos = analysis.entity_table[r.entity].value;
        for (size_t i = 0; i < enc.candidate_count(); i++) {
            const Candidate &k = enc.candidate_at(i);
            if (k.type.unqualified() && !k.expansion && !k.type.cv() &&
                record(k.type).kind == Type::Kind::TemplateParameter &&
                analysis.entity_table[record(k.type).entity].value ==
                    param_pos) {
                type(k.type);
                subst = true;
                break;
            }
        }
        if (!subst)
            template_param(param_pos);
        class_ok = true;
    }
    EntityIndex owner = 0;
    if (record(r.operand).kind == Type::Kind::Function)
        owner = r.entity;
    return class_ok && type(r.operand, owner);
}

/* [abi:mangling-builtin]:

       <builtin-type> ::= DB <number> _
                      ::= DB <instantiation-dependent expression> _

   A dependent width here is a non-type template parameter.  Clang
   substitutes repeated _BitInt types, so they stay in the substitution
   table for interoperation. */
bool ItaniumMangler::bit_int_type(const struct Type &r)
{
    if (r.fundamental == FundamentalType::UnsignedInt)
        enc.write(Terminal::DUUnsignedBitInt);
    else
        enc.write(Terminal::DBBitInt);
    if (r.entity)
        template_param(analysis.entity_table[r.entity].value);
    else
        enc.number(r.bound);
    enc.write(Terminal::Underscore);
    return true;
}

/* an ext_vector_type ([ext:clang_ext_vector_type]) as clang mangles it:
   Dv, the element count (a dependent one: its template parameter), _ and
   the element type */
bool ItaniumMangler::vector_type(const struct Type &r)
{
    enc.write(Terminal::DvVector);
    if (r.entity)
        template_param(analysis.entity_table[r.entity].value);
    else
        enc.number(r.bound);
    enc.write(Terminal::Underscore);
    return type(r.operand);
}

/* a matrix_type ([ext:clang_matrix_type]) as clang mangles it, a vendor
   extended type with the size_t dimensions as literals (a dependent one: its
   template parameter) and the element type:
   u11matrix_typeI Lm<rows>E Lm<columns>E <type> E */
bool ItaniumMangler::matrix_type(const struct Type &r)
{
    enc.write(Terminal::UVendorType);
    enc.source_name("matrix_type");
    enc.write(Terminal::ITemplateArgs);
    if (r.entity) {
        enc.write(Terminal::XTemplateArgExpression);
        template_param(analysis.entity_table[r.entity].value);
        enc.write(Terminal::EEnd);
    } else {
        expr_primary_value(FundamentalType::UnsignedLongInt, false,
                           r.bound & 0xffffffffu);
    }
    if (r.second_entity) {
        enc.write(Terminal::XTemplateArgExpression);
        template_param(analysis.entity_table[r.second_entity].value);
        enc.write(Terminal::EEnd);
    } else {
        expr_primary_value(FundamentalType::UnsignedLongInt, false,
                           r.bound >> 32);
    }
    bool done = type(r.operand);
    enc.write(Terminal::EEnd);
    return done;
}

/* [abi:mangling-builtin]'s vendor extended type, as clang mangles a type
   transformation of a dependent operand:

       <builtin-type> ::= u <source-name> [<template-args>]

   the keyword's name, its operand the one template-arg */
bool ItaniumMangler::type_transformation(const struct Type &r)
{
    uint64_t operand = analysis.entity_table[r.entity].value;
    enc.write(Terminal::UVendorType);
    bool done = source_name(analysis.entity_table[r.entity].name);
    if (done) {
        enc.write(Terminal::ITemplateArgs);
        done = type(QualifiedType::make(
            type_index_in(operand & 0xffffffffu),
            Qualifiers::from_raw(static_cast<uint8_t>(operand >> 32))));
        enc.write(Terminal::EEnd);
    }
    return done;
}

/*
 * A dependent type known by how it is written (entity::Kind::
 * dependent_written): typename Q::template X<args>, __make_integer_seq's
 * specialization, or a decltype, [abi:mangle.decltype]:
 *
 *     <decltype> ::= Dt <expression> E
 *                ::= DT <expression> E
 *
 * Dt selects the declared type of an unparenthesized identifier or member
 * access. DT selects the expression form, including a parenthesized
 * identifier or member access.  The candidate its own.
 */
bool ItaniumMangler::type_of_written(QualifiedType t, EntityIndex member_class)
{
    EntityIndex w = record(t).entity;
    auto n = SyntaxRef(
        NodeIndex(static_cast<uint32_t>(analysis.entity_table[w].value)));
    if (n.is(SyntaxKind::TypenameSpecifier))
        return typename_of_written(t, n);
    if (n.is(SyntaxKind::SimpleTemplateId))
        return make_integer_seq_of_written(t);
    DecltypeSpecifierWritten decltype_ = n.decltype_specifier().written();
    if (!decltype_ || !encoding_template)
        return false;
    SyntaxElement operand = decltype_.operand();
    if (operand.is_token() || member_access_any(operand))
        enc.write(Terminal::DtDecltypeEntity);
    else
        enc.write(Terminal::DTDecltypeExpression);
    bool done = false;
    {
        ScopedValue<uint32_t> first(written_first,
                                    analysis.entity_table[w].first_member);
        ScopedValue<uint32_t> count(written_count,
                                    analysis.entity_table[w].member_count);
        ScopedValue<EntityIndex> scope(written_scope,
                                       analysis.entity_table[w].enclosing);
        done = expression_of_written(operand);
        pack_element = UINT32_MAX;
    }
    enc.write(Terminal::EEnd);
    if (!done)
        return refuse(type_kind_description(Type::Kind::Dependent));
    add_candidate(t, member_class);
    return true;
}

/* typename Q::name written as an expression's type, T() with the default
   argument of a template parameter substituted (libstdc++'s
   typename __promote<_Tp>::__type()): N <Q's prefix> <source-name> E, its
   own candidate (the node stands for the type, which no record holds) */
bool ItaniumMangler::typename_head_of_written(SyntaxElement head)
{
    if (!head.is(SyntaxKind::TypenameSpecifier))
        return false;
    SyntaxRef n = head;
    TypenameSpecifierNamed named = n.typename_specifier().named();
    if (!named || !named.name() || !named.name().is_identifier())
        return false;
    /* (one candidate per element of a pack the qualifier names) */
    EntityIndex pseudo{0x80000000U + n.index().index() * 64U +
                       (pack_element & 63U)};
    if (substitution_of_scope(pseudo))
        return true;
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        if (binding.cast != n.index().index() ||
            (binding.element != UINT32_MAX && binding.element != pack_element))
            continue;
        enc.write(Terminal::NNestedName);
        if (!prefix_of_dependent_member(binding.type.unqualified()) ||
            !source_name(analysis.token_identifier(named.name().token())))
            return false;
        enc.write(Terminal::EEnd);
        add_scope_candidate(pseudo);
        operand_dependent = true;
        return true;
    }
    return false;
}

/* Q::template X<args>:: written as the qualifier of a dependent member,
   typename Q::template X<A>::name: <Q's prefix> X I <args> E, the whole
   its own candidate (clang's N St5decayIT_E4type6rebindIiE5otherE) */
bool ItaniumMangler::nested_name_of_written(QualifiedType t, SyntaxRef n)
{
    if (substitution(t))
        return true;
    EntityIndex w = record(t).entity;
    uint32_t wf = analysis.entity_table[w].first_member;
    uint32_t wc = analysis.entity_table[w].member_count;
    SyntaxElement id;
    SyntaxElement previous;
    for (SyntaxElement e : n.elements()) {
        if (e.is(SyntaxKind::SimpleTemplateId))
            id = e;
        previous = e;
    }
    if (!id || !previous.is(PreprocessingOpOrPunc::ColonColon))
        return false;
    QualifiedType qualifier;
    for (const auto &b : analysis.written_bindings.run(wf, wc))
        if (b.cast == n.index().index() && b.element == 0)
            qualifier = b.type;
    SyntaxRef id_node = id;
    TemplateId template_id = id_node;
    SimpleTemplateIdTemplateId named =
        template_id.simple_template_id().template_id();
    if (!qualifier.unqualified() || !named.name().is_identifier() ||
        !prefix_of_dependent_member(qualifier.unqualified()) ||
        !source_name(analysis.token_identifier(named.name().token())))
        return false;
    OwnedArray<SyntaxElement> written;
    template_arguments_written(template_id, written);
    enc.write(Terminal::ITemplateArgs);
    for (SyntaxElement a : written) {
        if (!a.is(SyntaxKind::TypeId))
            return false;
        SyntaxRef a_node = a;
        bool found = false;
        for (const auto &b : analysis.written_bindings.run(wf, wc))
            if (b.cast == a_node.index().index() && !found) {
                found = type(b.type);
                if (!found)
                    return false;
            }
        if (!found)
            return false;
    }
    enc.write(Terminal::EEnd);
    add_candidate(t);
    return true;
}

/* typename Q::template X<args>: N <Q's prefix> X I <args> E E */
bool ItaniumMangler::typename_of_written(QualifiedType t, SyntaxRef n)
{
    EntityIndex w = record(t).entity;
    uint32_t wf = analysis.entity_table[w].first_member;
    uint32_t wc = analysis.entity_table[w].member_count;
    uint32_t first = wc;
    for (auto [i, binding] : enumerate(analysis.written_bindings.run(wf, wc)))
        if (binding.cast == n.index().index()) {
            first = i;
            break;
        }
    TypenameSpecifierNamed named = n.typename_specifier().named();
    SimpleTemplateIdTemplateId id;
    if (named && named.template_id())
        id = named.template_id().simple_template_id().template_id();
    /* typename Q::name, Q a dependent specialization (libstdc++'s
       typename __promote<_Tp>::__type): N <Q's prefix> <source-name> E */
    if (first != wc && !id && named && named.name() &&
        named.name().is_identifier()) {
        const auto &only = analysis.written_bindings[wf + first];
        enc.write(Terminal::NNestedName);
        if (!prefix_of_dependent_member(only.type.unqualified()) ||
            !source_name(analysis.token_identifier(named.name().token())))
            return false;
        enc.write(Terminal::EEnd);
        add_candidate(t);
        return true;
    }
    if (first == wc || !id || !id.name().is_identifier())
        return false;
    const auto &q = analysis.written_bindings[wf + first];
    enc.write(Terminal::NNestedName);
    if (!prefix_of_dependent_member(q.type.unqualified()) ||
        !source_name(analysis.token_identifier(id.name().token())))
        return false;
    /* (a non-type argument written: the arguments in the order written,
       each type the next binding, each value an expression as
       template_args_of_written writes it) */
    OwnedArray<SyntaxElement> written;
    template_arguments_written(named.template_id(), written);
    bool values = false;
    for (SyntaxElement a : written)
        values |= !a.is(SyntaxKind::TypeId);
    if (values) {
        ScopedValue<uint32_t> in_first(written_first, wf);
        ScopedValue<uint32_t> in_count(written_count, wc);
        enc.write(Terminal::ITemplateArgs);
        uint32_t next = first + 1;
        for (SyntaxElement a : written) {
            if (a.is(SyntaxKind::TypeId)) {
                if (next == wc ||
                    analysis.written_bindings[wf + next].cast !=
                        n.index().index() ||
                    !type(analysis.written_bindings[wf + next].type))
                    return false;
                next++;
                continue;
            }
            /* [abi:mangle.template-arg] <template-arg> ::= <expr-primary>
               | X <expression> E */
            bool literal = written_argument_is_primary(a);
            if (!literal)
                enc.write(Terminal::XTemplateArgExpression);
            if (!expression_of_written(a))
                return false;
            if (!literal)
                enc.write(Terminal::EEnd);
        }
        enc.write(Terminal::EEnd);
        enc.write(Terminal::EEnd);
        add_candidate(t);
        return true;
    }
    enc.write(Terminal::ITemplateArgs);
    for (uint32_t i = first + 1; i < wc; i++) {
        const auto &a = analysis.written_bindings[wf + i];
        if (a.cast != n.index().index())
            break;
        if (!type(a.type))
            return false;
    }
    enc.write(Terminal::EEnd);
    enc.write(Terminal::EEnd);
    add_candidate(t);
    return true;
}

/* [abi:mangling-type]: a template-id's <class-enum-type> <template-args>;
   [impl.clang] __make_integer_seq<B, T, N> of a dependent length keeps the
   builtin template's name (builtin_make_integer_seq's bindings) */
bool ItaniumMangler::make_integer_seq_of_written(QualifiedType t)
{
    const Entity &w = analysis.entity_table[record(t).entity];
    std::array<const SemanticAnalysis::WrittenBinding *, 3> parts = {};
    for (const auto &b :
         analysis.written_bindings.run(w.first_member, w.member_count)) {
        if (b.cast == w.value && !b.identifier && b.element < 3)
            parts[b.element] = &b;
    }
    if (!parts[0] || !parts[1] || !parts[2] || !parts[0]->specialization)
        return false;
    /* (the builtin template's name a candidate as a template prefix is; no
       entity: a scope of its own) */
    if (!substitution_of_scope(EntityIndex{UINT32_MAX})) {
        enc.source_name("__make_integer_seq");
        Candidate builtin;
        builtin.scope = EntityIndex{UINT32_MAX};
        enc.add_candidate(builtin);
    }
    enc.write(Terminal::ITemplateArgs);
    if (!template_template_arg(analysis.declared_of(parts[0]->specialization),
                               0) ||
        !type(parts[1]->type))
        return false;
    enc.write(Terminal::XTemplateArgExpression);
    if (parts[2]->specialization) {
        /* (a value-dependent argument of the alias that wrote it) */
        if (!dependent_value(analysis.declared_of(parts[2]->specialization),
                             false))
            return false;
    } else {
        template_param(parts[2]->pack_position - 1);
    }
    enc.write(Terminal::EEnd);
    enc.write(Terminal::EEnd);
    add_candidate(t);
    return true;
}

/*
 * [abi:mangling-builtin]:
 *
 *     <builtin-type> ::= v
 *                    ::= w
 *                    ::= b
 *                    ::= c
 *                    ::= a
 *                    ::= h
 *                    ::= s
 *                    ::= t
 *                    ::= i
 *                    ::= j
 *                    ::= l
 *                    ::= m
 *                    ::= x
 *                    ::= y
 *                    ::= f
 *                    ::= d
 *                    ::= e
 *                    ::= Di
 *                    ::= Ds
 *                    ::= Du
 *                    ::= Dn
 *                    ::= n
 *                    ::= o
 *
 * In the order of the section's table: void, wchar_t, bool, char, signed
 * char, unsigned char, short, unsigned short, int, unsigned int, long,
 * unsigned long, long long, unsigned long long, float, double, long double,
 * char32_t, char16_t, char8_t, std::nullptr_t, __int128, unsigned
 * __int128.  _Float16 is DF16_ (the
 * DF <number> _ form below); _BitInt(N) is type::Kind::bit_int's (type()).
 *
 *     <builtin-type> ::= DF <number> _
 */
bool ItaniumMangler::builtin_type(FundamentalType t)
{
    /* [impl.clang] __bf16 on arm64: AAPCS64's vendor type, u <source-name>
       ([abi:mangling-builtin]'s vendor extended type) */
    if (t == FundamentalType::Bfloat16 && !analysis.x86_64_target()) {
        enc.write(Terminal::UVendorType);
        enc.source_name("__bf16");
        return true;
    }
    return enc.builtin_type(t);
}

/*
 * [abi:mangle.qualified-type]:
 *
 *     <qualified-type> ::= <qualifiers> <type>
 *     <qualifiers> ::= <extended-qualifier>* <CV-qualifiers>
 *     <CV-qualifiers> ::= [r] [V] [K]
 *
 * With no extended qualifier (no vendor's).  The section orders the
 * qualifiers so K is closest to the type, and makes both the qualified
 * type and the type without its qualifiers substitution candidates, not a
 * type with only some of them.
 */
bool ItaniumMangler::cv_qualified_type(QualifiedType t)
{
    cv_qualifiers(t.cv());
    return type(QualifiedType::make(t.unqualified(), cv_none));
}

/* [abi:mangle.qualified-type]:

       <CV-qualifiers> ::= [r] [V] [K]

   restrict, volatile, const, in that order */
void ItaniumMangler::cv_qualifiers(Qualifiers cv)
{
    /* [ext:microsoft_unaligned] U <source-name>, the vendor qualifier
       before the others ([impl.clang]) */
    if (cv.has(cv_unaligned)) {
        enc.write(Terminal::UVendorQualifier);
        enc.source_name("__unaligned", 11);
    }
    if (cv.has(cv_restrict))
        enc.write(Terminal::RRestrictQualifier);
    if (cv.has(cv_volatile))
        enc.write(Terminal::VVolatileQualifier);
    if (cv.has(cv_const))
        enc.write(Terminal::KConstQualifier);
}

/* [abi:mangle.qualified-type]:

       <ref-qualifier> ::= R  # &
                       ::= O  # &&

   ref 1 &, 2 &&, 0 none */
void ItaniumMangler::ref_qualifier(RefQualifier ref)
{
    if (ref == RefQualifier::Lvalue)
        enc.write(Terminal::RLvalueRefQualifier);
    else if (ref == RefQualifier::Rvalue)
        enc.write(Terminal::ORvalueRefQualifier);
}

/*
 * [abi:mangle.function-type]:
 *
 *     <function-type> ::= [<CV-qualifiers>] [<exception-spec>] [Dx] F [Y] <bare-function-type> [<ref-qualifier>] E
 *
 * A function type starts the signature with its return type. Its CV and
 * reference qualifiers belong to the same substitution candidate.
 * The supported exception specification is Do (non-throwing).
 */
bool ItaniumMangler::function_type(QualifiedType t)
{
    const struct Type &function = record(t);
    cv_qualifiers(function.function_cv & (cv_volatile | cv_const));
    /* <exception-spec> ::= Do  # non-throwing */
    if (function.non_throwing)
        enc.write(Terminal::DoNonThrowing);

    enc.write(Terminal::FFunctionType);
    if (!result_type(function.operand))
        return false;
    if (!bare_function_type(t))
        return false;
    ref_qualifier(function.function_ref);
    enc.write(Terminal::EEnd);
    return true;
}

/*
 * [abi:mangle.array-type]:
 *
 *     <array-type> ::= A [<array bound number>] _ <element type>
 *                  ::= A <instantiation-dependent array bound expression> _ <element type>
 *
 * Omit an unknown bound. A dependent bound here is a template parameter.
 * Array CV-qualifiers go on the element type ([basic.type.qualifier]/3).
 */
bool ItaniumMangler::array_type(QualifiedType t)
{
    const struct Type &array = record(t);
    enc.write(Terminal::AArrayType);
    /* [abi:mangle.array-type]: an instantiation-dependent bound,

           <array-type> ::= A <instantiation-dependent array bound expression> _ <element type>

       a non-type template parameter's name, or an expression of one (its
       structure) */
    if (array.entity && array.bound) {
        if (!expression_of_structure(static_cast<uint32_t>(array.bound)))
            return false;
    } else if (array.entity)
        template_param(analysis.entity_table[array.entity].value);
    else if (array.bound_known)
        enc.number(array.bound);
    enc.write(Terminal::Underscore);

    QualifiedType element = array.operand;
    return type(
        QualifiedType::make(element.unqualified(), element.cv() | t.cv()));
}

} // namespace cplusplus
