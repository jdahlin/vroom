/*
 * mangling/names.cpp: [abi:mangle.name] <name>, <nested-name>, <prefix>, <unscoped-name>,
 * <unqualified-name> and <source-name>; [abi:mangling-operator] and
 * [abi:mangling-special-ctor-dtor]'s names of operators, constructors and
 * destructors.
 */
#include <string_view>

#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <nested-name>
 *            ::= <unscoped-name>
 *            ::= <local-name>
 *
 * No template scope yet.  An entity of the global namespace or of ::std
 * has an <unscoped-name>; a member of another namespace or of a class a
 * <nested-name>; an entity of a function's block scope a <local-name>
 * ([abi:mangling-scope]).
 */
bool ItaniumMangler::name(sema::Declared e)
{
    const Entities &table = analysis.entity_table;
    const sema::Scope scope = table[e].enclosing;
    /* (a closure type with a <data-member-prefix> is a <nested-name>) */
    if ((scope.is_global() || is_std(scope)) &&
        !table[e].details().closure_variable)
        return unscoped_name(e);
    EntityIndex local_class = 0;
    EntityIndex local = local_function(e, local_class);
    if (local && table[scope].kind == Entity::Kind::ClassType) {
        /* a member of a local class: Z <function encoding> E
           <nested-name> */
        if (!local_name_scope(analysis.function_of(local)))
            return false;
        /* [abi:mangling-scope] a default argument's scope:
           d [<number>] _ */
        default_argument_scope(local_class);
        if (!nested_name(e))
            return false;
        local_class_discriminator(local_class, local);
        return true;
    }
    if (table[scope].kind == Entity::Kind::ClassType ||
        table[scope].kind == Entity::Kind::NamespaceEntity)
        return nested_name(e);
    EntityIndex function = enclosing_function(table, e);
    if (!function && table[scope].kind == Entity::Kind::None)
        return refuse("a member of a class the analysis no longer knows "
                      "(its name held by a declaration it did not "
                      "analyse)");
    if (!function)
        return refuse("an entity whose scope is neither a class, a "
                      "namespace nor a function");
    return local_name(e, analysis.function_of(function));
}

/*
 * [abi:mangle.qualified-type]:
 *
 *     <CV-qualifiers> ::= [r] [V] [K]
 *     <ref-qualifier> ::= R  # &
 *                     ::= O  # &&
 *
 * A non-static member function's <nested-name> places these before the
 * prefix ([abi:mangle.name]). The member qualifiers here are volatile,
 * const, and the optional ref-qualifier.
 */
void ItaniumMangler::member_cv_ref_qualifiers(const Entity &x)
{
    cv_qualifiers(x.member_cv & (cv_volatile | cv_const | cv_unaligned));
    ref_qualifier(x.member_ref);
}

/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *
 * The CV-qualifiers and ref-qualifier are a non-static member function's
 * (the ones of its declarator).
 */
bool ItaniumMangler::nested_name(sema::Declared e)
{
    const Entity &x = analysis.entity_table[e];
    enc.write(Terminal::NNestedName);
    if (x.kind == Entity::Kind::Function && x.nonstatic_member)
        member_cv_ref_qualifiers(x);
    else if (x.kind == Entity::Kind::Function && x.explicit_object)
        enc.write(Terminal::HExplicitObject);
    if (!prefix(x.enclosing))
        return false;
    if (!unqualified_name(e))
        return false;
    enc.write(Terminal::EEnd);
    return true;
}

/*
 * [abi:mangle.name]:
 *
 *     <prefix> ::= <unqualified-name>
 *     <prefix> ::= <prefix> <unqualified-name>
 *     <prefix> ::= <substitution>
 *
 * A class or a namespace: of the global namespace its name, of another
 * scope that scope's prefix and its name.  [abi:mangling-compression]: a
 * prefix is a substitution candidate, a class's being its type's (the
 * class named again as a prefix or a type is the same candidate), a
 * namespace's its own; ::std as a prefix is the substitution St, which is
 * no candidate.  A local class starts the prefix: the <local-name>'s
 * function scope is written before the <nested-name> (local_name_scope).
 */
bool ItaniumMangler::prefix(sema::Scope scope)
{
    const Entities &table = analysis.entity_table;
    const Entity &c = table[scope];
    bool is_class = is_class_entity(scope);
    if (!is_class && c.kind != Entity::Kind::NamespaceEntity)
        return false;
    if (!is_class && is_std(scope)) {
        enc.write(Terminal::StStdPrefix);
        return true;
    }
    if (is_class && substitution(c.type))
        return true;
    /* ::std::string and the char streams as a prefix: their abbreviation,
       no candidate (_ZNSs4sizeEv); ::std::allocator<T> and another
       ::std::basic_string Sa or Sb and the arguments, a candidate as a
       whole */
    if (is_class && c.name && c.instantiation) {
        Terminal whole = std_substitution(scope);
        if (whole != Terminal::EEnd) {
            enc.write(whole);
            return true;
        }
        size_t length = 0;
        const char *identifier = spelling(c.name, &length);
        Terminal code = Terminal::EEnd;
        if (length == 9 && !memcmp(identifier, "allocator", 9))
            code = Terminal::SaStdAllocator;
        if (length == 12 && !memcmp(identifier, "basic_string", 12))
            code = Terminal::SbStdBasicString;
        if (c.instantiation && is_std(c.enclosing) &&
            !in_inline_namespace(scope.declared()) && code != Terminal::EEnd) {
            enc.write(code);
            if (!template_args(scope))
                return false;
            add_candidate(c.type);
            return true;
        }
    }
    if (is_class && c.instantiation &&
        substitution(analysis.specialized_template(scope).value())) {
        if (!template_args(scope))
            return false;
        add_candidate(c.type);
        return true;
    }
    if (!is_class && substitution(analysis.declared_of(scope)))
        return true;
    /* a local class: the function scope (local_name_scope) came before the
       <nested-name>, whose prefix starts at the class */
    bool local = is_class && !c.enclosing.is_global() &&
                 !is_class_entity(c.enclosing) &&
                 table[c.enclosing].kind != Entity::Kind::NamespaceEntity;
    if (!c.enclosing.is_global() && !local && !prefix(c.enclosing))
        return false;
    if (!unqualified_name(scope.declared()))
        return false;
    if (is_class && !class_template_args(scope.declared()))
        return false;
    if (is_class) {
        add_candidate(c.type);
    } else {
        Candidate x;
        x.scope = scope;
        enc.add_candidate(x);
    }
    return true;
}

/* [abi:mangling-compression]: ::std, which St abbreviates: the namespace
   std of the global namespace */
bool ItaniumMangler::is_std(sema::Scope scope) const
{
    return scope.std_namespace();
}

bool ItaniumMangler::in_inline_namespace(sema::Declared e) const
{
    EntityIndex s = analysis.entity_table[e].enclosing;
    return s &&
           analysis.entity_table[s].kind == Entity::Kind::NamespaceEntity &&
           analysis.entity_table[s].inline_;
}

/* whether e is declared, directly or not, within an unnamed namespace */
bool ItaniumMangler::in_unnamed_namespace(sema::Declared e) const
{
    const Entities &table = analysis.entity_table;
    for (sema::Scope s = analysis.scope_at(table[e].enclosing); !s.is_global();
         s = s.parent())
        if (table[s].kind == Entity::Kind::NamespaceEntity && !table[s].name)
            return true;
    return false;
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-name> ::= <unqualified-name>
 *                     ::= St <unqualified-name>
 *
 * The second for a member of ::std.
 */
bool ItaniumMangler::unscoped_name(sema::Declared e)
{
    if (!analysis.entity_table[e].enclosing.is_global())
        enc.write(Terminal::StStdPrefix);
    return unqualified_name(e);
}

/*
 * [abi:mangle.name]:
 *
 *     <unqualified-name> ::= <source-name>
 *
 * [impl.gnu] [impl.clang] Both put L before the source name of a function
 * or variable of namespace scope with internal linkage (a static
 * function), which the ABI does not have, so that it is not the symbol of
 * an external entity of that name: _ZL2f2v, _ZN1NL1fEv.  Not within an
 * unnamed namespace, whose name already keeps the symbol apart: both name
 * an unnamed namespace _GLOBAL__N_1 (_ZN12_GLOBAL__N_11fEv).
 */
bool ItaniumMangler::unqualified_name(sema::Declared e, bool as_type)
{
    if (!unqualified_name_without_tags(e, as_type))
        return false;
    abi_tags(e);
    return true;
}

/* [impl.clang] a function with enable_if: the vendor qualifier
   "U <source-name> <template-args>" of its conditions as written, between
   the function's <name> and its <bare-function-type>.  Each attribute's is
   a template argument, an expression that is no <expr-primary> between X
   and E */
bool ItaniumMangler::enable_if_qualifier(sema::Declared e)
{
    if (!analysis.entity_table[e].gnu_flags.has(GnuFlag::EnableIf))
        return true;
    uint32_t chain = analysis.entity_table[e].details().enable_if;
    if (!chain)
        return refuse("an enable_if condition that was not kept");
    enc.write(Terminal::UVendorQualifier);
    enc.write(Terminal::A9enableIfAttribute);
    enc.write(Terminal::ITemplateArgs);
    if (!enable_if_arguments(chain))
        return false;
    enc.write(Terminal::EEnd);
    return true;
}

/* the conditions of chain, the first attribute's first */
bool ItaniumMangler::enable_if_arguments(uint32_t chain)
{
    const EnableIfCondition condition = analysis.enable_if_chains[chain - 1];
    if (condition.previous && !enable_if_arguments(condition.previous))
        return false;
    EnableIfTerm::Kind first = analysis.enable_if_terms[condition.first].kind;
    bool operation = first == EnableIfTerm::Kind::PrefixOperator ||
                     first == EnableIfTerm::Kind::BinaryOperator ||
                     first == EnableIfTerm::Kind::Conditional ||
                     first == EnableIfTerm::Kind::Call;
    if (operation)
        enc.write(Terminal::XTemplateArgExpression);
    for (uint32_t i = 0; i < condition.count; i++)
        if (!enable_if_term_of(analysis.enable_if_terms[condition.first + i]))
            return false;
    if (operation)
        enc.write(Terminal::EEnd);
    return true;
}

bool ItaniumMangler::enable_if_term_of(const EnableIfTerm &term)
{
    switch (term.kind) {
    case EnableIfTerm::Kind::Literal:
        return expr_primary_value(term.type, term.negative, term.value);
    case EnableIfTerm::Kind::External:
        return expr_primary_external(analysis.declared_of(term.entity));
    case EnableIfTerm::Kind::PrefixOperator:
    case EnableIfTerm::Kind::BinaryOperator: {
        ItaniumOperator o = ItaniumOperator::None;
        if (term.kind == EnableIfTerm::Kind::PrefixOperator)
            o = prefix_operator(operator_written(term.op, 1));
        else
            o = operator_written(term.op, 2);
        if (o == ItaniumOperator::None)
            return refuse("an operator in an enable_if condition");
        enc.write(o);
        return true;
    }
    case EnableIfTerm::Kind::Conditional:
        enc.write(ItaniumOperator::QuConditional);
        return true;
    case EnableIfTerm::Kind::Call:
        enc.write(ItaniumOperator::ClCall);
        return true;
    case EnableIfTerm::Kind::ArgumentEnd:
        enc.write(Terminal::EEnd);
        return true;
    case EnableIfTerm::Kind::Parameter:
        function_param(static_cast<uint32_t>(term.value), cv_none, true);
        return true;
    case EnableIfTerm::Kind::Unmangled:
        break;
    }
    return refuse("a form of expression in an enable_if condition");
}

/* [abi:mangle.abi-tag]:

       <abi-tags> ::= <abi-tag> [<abi-tags>]
       <abi-tag> ::= B <source-name>

   after the name, sorted, each once, from GNU's __attribute__((abi_tag("tag")))
   (the string literal's characters).  [impl.gnu] [impl.clang] A function or
   variable also has the tags of its return type or its type that its name does
   not have already: S f() is _Z1fB1Tv for a tagged S. */
bool ItaniumMangler::same_tag(TokenIndex a, TokenIndex b)
{
    OwnedBuffer x;
    OwnedBuffer y;
    analysis.token_spelling(a, x.get());
    analysis.token_spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

bool ItaniumMangler::has_tag(const OwnedArray<TokenIndex> &tags, TokenIndex tag)
{
    bool found = false;
    for (TokenIndex t : tags)
        found = found || same_tag(t, tag);
    return found;
}

/* e's own abi_tag, or its template's */
TokenIndex ItaniumMangler::own_abi_tag(sema::Declared e)
{
    if (analysis.entity_table[e].abi_tag)
        return analysis.entity_table[e].abi_tag;
    return analysis.template_abi_tag(e);
}

/* the tags e's name carries: of the scopes around it (a namespace's too:
   libstdc++'s __cxx11, of std::string), of it, and of the template arguments
   of each specialization among them.  [impl.clang] Of a function around it, a
   local entity's name has the tags the function's encoding spells (B1x), not
   those of a namespace it names; and what that encoding named is a
   substitution after it, which brings none */
void ItaniumMangler::declared_abi_tags(sema::Declared e, AbiTags &tags)
{
    const Entities &table = analysis.entity_table;
    const sema::Scope scope = table[e].enclosing;
    if (!scope.is_global()) {
        sema::Declared around = analysis.declared_of(scope);
        if (table[around].kind == Entity::Kind::Function) {
            ScopedValue<bool> spelled(tags.spelled_only, true);
            encoding_abi_tags(around, tags);
        } else {
            declared_abi_tags(around, tags);
        }
    }
    TokenIndex own = own_abi_tag(e);
    if (own && table[e].kind == Entity::Kind::NamespaceEntity)
        if (!tags.enter_namespace(e))
            own = TokenIndex{};
    if (own && !has_tag(tags.names, own))
        tags.names.append(own);
    if (!table[e].instantiation)
        return;
    for (uint32_t i = 0; i < analysis.specialization_argument_count(e); i++)
        for (uint32_t k = 0;
             k < analysis.specialization_argument_elements(e, i); k++) {
            uint32_t element = k;
            if (analysis.specialization_argument_is_pack(e, i))
                element = k + 1;
            argument_abi_tags(e, i, element, tags);
        }
}

/* ... and those of a function's <bare-function-type>, which has the return
   type of a function template's specialization */
void ItaniumMangler::encoding_abi_tags(sema::Declared e, AbiTags &tags)
{
    declared_abi_tags(e, tags);
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Function ||
        record(x.type).kind != Type::Kind::Function)
        return;
    for (QualifiedType parameter :
         analysis.type_table.parameters(x.type.unqualified()))
        type_abi_tags(parameter, tags);
    if (x.instantiation)
        type_abi_tags(record(x.type).operand, tags);
}

/* the tags in the <template-arg> of element of argument i of e */
void ItaniumMangler::argument_abi_tags(sema::Declared e, uint32_t i,
                                       uint32_t element, AbiTags &tags)
{
    QualifiedType argument;
    Optional<sema::Declared> named;
    uint32_t parameter = 0;
    bool reference = false;
    if (analysis.specialization_type_argument(e, i, argument, element)) {
        type_abi_tags(argument, tags);
    } else if (analysis.specialization_template_name(e, i, named, parameter,
                                                     element)) {
        if (named)
            declared_abi_tags(analysis.declared_of(analysis.index_of(named)),
                              tags);
    } else if (analysis.specialization_address(e, i, named, reference,
                                               element)) {
        encoding_abi_tags(analysis.declared_of(analysis.index_of(named)), tags);
    } else if (analysis.specialization_argument_is_value(e, i, element)) {
        type_abi_tags(analysis.specialization_argument(e, i, element), tags);
    }
}

/* the tags of the classes and enumerations t is made of */
void ItaniumMangler::type_abi_tags(QualifiedType t, AbiTags &tags)
{
    const struct Type &r = record(t);
    switch (r.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Array:
        type_abi_tags(r.operand, tags);
        return;
    case Type::Kind::PointerToMember:
        type_abi_tags(r.operand, tags);
        if (r.entity)
            declared_abi_tags(analysis.declared_of(r.entity), tags);
        return;
    case Type::Kind::Function:
        if (!tags.enter(t))
            return;
        type_abi_tags(r.operand, tags);
        for (QualifiedType parameter :
             analysis.type_table.parameters(t.unqualified()))
            type_abi_tags(parameter, tags);
        return;
    case Type::Kind::ClassType:
    case Type::Kind::Enumeration:
        if (r.entity && tags.enter(t))
            declared_abi_tags(analysis.declared_of(r.entity), tags);
        return;
    default:
        return;
    }
}

/* [impl.gnu] [impl.clang] the tags e has from its type: not those the
   mangled name has already, of an enclosing name, of a template argument, of
   a parameter type, or of the return type the specialization of a function
   template mangles and the type a conversion function names */
void ItaniumMangler::implicit_abi_tags(sema::Declared e,
                                       OwnedArray<TokenIndex> &tags)
{
    const Entity &x = analysis.entity_table[e];
    AbiTags of_type;
    if (x.kind == Entity::Kind::Variable) {
        type_abi_tags(x.type, of_type);
    } else if (x.kind == Entity::Kind::Function && !x.instantiation &&
               !x.conversion_function &&
               record(x.type).kind == Type::Kind::Function) {
        type_abi_tags(record(x.type).operand, of_type);
    }
    if (of_type.names.empty())
        return;
    AbiTags written;
    encoding_abi_tags(e, written);
    for (TokenIndex tag : of_type.names)
        if (!has_tag(written.names, tag))
            tags.append(tag);
}

bool ItaniumMangler::has_abi_tag(sema::Declared e)
{
    OwnedArray<TokenIndex> implicit;
    implicit_abi_tags(e, implicit);
    return analysis.entity_table[e].abi_tag || !implicit.empty();
}

/* (clang writes no tag for a namespace's own name) */
void ItaniumMangler::abi_tags(sema::Declared e)
{
    if (analysis.entity_table[e].kind == Entity::Kind::NamespaceEntity)
        return;
    OwnedArray<TokenIndex> tags;
    if (TokenIndex own = own_abi_tag(e))
        tags.append(own);
    implicit_abi_tags(e, tags);
    OwnedBuffer last;
    for (size_t written = 0; written < tags.size(); written++) {
        /* the least tag above the last one (the spelling has its quotes) */
        OwnedBuffer next;
        for (TokenIndex tag : tags) {
            OwnedBuffer spelled;
            analysis.token_spelling(tag, spelled.get());
            std::string_view text(spelled.data(), spelled.size());
            if (written && text <= std::string_view(last.data(), last.size()))
                continue;
            if (!next.size() ||
                text < std::string_view(next.data(), next.size())) {
                next.clear();
                common::buffer_append(next.get(), text.data(), text.size());
            }
        }
        enc.write(Terminal::BAbiTag);
        enc.source_name(next.data() + 1, next.size() - 2);
        last.clear();
        common::buffer_append(last.get(), next.data(), next.size());
    }
}

bool ItaniumMangler::unqualified_name_without_tags(sema::Declared e,
                                                   bool as_type)
{
    const Entities &table = analysis.entity_table;
    const Entity &x = table[e];
    if (x.kind == Entity::Kind::NamespaceEntity && !x.name) {
        enc.source_name("_GLOBAL__N_1");
        return true;
    }
    if (x.kind == Entity::Kind::Variable && x.details().binding_count) {
        /* [abi:mangle.name] "<unqualified-name> ::= DC <source-name>+ E":
           a structured binding declaration's variable e ([dcl.struct.bind]/1),
           by its structured bindings' names; [impl.clang] without L for
           internal linkage */
        enc.write(Terminal::DCStructuredBinding);
        for (uint32_t k = 0; k < x.details().binding_count; k++)
            if (!source_name(table[x.details().first_binding + k].name))
                return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    bool namespace_scope =
        x.enclosing.is_global() ||
        table[x.enclosing].kind == Entity::Kind::NamespaceEntity;
    /* [impl.clang]: L for a name declared with internal linkage, not for
       a specialization whose internal linkage is its arguments' */
    Entity::Linkage declared = x.linkage_of_name;
    if (x.instantiation && x.kind == Entity::Kind::Function)
        declared = table[analysis.specialized_template(e)].linkage_of_name;
    if (declared == Entity::Linkage::Internal && namespace_scope &&
        (x.kind == Entity::Kind::Function ||
         x.kind == Entity::Kind::Variable) &&
        !in_unnamed_namespace(e) && !x.unnamed_type_linkage &&
        !x.operator_function && !anonymous_union_variable(e))
        enc.write(Terminal::LInternalLinkage);
    if (x.special != Entity::SpecialMember::None) {
        /* [impl.clang] an inherited default constructor is named as
           the class's own */
        EntityIndex inherited = x.details().inherited_constructor;
        if (!analysis.type_table[x.type.unqualified()].parameter_count)
            inherited = 0;
        return ctor_dtor_name(x.special, inherited);
    }
    if (x.operator_function)
        return operator_name(x);
    if (x.conversion_function) {
        /* [abi:mangling-operator]: "<operator-name> ::= cv <type> # (cast)" */
        enc.write(Terminal::CvCast);
        if (x.instantiation) {
            sema::Declared tmpl = analysis.specialized_template(e).value();
            ScopedValue<EntityIndex> in_template(encoding_template, tmpl);
            return type(
                analysis
                    .type_table[analysis.entity_table[tmpl].type.unqualified()]
                    .operand);
        }
        /* [abi:mangle.qualified-type]: operator auto's type as declared,
           Da (the entity's has the deduced type, [dcl.spec.auto]/13) */
        if (x.details().declared_returns.unqualified())
            return type(x.details().declared_returns);
        return type(analysis.type_table[x.type.unqualified()].operand);
    }
    if (x.kind == Entity::Kind::Function && x.name) {
        /* [abi:mangling-operator]: "<operator-name> ::= li <source-name>
           # operator \"\"": a literal operator, named operator""X */
        size_t length = 0;
        const char *bytes = spelling(x.name, &length);
        if (length > 10 && !memcmp(bytes, "operator\"\"", 10)) {
            enc.write(Terminal::LiLiteralOperator);
            enc.source_name(bytes + 10, length - 10);
            return true;
        }
    }
    if (is_class_entity(e) && x.details().lambda)
        return closure_type_name(analysis.class_of(e));
    bool unnamed = !x.name && !x.details().linkage_name &&
                   (is_class_entity(e) || is_enum_entity(e));
    if (unnamed) {
        if (EntityIndex function = enclosing_function(table, e)) {
            /* [impl.clang]: as a closure type, one of a function that is
               neither inline nor a specialization is unique to the
               translation unit, $_N */
            if (!closure_numbered(e))
                return translation_unit_number(e);
            /* [abi:mangling.named]: <unnamed-type-name> ::= Ut [ <nonnegative number> ] _ */
            enc.write(Terminal::UtUnnamedType);
            if (uint64_t ordinal = local_class_ordinal(e, function))
                enc.number(ordinal - 1);
            enc.write(Terminal::Underscore);
            return true;
        }
    }
    if (unnamed && !x.enclosing.is_global() && is_class_entity(x.enclosing)) {
        /* [abi:mangling.named]: an unnamed class of a class (clang's
           _ZN1OUt0_C2Ev): Ut, the number of the unnamed classes and
           enumerations of the class before it, less one, and _ */
        uint64_t before = 0;
        for (EntityIndex other{1u}; other < e; other++) {
            const Entity &k = table[other];
            if (k.enclosing == x.enclosing && !k.name &&
                !k.details().linkage_name && !k.details().lambda &&
                (is_class_entity(other) || is_enum_entity(other)))
                before++;
        }
        enc.write(Terminal::UtUnnamedType);
        if (before)
            enc.number(before - 1);
        enc.write(Terminal::Underscore);
        return true;
    }
    /* [impl.clang]: one of namespace scope with no name for linkage
       purposes is unique to the translation unit too */
    if (unnamed && (x.enclosing.is_global() ||
                    table[x.enclosing].kind == Entity::Kind::NamespaceEntity))
        return translation_unit_number(e);
    /* [dcl.typedef]/9: an unnamed class's name for linkage purposes */
    if (!x.name && (is_class_entity(e) || is_enum_entity(e))) {
        if (x.details().linkage_name)
            return source_name(x.details().linkage_name);
        return false;
    }
    return source_name(x.name);
}

/*
 * [abi:mangling-special-ctor-dtor]:
 *
 *     <ctor-dtor-name> ::= C1
 *                      ::= C2
 *                      ::= D0
 *                      ::= D1
 *                      ::= D2
 *
 * C1 and D1 are the complete object's, C2 and D2 the base object's, D0
 * the deleting destructor (variant 0), C5 and D5 (variant 5) the COMDAT
 * group's name when C1/D1 is an alias of C2/D2 ([impl.clang]).  The complete object constructor
 * of a class without virtual bases does what the base object constructor
 * does ([abi:mangling-special-ctor-dtor]); there are no allocating
 * constructors yet.
 */
bool ItaniumMangler::ctor_dtor_name(Entity::SpecialMember which,
                                    EntityIndex inherited)
{
    /* [abi:mangling-special-ctor-dtor]: "<ctor-dtor-name> ::= CI1 <type>
       ::= CI2 <type>": an inheriting constructor, by the base class whose
       constructor it was inherited from */
    bool complete = ctor_dtor_variant == 1;
    bool group = ctor_dtor_variant == 5;
    if (which != Entity::SpecialMember::Constructor) {
        if (group)
            enc.write(Terminal::D5ComdatDestructor);
        else if (complete)
            enc.write(Terminal::D1CompleteDestructor);
        else if (ctor_dtor_variant == 0)
            enc.write(Terminal::D0DeletingDestructor);
        else
            enc.write(Terminal::D2BaseDestructor);
    } else if (inherited && group) {
        enc.write(Terminal::CI5ComdatInheritingConstructor);
    } else if (group) {
        enc.write(Terminal::C5ComdatConstructor);
    } else if (inherited && complete) {
        enc.write(Terminal::CI1CompleteInheritingConstructor);
    } else if (inherited) {
        enc.write(Terminal::CI2BaseInheritingConstructor);
    } else if (complete) {
        enc.write(Terminal::C1CompleteConstructor);
    } else {
        enc.write(Terminal::C2BaseConstructor);
    }
    if (inherited) {
        /* [impl.clang] one inherited through another class's inheriting
           constructors is named by the class that declares the original;
           the class is no substitution candidate here */
        const Entities &table = analysis.entity_table;
        while (table[inherited].details().inherited_constructor)
            inherited = table[inherited].details().inherited_constructor;
        return class_enum_type(QualifiedType::make(
            table[table[inherited].enclosing].type.unqualified(), cv_none));
    }
    return true;
}

/*
 * [abi:mangle.name]:
 *
 *     <source-name> ::= <positive length number> <identifier>
 *     <identifier> ::= <unqualified source code identifier>
 *
 * The length is of the identifier's bytes (UTF-8 for one with a universal
 * character name, as clang and GCC write it).
 */
bool ItaniumMangler::source_name(uint32_t identifier)
{
    if (!identifier)
        return false;
    size_t length = 0;
    const char *bytes = spelling(identifier, &length);
    enc.source_name(bytes, length);
    return true;
}

/*
 * [abi:mangling-operator]:
 *
 *     <operator-name> ::= nw  # new
 *                     ::= na  # new[]
 *                     ::= dl  # delete
 *                     ::= da  # delete[]
 *                     ::= ps  # + (unary)
 *                     ::= ng  # - (unary)
 *                     ::= ad  # & (unary)
 *                     ::= de  # * (unary)
 *                     ::= co  # ~
 *                     ::= pl  # +
 *                     ::= mi  # -
 *                     ::= ml  # *
 *                     ::= dv  # /
 *                     ::= rm  # %
 *                     ::= an  # &
 *                     ::= or  # |
 *                     ::= eo  # ^
 *                     ::= aS  # =
 *                     ::= pL  # +=
 *                     ::= mI  # -=
 *                     ::= mL  # *=
 *                     ::= dV  # /=
 *                     ::= rM  # %=
 *                     ::= aN  # &=
 *                     ::= oR  # |=
 *                     ::= eO  # ^=
 *                     ::= ls  # <<
 *                     ::= lS  # <<=
 *                     ::= eq  # ==
 *                     ::= ne  # !=
 *                     ::= lt  # <
 *                     ::= le  # <=
 *                     ::= ss  # <=>
 *                     ::= nt  # !
 *                     ::= aa  # &&
 *                     ::= oo  # ||
 *                     ::= pp  # ++
 *                     ::= mm  # --
 *                     ::= cm  # ,
 *                     ::= pm  # ->*
 *                     ::= pt  # ->
 *                     ::= cl  # ()
 *                     ::= ix  # []
 *
 * and rs (>>), rS (>>=), gt (>), and ge (>=) (operators.inc).  The
 * operand count includes the implicit object ([over.unary]/1).
 */
bool ItaniumMangler::operator_name(const Entity &x)
{
    switch (x.details().allocation) {
    case AllocationFunction::New:
        enc.write(ItaniumOperator::NwNew);
        return true;
    case AllocationFunction::NewArray:
        enc.write(ItaniumOperator::NaNewArray);
        return true;
    case AllocationFunction::Delete:
        enc.write(ItaniumOperator::DlDelete);
        return true;
    case AllocationFunction::DeleteArray:
        enc.write(ItaniumOperator::DaDeleteArray);
        return true;
    default:
        break;
    }
    /* the operator of the function's operand count, else the one row of
       its token (++, ->, (), [] whatever their count) */
    const struct Type &function = analysis.type_table[x.type.unqualified()];
    unsigned operands =
        function.parameter_count + static_cast<unsigned>(x.nonstatic_member);
    unsigned arity = 2;
    if (operands == 1)
        arity = 1;
    ItaniumOperator o = operator_written(x.details().implemented, arity);
    for (unsigned other = 0; o == ItaniumOperator::None && other < 4; other++)
        o = operator_written(x.details().implemented, other);
    if (o == ItaniumOperator::None)
        return false;
    enc.write(o);
    return true;
}

} // namespace cplusplus
