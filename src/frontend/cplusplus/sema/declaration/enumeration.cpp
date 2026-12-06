/*
 * enumeration.cpp: sema::Enum, one enumeration ([dcl.enum]): what its
 * enum-head and its closing brace determine.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::sema
{

void Enum::publish(const EnumProperties &replacement) const
{
    uint32_t next = static_cast<uint32_t>(analysis->enum_records.size()) + 1;
    analysis->enum_records.append(replacement);
    analysis->entity_table.set(analysis->entity_table[id.index()],
                               &entity_details::properties, next);
}

void Enum::declare(bool scoped, bool is_fixed, fundamental_type fixed) const
{
    EnumProperties head;
    head.scoped = scoped;
    head.fixed_underlying = is_fixed;
    head.underlying = fixed;
    if (is_fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = analysis->promotion_of(fixed);
    publish(head);
}

void Enum::abandon() const
{
    EnumProperties unfinished = properties();
    unfinished.underlying = fundamental_type::none;
    unfinished.promoted = fundamental_type::none;
    unfinished.abandoned = true;
    publish(unfinished);
}

void Enum::type_enumerators(
    const owned_array<EnumeratorIndex> &enumerators) const
{
    for (EnumeratorIndex enumerator : enumerators)
        analysis->entity_table[enumerator.index()].type = type();
}

/* [dcl.enum]/7: "If the underlying type is not fixed, the type of each
   enumerator prior to the closing brace is determined as follows ..."; the
   underlying type is clang's (enum_specifier) */
bool Enum::define(unsigned positive_bits, unsigned negative_bits, bool packed,
                  const owned_array<EnumeratorIndex> &enumerators) const
{
    const implementation_defined_behavior &b = analysis->tokens.files.behavior;
    EnumProperties known = properties();
    bool fits = true;
    if (!known.fixed_underlying) {
        static constexpr auto signed_types = std::to_array<fundamental_type>(
            {fundamental_type::signed_char, fundamental_type::short_int,
             fundamental_type::int_, fundamental_type::long_int,
             fundamental_type::long_long_int});
        static constexpr auto unsigned_types = std::to_array<fundamental_type>(
            {fundamental_type::unsigned_char,
             fundamental_type::unsigned_short_int,
             fundamental_type::unsigned_int,
             fundamental_type::unsigned_long_int,
             fundamental_type::unsigned_long_long_int});
        /* the first type of the right signedness that holds the bits: from
           int ([dcl.enum]/7, clang's choice), from char when packed */
        size_t first = 2;
        if (packed)
            first = 0;
        unsigned int_width = fundamental_type_width(b, fundamental_type::int_);
        for (size_t k = first;
             k < 5 && known.underlying == fundamental_type::none; k++) {
            unsigned width = fundamental_type_width(b, signed_types[k]);
            if (negative_bits) {
                if (negative_bits <= width && positive_bits < width)
                    known.underlying = signed_types[k];
                known.promoted = known.underlying;
            } else if (positive_bits <= width) {
                known.underlying = unsigned_types[k];
                known.promoted = signed_types[k];
                if (positive_bits == width)
                    known.promoted = known.underlying;
            }
            /* [conv.prom]/3: what is narrower than int promotes to int */
            if (known.underlying != fundamental_type::none && width < int_width)
                known.promoted = fundamental_type::int_;
        }
        /* [dcl.enum]/7: none holds them (the caller's diagnostic): the
           widest of the signedness, the values wrapped in it */
        if (known.underlying == fundamental_type::none) {
            fits = false;
            known.underlying = fundamental_type::unsigned_long_long_int;
            if (negative_bits)
                known.underlying = fundamental_type::long_long_int;
            known.promoted = known.underlying;
        }
        known.positive_bits = static_cast<uint8_t>(positive_bits);
        known.negative_bits = static_cast<uint8_t>(negative_bits);
    }
    publish(known);
    analysis->entity_table[id.index()].defined = true;
    for (EnumeratorIndex enumerator : enumerators) {
        struct entity &constant = analysis->entity_table[enumerator.index()];
        __int128 value = integer_value(
            b, analysis->fundamental_of(constant.type), constant.value);
        constant.value = integer_wrap(b, known.underlying,
                                      static_cast<unsigned __int128>(value));
    }
    type_enumerators(enumerators);
    return fits;
}

bool Enum::holds(__int128 n) const
{
    const EnumProperties &known = properties();
    if (known.fixed_underlying || !defined())
        return true;
    unsigned neg = known.negative_bits;
    unsigned width = known.positive_bits;
    __int128 low = 0;
    if (neg) {
        if (width + 1 > neg)
            width = width + 1;
        else
            width = neg;
        low = -(static_cast<__int128>(1) << (width - 1));
        width = width - 1;
    }
    __int128 high = (static_cast<__int128>(1) << width) - 1;
    return n >= low && n <= high;
}

analysis_result Enum::add_enumerator(SyntaxRef n, token_index at,
                                     fundamental_type value_type,
                                     __int128 value, bool value_unknown,
                                     EnumeratorIndex &added) const
{
    auto &entities = analysis->entity_table;
    const implementation_defined_behavior &b = analysis->tokens.files.behavior;
    entity_index scope = entities[id.index()].enclosing;
    uint32_t name = analysis->tokens.identifier(at);
    entity_index conflict = entities.find(scope, name);
    entity_index enumerator_scope = scope;
    if (scoped()) {
        enumerator_scope = id.index();
        conflict = entities.find(enumerator_scope, name);
    }
    entity_index hidden_by_enumerator = {};
    if (conflict) {
        entity::Kind kind = entities[conflict].kind;
        if (kind == entity::Kind::none)
            return analysis->not_supported_because(
                n, "basic.scope.declarative",
                "an enumerator name held by an unanalysed declaration");
        /* [basic.scope.declarative]/4: "Given a set of declarations in a
           single declarative region, each of which specifies the same
           unqualified name, they shall all refer to the same entity" */
        if (kind == entity::Kind::enumerator ||
            kind == entity::Kind::variable || kind == entity::Kind::function)
            return analysis->ill_formed_at_token(at,
                                                 "the enumerator's name is "
                                                 "declared in the scope "
                                                 "already",
                                                 "basic.scope.declarative");
        /* [basic.scope.hiding]/2: a class or enumeration name and an
           enumerator "declared in the same declarative region (in any
           order) with the same name": the class or enumeration name is
           hidden wherever the enumerator's is visible */
        if (kind != entity::Kind::class_type &&
            kind != entity::Kind::enumeration)
            return analysis->not_supported_because(
                n, "basic.scope.declarative",
                "an enumerator name that conflicts with a declaration");
        hidden_by_enumerator = conflict;
    }
    entity_index made =
        entities.make(entity::Kind::enumerator, name, enumerator_scope);
    struct entity &y = entities[made];
    /* "If the underlying type is fixed, the type of each enumerator prior to
       the closing brace is the underlying type" */
    y.type = qualified_type::make(analysis->type_table.fundamental(value_type),
                                  cv_none);
    y.value =
        integer_wrap(b, value_type, static_cast<unsigned __int128>(value));
    y.usable = constness::constant;
    if (value_unknown)
        y.usable = constness::unknown;
    y.defined = true;
    y.access = access();
    if (hidden_by_enumerator)
        entities.set(y, &entity_details::hidden_type, hidden_by_enumerator);
    entities.add_declaration(made, analysis->current_declaration);
    /* [basic.scope.pdecl]/5: "The point of declaration for an enumerator is
       immediately after its enumerator-definition."  [expr.prim.id.qual]/4:
       an unscoped enumerator is also named by a qualified-id of its
       enumeration */
    if (!scoped())
        entities.bind(scope, name, made);
    entities.bind(id.index(), name, made);
    added = EnumeratorIndex(made);
    return analysis_result::well_formed;
}

void Enum::redeclare() const
{
    analysis->entity_table.add_declaration(id.index(),
                                           analysis->current_declaration);
}

analysis_result Enum::introduce_enumerators(SyntaxRef n,
                                            entity_index scope) const
{
    auto &entity_table = analysis->entity_table;
    entity_index enumeration = id.index();
    type_index own = type().unqualified();
    bool any = false, seen = false;
    /* (the enumerators are made after their enumeration's entity, an
       opaque declaration's too) */
    for (entity_index en = enumeration + 1; en.index() < entity_table.size();
         en++) {
        const entity &x = entity_table[en];
        /* (an unscoped enumeration's enumerators are declared in the
           scope that encloses it, [basic.scope.enum]/1: they have its type) */
        if (x.kind != entity::Kind::enumerator ||
            (x.enclosing != enumeration && x.type.unqualified() != own))
            continue;
        entity_index prior = entity_table.find(scope, x.name);
        /* [enum.udecl]/1: "as if by a using-declaration for each
           enumerator": [namespace.udecl]/14 an enumerator of another
           enumeration conflicts */
        seen = true;
        /* [namespace.udecl]/10: outside a class a using-declaration may
           name what the scope already declares (the enumeration's own scope
           or an earlier using enum of it, CWG2877) */
        if (prior && prior == en) {
            if (entity_table[scope].kind != entity::Kind::class_type)
                any = true;
            continue;
        }
        /* (the same enumeration's enumerator, held by another entity of
           it: an explicit specialization's member enumeration, named
           through a base's typedef in V8's regexp BytecodeOperands) */
        if (prior && entity_table[prior].kind == entity::Kind::enumerator &&
            entity_table[prior].type.unqualified() == own) {
            any = true;
            continue;
        }
        if (prior && entity_table[prior].kind == entity::Kind::enumerator &&
            entity_table[prior].enclosing != enumeration)
            return analysis->ill_formed(
                n,
                "a using-enum-declaration introduces the enumerator names as "
                "if by a using-declaration for each, which conflicts with an "
                "enumerator of another enumeration in the scope",
                "enum.udecl");
        if (prior)
            return analysis->not_supported_because(
                n, "enum.udecl",
                "a using enum whose enumerator name is already in the scope");
        entity_table.bind(scope, x.name, en, true,
                          analysis->declaration_access);
        any = true;
    }
    /* (a defined enumeration with no enumerators brings in none: V8's
       enum class Operand {}; using enum Operand; of a bytecode without
       operands) */
    if (!any && (seen || !defined()))
        return analysis->not_supported_because(
            n, "enum.udecl", "a using enum that brings in no enumerators");
    return analysis_result::well_formed;
}

} // namespace cplusplus::sema

namespace cplusplus
{

/*
 * [dcl.enum]/4: "If an enum-head-name contains a nested-name-specifier, it
 * shall not begin with a decltype-specifier and the enclosing
 * enum-specifier or opaque-enum-declaration shall refer to an enumeration
 * that was previously declared directly in the class or namespace to which
 * the nested-name-specifier refers, or in an element of the inline
 * namespace set ([namespace.def]) of that namespace (i.e., neither
 * inherited nor introduced by a using-declaration), and the enum-specifier
 * or opaque-enum-declaration shall appear in a namespace enclosing the
 * previous declaration."
 *
 * The decltype-specifier is the parser's to refuse (enum_head_name).  The
 * opaque-enum-declaration's case is [dcl.enum]/1's explicit
 * specialization, also refused by the parser.  The rule itself is
 * [class.pre]/3's for a class-head-name.
 *
 * An enum-specifier in the namespace it names (namespace A { enum A::E :
 * int {}; }) is accepted: that namespace encloses itself ([impl.clang]
 * warns, -Wextra-qualification).
 */
analysis_result semantic_analysis::enumeration_previously_declared(
    NestedNameSpecifier nested_name_specifier, uint32_t identifier,
    token_index at, entity_index &scope)
{
    /* "the class or namespace to which the nested-name-specifier refers" */
    VTRY_VALUE(refers_to, this->nested_name_specifier(nested_name_specifier));
    entity_index class_or_namespace = refers_to.entity;

    lookup_result found =
        lookup_qualified(class_or_namespace, identifier, lookup_filter::types);
    if (found.unknown)
        return not_supported_because(
            nested_name_specifier, "dcl.enum",
            "a qualified enum-head-name whose lookup is not concluded");
    entity_index enumeration = found.entity;
    bool refers_to_enumeration = as_enumeration(enumeration).has_value();

    /* "previously declared directly in the class or namespace ..., or in
       an element of the inline namespace set of that namespace": bound
       where it was declared (no using-declaration's binding), and declared
       in class_or_namespace (no base class's member) */
    bool introduced_by_using_declaration =
        refers_to_enumeration &&
        found.found_in != entity_table[enumeration].enclosing;
    bool declared_directly =
        refers_to_enumeration && !introduced_by_using_declaration &&
        declared_in_scope_of(enumeration, class_or_namespace);
    if (!declared_directly)
        return ill_formed_at_token(
            at,
            "a qualified enum-head-name shall refer to an enumeration "
            "previously declared directly in the class or namespace to "
            "which the nested-name-specifier refers",
            "dcl.enum");

    /* "and the enum-specifier ... shall appear in a namespace enclosing
       the previous declaration" */
    bool appears_in_namespace =
        !defining_class && !at_block_scope() && !function_state.active;
    /* (a member definition of a class template is instantiated in
       define_template_member's scope, which stands for the template's
       namespace) */
    entity_index namespace_appeared_in = current_scope;
    if (current_scope == template_member_scope)
        namespace_appeared_in = enclosing_namespace(current_scope);
    entity_index namespace_of_previous_declaration =
        enclosing_namespace(entity_table[enumeration].enclosing);
    if (!appears_in_namespace ||
        !namespace_encloses(namespace_appeared_in,
                            namespace_of_previous_declaration))
        return ill_formed_at_token(
            at,
            "an enum-specifier with a qualified enum-head-name shall appear "
            "in a namespace enclosing the previous declaration",
            "dcl.enum");

    scope = entity_table[enumeration].enclosing;
    return analysis_result::well_formed;
}

/*
 * The enumeration an enum-specifier or opaque-enum-declaration declares
 * ([dcl.enum]/1): its entity, made where the enum-head is first analysed and
 * handed on as an Enum.  [basic.scope.pdecl]: its name is bound in scope (or
 * hides the name hider, [basic.scope.hiding]/2), [basic.link]/4, /5: its
 * linkage is the scope's.
 */
sema::Enum semantic_analysis::make_enumeration(uint32_t name,
                                               entity_index scope,
                                               entity_index hider)
{
    entity_index e = entity_table.make(entity::Kind::enumeration, name, scope);
    entity &x = entity_table[e];
    x.access = declaration_access;
    if (is_namespace(scope)) {
        x.linkage_of_name = entity::Linkage::external;
        if (within_unnamed_namespace(scope))
            x.linkage_of_name = entity::Linkage::internal;
    } else if (defining_class) {
        x.linkage_of_name = entity_table[defining_class].linkage_of_name;
    }
    x.type = qualified_type::make(
        type_table.of_entity(type::Kind::enumeration, e), cv_none);
    entity_table.add_declaration(e, current_declaration);
    if (hider)
        entity_table.set(entity_table[hider], &entity_details::hidden_type, e);
    else if (name)
        entity_table.bind(scope, name, e);
    return as_enumeration(e).value();
}

/*
 * [basic.scope.hiding]/2: "If a class name or enumeration name and a
 * variable, data member, function, or enumerator are declared in the same
 * declarative region (in any order) with the same name, the class or
 * enumeration name is hidden wherever the variable, data member, function,
 * or enumerator name is visible": the name's enumeration, if it is one, and
 * the entity that hides it (LLVM's IHexRecord has the member Type and enum
 * Type).
 */
sema::PriorDeclaration
semantic_analysis::find_prior_declaration(entity_index scope, uint32_t name)
{
    sema::PriorDeclaration found;
    entity_index prior = entity_table.find(scope, name);
    entity::Kind kind = entity_table[prior].kind;
    if (prior && entity_table[prior].enclosing == scope &&
        (kind == entity::Kind::variable || kind == entity::Kind::function ||
         kind == entity::Kind::enumerator)) {
        found.hider = prior;
        prior = entity_table[prior].details().hidden_type;
    }
    found.enumeration = as_enumeration(prior);
    found.other = prior && !found.enumeration;
    if (found.other)
        found.other_entity = prior;
    return found;
}

/* [class.access]: a member named from outside its class is an error unless
   it is accessible */
analysis_result semantic_analysis::member_access_allowed(token_index t,
                                                         entity_index e)
{
    entity_index enclosing = entity_table[e].enclosing;
    if (enclosing && entity_table[enclosing].kind == entity::Kind::class_type &&
        !accessible(e))
        return ill_formed_at_token(t,
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::elaborated_enum_type(SyntaxRef n,
                                                        entity_index e,
                                                        type_index &type)
{
    /* [enum.udecl]/1: "The using-enum-declarator ... shall name a
       non-dependent previously declared enumeration type": a typedef-name
       of one is (elaborated by a using-enum-declaration, [enum.udecl]/1's
       "typedef-name that denotes an enumeration type") */
    if (e && entity_table[e].kind == entity::Kind::typedef_name) {
        const qualified_type named = entity_table[e].type;
        if (!named.cv() &&
            type_table[named.unqualified()].kind == type::Kind::enumeration) {
            type = named.unqualified();
            return analysis_result::well_formed;
        }
    }
    if (!as_enumeration(e)) {
        /* [dcl.type.elab]/3: "The class-key or enum keyword present in the
           elaborated-type-specifier shall agree in kind with the declaration
           to which the name in the elaborated-type-specifier refers"; a
           typedef-name (of no enumeration) is ill-formed too, /2 */
        entity::Kind kind = entity_table[e].kind;
        bool known = kind == entity::Kind::class_type ||
                     kind == entity::Kind::template_entity;
        if (kind == entity::Kind::typedef_name) {
            type::Kind named =
                type_table[entity_table[e].type.unqualified()].kind;
            known = named == type::Kind::fundamental ||
                    named == type::Kind::class_type ||
                    named == type::Kind::pointer ||
                    named == type::Kind::array ||
                    named == type::Kind::function ||
                    named == type::Kind::lvalue_reference ||
                    named == type::Kind::rvalue_reference ||
                    named == type::Kind::pointer_to_member;
        }
        if (e && known)
            return ill_formed(
                n,
                "the enum keyword of an elaborated-type-specifier "
                "shall agree in kind with the declaration its "
                "name refers to",
                "dcl.type.elab");
        return not_supported_because(
            n, "basic.lookup.elab",
            "an elaborated enum name that finds no enumeration");
    }
    type = entity_table[e].type.unqualified();
    return analysis_result::well_formed;
}

/*
 * [enum.udecl]/1: "The enum-name in a using-enum-declaration shall name a
 * non-dependent previously declared enumeration type", /2: the declaration
 * "introduces the enumerator names of the named enumeration as if by a
 * using-declaration for each enumerator".  A scoped enumeration's
 * enumerators are the entities enclosed by it, introduced into scope (a
 * class, or the current block or namespace); a name the scope has already
 * is not analysed.
 */
analysis_result
semantic_analysis::using_enum_declaration(UsingEnumDeclaration n,
                                          entity_index scope)
{
    if (n.size() != 3 || !n[1].is(syntax_kind::elaborated_enum_specifier))
        return not_supported_because(
            n, "enum.udecl",
            "a using enum without an elaborated-enum-specifier");
    type_index type;
    VTRY(r, elaborated_enum_specifier(ElaboratedEnumSpecifier(n[1]), type));
    const struct type &t = type_table[type];
    if (t.kind != type::Kind::enumeration || !t.entity)
        return not_supported_because(
            n, "enum.udecl",
            "a using enum of a type that is no named enumeration");
    auto enumeration = as_enumeration(t.entity).value();
    /* [temp.inst]/3: a scoped member enumeration of a specialization,
       defined where its enumerators are named */
    VTRY(defined, define_member_enumeration(enumeration.as_scope()));
    /* [enum.udecl]/1 (C++20 as amended): "the type shall have a reachable
       enum-specifier": an enumeration declared only opaquely is not
       (clang's "is incomplete") */
    if (!enumeration.defined() && !enumeration.properties().abandoned)
        return ill_formed(n,
                          "the enumeration a using-enum-declaration names "
                          "shall have a reachable enum-specifier",
                          "enum.udecl");
    return enumeration.introduce_enumerators(n, scope);
}

/*
 * [expr.prim.id.unqual]/2: an enumerator: "The expression is an lvalue if
 * the entity is a function, variable, structured binding, data member, or
 * template parameter object and a prvalue otherwise"; its value is a
 * constant ([dcl.enum]/2: "The identifiers in an enumerator-list are
 * declared as constants, and can appear wherever constants are
 * required.").
 */
analysis_result semantic_analysis::enumerator_value(token_index t,
                                                    entity_index e,
                                                    expression_meaning &m)
{
    const entity &x = entity_table[e];
    VTRY(allowed, member_access_allowed(t, e));
    m.category = value_category::prvalue;
    m.type = x.type;
    m.evaluation = constness::constant;
    if (x.usable == constness::unknown)
        /* after an enumerator whose initializer analysis refused: no value */
        m.evaluation = constness::unknown;
    m.value = x.value;
    m.node = expression_node(semantic_node::Kind::constant, m, t);
    return analysis_result::well_formed;
}

} // namespace cplusplus
