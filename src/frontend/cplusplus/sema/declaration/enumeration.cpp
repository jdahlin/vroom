/*
 * enumeration.cpp: sema::Enum, one enumeration ([dcl.enum]): what its
 * enum-head and its closing brace determine.
 */
#include "common/int128.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::sema
{

void Enum::publish(SemanticAnalysis &analysis,
                   const EnumProperties &replacement) const
{
    uint32_t next = analysis.enum_records.size() + 1;
    analysis.enum_records.append(replacement);
    analysis.entity_table.set(analysis.entity_table[id],
                              &EntityDetails::properties, next);
}

void Enum::declare(SemanticAnalysis &analysis, bool scoped, bool is_fixed,
                   FundamentalType fixed) const
{
    EnumProperties head;
    head.scoped = scoped;
    head.fixed_underlying = is_fixed;
    head.underlying = fixed;
    if (is_fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = analysis.promotion_of(fixed);
    publish(analysis, head);
}

void Enum::abandon(SemanticAnalysis &analysis) const
{
    EnumProperties unfinished = properties();
    unfinished.underlying = FundamentalType::None;
    unfinished.promoted = FundamentalType::None;
    unfinished.abandoned = true;
    publish(analysis, unfinished);
}

void Enum::type_enumerators(
    SemanticAnalysis &analysis,
    const OwnedArray<sema::Enumerator> &enumerators) const
{
    for (sema::Enumerator enumerator : enumerators)
        analysis.entity_table[enumerator].type = type();
}

/* [dcl.enum]/7: "If the underlying type is not fixed, the type of each
   enumerator prior to the closing brace is determined as follows ..."; the
   underlying type is clang's (enum_specifier) */
bool Enum::define(SemanticAnalysis &analysis, unsigned positive_bits,
                  unsigned negative_bits, bool packed,
                  const OwnedArray<sema::Enumerator> &enumerators) const
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    EnumProperties known = properties();
    bool fits = true;
    if (!known.fixed_underlying) {
        static constexpr auto signed_types = std::to_array<FundamentalType>(
            {FundamentalType::SignedChar, FundamentalType::ShortInt,
             FundamentalType::Int, FundamentalType::LongInt,
             FundamentalType::LongLongInt});
        static constexpr auto unsigned_types = std::to_array<FundamentalType>(
            {FundamentalType::UnsignedChar, FundamentalType::UnsignedShortInt,
             FundamentalType::UnsignedInt, FundamentalType::UnsignedLongInt,
             FundamentalType::UnsignedLongLongInt});
        /* the first type of the right signedness that holds the bits: from
           int ([dcl.enum]/7, clang's choice), from char when packed */
        size_t first = 2;
        if (packed)
            first = 0;
        unsigned int_width = fundamental_type_width(b, FundamentalType::Int);
        /* [impl.clang] the Microsoft ABI's targets: an enumeration whose
           enumerators fit an int is an int, not an unsigned (clang's
           ActOnEnumBody under isWindowsMSVCEnvironment) */
        if (b.microsoft_abi && !packed && !negative_bits &&
            positive_bits < int_width) {
            known.underlying = FundamentalType::Int;
            known.promoted = FundamentalType::Int;
            known.positive_bits = static_cast<uint8_t>(positive_bits);
            known.negative_bits = 0;
            first = 5;
        }
        for (size_t k = first;
             k < 5 && known.underlying == FundamentalType::None; k++) {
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
            if (known.underlying != FundamentalType::None && width < int_width)
                known.promoted = FundamentalType::Int;
        }
        /* [dcl.enum]/7: none holds them (the caller's diagnostic): the
           widest of the signedness, the values wrapped in it */
        if (known.underlying == FundamentalType::None) {
            fits = false;
            known.underlying = FundamentalType::UnsignedLongLongInt;
            if (negative_bits)
                known.underlying = FundamentalType::LongLongInt;
            known.promoted = known.underlying;
        }
        known.positive_bits = static_cast<uint8_t>(positive_bits);
        known.negative_bits = static_cast<uint8_t>(negative_bits);
    }
    publish(analysis, known);
    analysis.entity_table[id].defined = true;
    for (sema::Enumerator enumerator : enumerators) {
        struct Entity &constant = analysis.entity_table[enumerator];
        common::Int128 value = integer_value(
            b, analysis.fundamental_of(constant.type), constant.value);
        constant.value = integer_wrap(b, known.underlying,
                                      static_cast<common::UInt128>(value));
    }
    type_enumerators(analysis, enumerators);
    return fits;
}

bool Enum::holds(common::Int128 n) const
{
    const EnumProperties &known = properties();
    if (known.fixed_underlying || !defined())
        return true;
    unsigned neg = known.negative_bits;
    unsigned width = known.positive_bits;
    common::Int128 low = 0;
    if (neg) {
        if (width + 1 > neg)
            width = width + 1;
        else
            width = neg;
        low = -(static_cast<common::Int128>(1) << (width - 1));
        width = width - 1;
    }
    common::Int128 high = (static_cast<common::Int128>(1) << width) - 1;
    return n >= low && n <= high;
}

AnalysisResult Enum::add_enumerator(SemanticAnalysis &analysis, SyntaxRef n,
                                    TokenIndex at, FundamentalType value_type,
                                    common::Int128 value, bool value_unknown,
                                    sema::Enumerator &added) const
{
    auto &entities = analysis.entity_table;
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    sema::Scope scope = analysis.scope_at(entities[id].enclosing);
    uint32_t name = analysis.tokens.identifier(at);
    Optional<sema::Declared> conflict = scope.bound(name);
    sema::Scope enumerator_scope = scope;
    if (scoped()) {
        enumerator_scope = analysis.scope_at(id);
        conflict = enumerator_scope.bound(name);
    }
    Optional<sema::Declared> hidden_by_enumerator = {};
    if (conflict) {
        Entity::Kind kind = entities[conflict.value()].kind;
        if (kind == Entity::Kind::None)
            return analysis.not_supported_because(
                n, "basic.scope.declarative",
                "an enumerator name held by an unanalysed declaration");
        /* [basic.scope.declarative]/4: "Given a set of declarations in a
           single declarative region, each of which specifies the same
           unqualified name, they shall all refer to the same entity" */
        if (kind == Entity::Kind::Enumerator ||
            kind == Entity::Kind::Variable || kind == Entity::Kind::Function)
            return analysis.ill_formed_at_token(at,
                                                "the enumerator's name is "
                                                "declared in the scope "
                                                "already",
                                                "basic.scope.declarative");
        /* [basic.scope.hiding]/2: a class or enumeration name and an
           enumerator "declared in the same declarative region (in any
           order) with the same name": the class or enumeration name is
           hidden wherever the enumerator's is visible */
        if (kind != Entity::Kind::ClassType &&
            kind != Entity::Kind::Enumeration)
            return analysis.not_supported_because(
                n, "basic.scope.declarative",
                "an enumerator name that conflicts with a declaration");
        hidden_by_enumerator = conflict;
    }
    sema::Enumerator made = analysis.enumerator_of(
        entities.make(Entity::Kind::Enumerator, name, enumerator_scope));
    struct Entity &y = entities[made];
    /* "If the underlying type is fixed, the type of each enumerator prior to
       the closing brace is the underlying type" */
    y.type = QualifiedType::make(analysis.type_table.fundamental(value_type),
                                 cv_none);
    y.value = integer_wrap(b, value_type, static_cast<common::UInt128>(value));
    y.usable = Constness::Constant;
    if (value_unknown)
        y.usable = Constness::Unknown;
    y.defined = true;
    y.access = access();
    if (hidden_by_enumerator)
        entities.set(y, &EntityDetails::hidden_type,
                     SemanticAnalysis::index_of(hidden_by_enumerator));
    entities.add_declaration(made, analysis.current_declaration);
    /* [basic.scope.pdecl]/5: "The point of declaration for an enumerator is
       immediately after its enumerator-definition."  [expr.prim.id.qual]/4:
       an unscoped enumerator is also named by a qualified-id of its
       enumeration */
    if (!scoped())
        entities.bind(scope, name, made);
    entities.bind(id, name, made);
    added = made;
    return AnalysisResult::WellFormed;
}

void Enum::redeclare(SemanticAnalysis &analysis) const
{
    analysis.entity_table.add_declaration(id, analysis.current_declaration);
}

AnalysisResult Enum::introduce_enumerators(SemanticAnalysis &analysis,
                                           SyntaxRef n, sema::Scope scope) const
{
    auto &entity_table = analysis.entity_table;
    TypeIndex own = type().unqualified();
    bool any = false, seen = false;
    /* (the enumerators are made after their enumeration's entity, an
       opaque declaration's too) */
    for (size_t number = id.index() + 1; number < entity_table.size();
         number++) {
        sema::Declared en = analysis.declared_numbered(number).value();
        const Entity &x = entity_table[en];
        /* (an unscoped enumeration's enumerators are declared in the
           scope that encloses it, [basic.scope.enum]/1: they have its type) */
        if (x.kind != Entity::Kind::Enumerator ||
            (x.enclosing != id && x.type.unqualified() != own))
            continue;
        Optional<sema::Declared> prior = scope.bound(x.name);
        /* [enum.udecl]/1: "as if by a using-declaration for each
           enumerator": [namespace.udecl]/14 an enumerator of another
           enumeration conflicts */
        seen = true;
        /* [namespace.udecl]/10: outside a class a using-declaration may
           name what the scope already declares (the enumeration's own scope
           or an earlier using enum of it, CWG2877) */
        if (prior && prior.value() == en) {
            if (entity_table[scope].kind != Entity::Kind::ClassType)
                any = true;
            continue;
        }
        /* (the same enumeration's enumerator, held by another entity of
           it: an explicit specialization's member enumeration, named
           through a base's typedef in V8's regexp BytecodeOperands) */
        if (prior &&
            entity_table[prior.value()].kind == Entity::Kind::Enumerator &&
            entity_table[prior.value()].type.unqualified() == own) {
            any = true;
            continue;
        }
        if (prior &&
            entity_table[prior.value()].kind == Entity::Kind::Enumerator &&
            entity_table[prior.value()].enclosing != id)
            return analysis.ill_formed(
                n,
                "a using-enum-declaration introduces the enumerator names as "
                "if by a using-declaration for each, which conflicts with an "
                "enumerator of another enumeration in the scope",
                "enum.udecl");
        if (prior)
            return analysis.not_supported_because(
                n, "enum.udecl",
                "a using enum whose enumerator name is already in the scope");
        entity_table.bind(scope, x.name, en, true, analysis.declaration_access);
        any = true;
    }
    /* (a defined enumeration with no enumerators brings in none: V8's
       enum class Operand {}; using enum Operand; of a bytecode without
       operands) */
    if (!any && (seen || !defined()))
        return analysis.not_supported_because(
            n, "enum.udecl", "a using enum that brings in no enumerators");
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::enumeration_previously_declared(
    NestedNameSpecifier nested_name_specifier, uint32_t identifier,
    TokenIndex at, Optional<sema::Declared> &scope)
{
    /* "the class or namespace to which the nested-name-specifier refers" */
    VTRY_VALUE(refers_to, this->nested_name_specifier(nested_name_specifier));
    sema::Scope class_or_namespace = refers_to.entity;

    LookupResult found =
        lookup_qualified(class_or_namespace, identifier, LookupFilter::Types);
    if (found.unknown)
        return not_supported_because(
            nested_name_specifier, "dcl.enum",
            "a qualified enum-head-name whose lookup is not concluded");
    sema::Scope enumeration = scope_at(index_of(found.entity));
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
        declared_in_scope_of(declared_of(enumeration), class_or_namespace);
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
    sema::Scope namespace_appeared_in = current_scope;
    if (current_scope == template_member_scope)
        namespace_appeared_in = current_scope.innermost_namespace();
    sema::Scope namespace_of_previous_declaration =
        declaring_scope(enumeration).innermost_namespace();
    if (!appears_in_namespace ||
        !namespace_appeared_in.encloses(namespace_of_previous_declaration))
        return ill_formed_at_token(
            at,
            "an enum-specifier with a qualified enum-head-name shall appear "
            "in a namespace enclosing the previous declaration",
            "dcl.enum");

    scope = declared_or_none(entity_table[enumeration].enclosing);
    return AnalysisResult::WellFormed;
}

/*
 * The enumeration an enum-specifier or opaque-enum-declaration declares
 * ([dcl.enum]/1): its entity, made where the enum-head is first analysed and
 * handed on as an Enum.  [basic.scope.pdecl]: its name is bound in scope (or
 * hides the name hider, [basic.scope.hiding]/2), [basic.link]/4, /5: its
 * linkage is the scope's.
 */
sema::Enum
SemanticAnalysis::make_enumeration(uint32_t name, sema::Scope scope,
                                   Optional<sema::Declared> hider_declared)
{
    Optional<sema::Declared> hider = hider_declared;
    sema::EnumerationDeclaration e = new_enumeration(name, scope);
    Entity &x = entity_table[e];
    x.access = declaration_access;
    if (is_namespace(declared_or_none(scope))) {
        x.linkage_of_name = Entity::Linkage::External;
        if (scope.within_unnamed_namespace())
            x.linkage_of_name = Entity::Linkage::Internal;
    } else if (defining_class) {
        x.linkage_of_name =
            entity_table[scope_of(defining_class)].linkage_of_name;
    }
    x.type = QualifiedType::make(
        type_table.of_entity(Type::Kind::Enumeration, e), cv_none);
    entity_table.add_declaration(e, current_declaration);
    if (hider)
        entity_table.set(entity_table[hider], &EntityDetails::hidden_type, e);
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
SemanticAnalysis::find_prior_declaration(sema::Scope scope, uint32_t name)
{
    sema::PriorDeclaration found;
    Optional<sema::Declared> prior = scope.bound(name);
    Entity::Kind kind = Entity::Kind::None;
    if (prior)
        kind = entity_table[prior.value()].kind;
    if (prior && entity_table[prior.value()].enclosing == scope &&
        (kind == Entity::Kind::Variable || kind == Entity::Kind::Function ||
         kind == Entity::Kind::Enumerator)) {
        found.hider = prior;
        prior =
            declared_or_none(entity_table[prior.value()].details().hidden_type);
    }
    if (prior)
        found.enumeration = as_enumeration(prior.value());
    found.other = prior && !found.enumeration;
    if (found.other)
        found.other_entity = prior;
    return found;
}

/* [class.access]: a member named from outside its class (through an object of
   class through, or in that class, 0: neither) is an error unless it is
   accessible */
AnalysisResult
SemanticAnalysis::member_access_allowed(TokenIndex t, sema::Declared e,
                                        Optional<sema::Class> through)
{
    sema::Scope enclosing = scope_at(entity_table[e].enclosing);
    if (!enclosing.is_global() &&
        entity_table[enclosing].kind == Entity::Kind::ClassType &&
        (!accessible(e, class_or_none(index_of(through))) ||
         !accessible_through(e, class_or_none(index_of(through))))) {
        VTRY(denied, access_error(t,
                                  "a private or protected member's name can "
                                  "be used only by members and friends of "
                                  "the class in which it is declared",
                                  "class.access"));
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::elaborated_enum_type(
    SyntaxRef n, Optional<sema::Declared> e_declared, TypeIndex &type)
{
    if (!e_declared)
        return not_supported_because(
            n, "basic.lookup.elab",
            "an elaborated enum name that finds no enumeration");
    sema::Declared e = e_declared.value();
    /* [enum.udecl]/1: "The using-enum-declarator ... shall name a
       non-dependent previously declared enumeration type": a typedef-name
       of one is (elaborated by a using-enum-declaration, [enum.udecl]/1's
       "typedef-name that denotes an enumeration type") */
    if (entity_table[e].kind == Entity::Kind::TypedefName) {
        const QualifiedType named = entity_table[e].type;
        if (!named.cv() &&
            type_table[named.unqualified()].kind == Type::Kind::Enumeration) {
            type = named.unqualified();
            return AnalysisResult::WellFormed;
        }
    }
    if (!as_enumeration(e)) {
        /* [dcl.type.elab]/3: "The class-key or enum keyword present in the
           elaborated-type-specifier shall agree in kind with the declaration
           to which the name in the elaborated-type-specifier refers"; a
           typedef-name (of no enumeration) is ill-formed too, /2 */
        Entity::Kind kind = entity_table[e].kind;
        bool known = kind == Entity::Kind::ClassType ||
                     kind == Entity::Kind::TemplateEntity;
        if (kind == Entity::Kind::TypedefName) {
            Type::Kind named =
                type_table[entity_table[e].type.unqualified()].kind;
            known = named == Type::Kind::Fundamental ||
                    named == Type::Kind::ClassType ||
                    named == Type::Kind::Pointer ||
                    named == Type::Kind::Array ||
                    named == Type::Kind::Function ||
                    named == Type::Kind::LvalueReference ||
                    named == Type::Kind::RvalueReference ||
                    named == Type::Kind::PointerToMember;
        }
        if (known)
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
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::using_enum_declaration(UsingEnumDeclaration n,
                                                        sema::Scope scope)
{
    if (n.size() != 3 ||
        !first_element(n.elements(1)).is(SyntaxKind::ElaboratedEnumSpecifier))
        return not_supported_because(
            n, "enum.udecl",
            "a using enum without an elaborated-enum-specifier");
    TypeIndex type;
    VTRY(r, elaborated_enum_specifier(
                ElaboratedEnumSpecifier(first_element(n.elements(1))), type));
    const struct Type &t = type_table[type];
    if (t.kind != Type::Kind::Enumeration || !t.entity)
        return not_supported_because(
            n, "enum.udecl",
            "a using enum of a type that is no named enumeration");
    auto enumeration = as_enumeration(t.entity).value();
    /* [temp.inst]/3: a scoped member enumeration of a specialization,
       defined where its enumerators are named */
    VTRY(defined, define_member_enumeration(declared_of(enumeration.index())));
    /* [enum.udecl]/1 (C++20 as amended): "the type shall have a reachable
       enum-specifier": an enumeration declared only opaquely is not
       (clang's "is incomplete") */
    if (!enumeration.defined() && !enumeration.properties().abandoned)
        return ill_formed(n,
                          "the enumeration a using-enum-declaration names "
                          "shall have a reachable enum-specifier",
                          "enum.udecl");
    return enumeration.introduce_enumerators(*this, n, scope);
}

/*
 * [expr.prim.id.unqual]/2: an enumerator: "The expression is an lvalue if
 * the entity is a function, variable, structured binding, data member, or
 * template parameter object and a prvalue otherwise"; its value is a
 * constant ([dcl.enum]/2: "The identifiers in an enumerator-list are
 * declared as constants, and can appear wherever constants are
 * required.").
 */
AnalysisResult SemanticAnalysis::enumerator_value(TokenIndex t,
                                                  sema::Enumerator e,
                                                  ExpressionMeaning &m,
                                                  Optional<sema::Class> through)
{
    const Entity &x = entity_table[e];
    VTRY(allowed, member_access_allowed(t, declared_of(e), through));
    m.category = ValueCategory::Prvalue;
    m.type = x.type;
    m.evaluation = Constness::Constant;
    if (x.usable == Constness::Unknown)
        /* after an enumerator whose initializer analysis refused: no value */
        m.evaluation = Constness::Unknown;
    m.value = x.value;
    m.node = expression_node(SemanticNode::Kind::Constant, m, t);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
