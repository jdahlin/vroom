/*
 * enumeration.cpp: sema::Enumeration, its declaration and its definition
 * ([dcl.enum]): what its enum-head, its enumerator-list and its closing brace
 * determine.
 */
#include "common/int128.h"
#include "common/keep-extremum.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::sema
{
namespace
{

/* the bits a value needs: as an unsigned number (0 for 0), or as a
   two's complement one, sign bit included */
unsigned active_bits(common::Int128 v)
{
    unsigned n = 0;
    for (auto u = static_cast<common::UInt128>(v); u; u >>= 1)
        n++;
    return n;
}

unsigned signed_bits(common::Int128 v)
{
    return active_bits(~v) + 1;
}

} // namespace

void EnumerationDeclaration::declare_head(bool scoped, bool is_fixed,
                                          FundamentalType fixed) const
{
    EnumProperties head;
    head.scoped = scoped;
    head.fixed_underlying = is_fixed;
    head.underlying = fixed;
    if (is_fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = writer->promotion_of(fixed);
    publish(head);
}

void EnumerationDeclaration::abandon() const
{
    EnumProperties unfinished = properties();
    unfinished.underlying = FundamentalType::None;
    unfinished.promoted = FundamentalType::None;
    unfinished.abandoned = true;
    publish(unfinished);
}

bool Enumeration::holds(common::Int128 n) const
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

EnumerationDefinition
Enumeration::begin_definition(SemanticAnalysis &analysis) const
{
    return {analysis, *this};
}

EnumerationDefinition::EnumerationDefinition(SemanticAnalysis &context,
                                             Enumeration begun)
    : analysis(context), enumeration(begun), declaration(context, begun.index())
{
    const EnumProperties &head = enumeration.properties();
    fixed = head.fixed_underlying;
    fixed_type = head.underlying;
    /* [dcl.enum]/5: "If the underlying type is fixed, the type of each
       enumerator prior to the closing brace is the underlying type"; of the
       first without an initializer, an unspecified signed integral type
       (clang's: int) */
    if (fixed)
        previous_type = fixed_type;
}

EnumerationDefinition::~EnumerationDefinition()
{
    if (recorded || declared.empty())
        return;
    EnumProperties known = enumeration.properties();
    record_enumerators(known);
    declaration.publish(known);
}

void EnumerationDefinition::record_enumerators(EnumProperties &known)
{
    known.first_enumerator = analysis.enumerator_lists.size();
    known.enumerator_count = declared.size();
    for (Enumerator enumerator : declared)
        analysis.enumerator_lists.append(enumerator);
    recorded = true;
}

/* [dcl.enum]/2: "If the first enumerator has no initializer, the value of the
   corresponding constant is zero.  An enumerator-definition without an
   initializer gives the enumerator the value obtained by increasing the value
   of the previous enumerator by one." */
Analysed<EnumeratorValue> EnumerationDefinition::next_value(TokenIndex at)
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    EnumeratorValue next;
    next.type = previous_type;
    next.unknown = value_unknown;
    if (value_unknown)
        return next;
    next.value = previous + 1;
    if (integer_holds(b, next.type, next.value))
        return next;
    if (fixed)
        return analysis.ill_formed_at_token(at,
                                            "an enumerator's value shall be "
                                            "representable in the fixed "
                                            "underlying type",
                                            "dcl.enum");
    /* "in which case the type is an unspecified integral type sufficient to
       contain the incremented value.  If no such type exists, the program is
       ill-formed." */
    static const auto wider = std::to_array<const FundamentalType>(
        {FundamentalType::Int, FundamentalType::UnsignedInt,
         FundamentalType::LongInt, FundamentalType::UnsignedLongInt,
         FundamentalType::LongLongInt, FundamentalType::UnsignedLongLongInt});
    next.type = FundamentalType::None;
    for (FundamentalType w : wider)
        if (integer_holds(b, w, next.value)) {
            next.type = w;
            break;
        }
    /* (none: clang's -Wenum-too-large, a warning: the value wraps in the
       widest unsigned type) */
    if (next.type == FundamentalType::None) {
        VTRY(r, analysis.extension_used(
                    DiagnosticId::SemaEnumeratorIncrementTooLarge, at));
        next.type = FundamentalType::UnsignedLongLongInt;
        next.value = integer_wrap(b, next.type,
                                  static_cast<common::UInt128>(next.value));
    }
    return next;
}

Analysed<EnumeratorValue> EnumerationDefinition::converted_value(
    TokenIndex initializer, common::Int128 given, FundamentalType given_type)
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    EnumeratorValue converted;
    converted.value = given;
    value_unknown = false;
    if (!fixed) {
        converted.type = given_type;
        return converted;
    }
    converted.type = previous_type;
    /* "the constant-expression in the enumerator-definition shall be a
       converted constant expression of the underlying type": [expr.const]/10,
       no narrowing.  bool to an integer type is an integral promotion
       ([conv.prom]/6); an integer to bool a boolean conversion that clang
       allows for 0 and 1 (P1401R5, a defect report against C++20): both when
       the value fits */
    if (!integer_holds(b, fixed_type, given))
        return analysis.ill_formed_at_token(
            initializer,
            "the constant-expression in the enumerator-definition shall be a "
            "converted constant expression of the underlying type",
            "dcl.enum");
    return converted;
}

EnumeratorValue EnumerationDefinition::unknown_value()
{
    value_unknown = true;
    gave_up = true;
    EnumeratorValue none;
    none.type = previous_type;
    none.unknown = true;
    return none;
}

/* [basic.scope.declarative]/4, [basic.scope.hiding]/2 */
AnalysisResult
EnumerationDefinition::check_name(SyntaxRef n, TokenIndex at, uint32_t name,
                                  Optional<Declared> &hidden) const
{
    Optional<Declared> conflict = enumeration.enumerator_home().bound(name);
    if (!conflict)
        return AnalysisResult::WellFormed;
    Declared found = conflict.value();
    if (found.unanalysed())
        return analysis.not_supported_because(
            n, "basic.scope.declarative",
            "an enumerator name held by an unanalysed declaration");
    /* "Given a set of declarations in a single declarative region, each of
       which specifies the same unqualified name, they shall all refer to the
       same entity" */
    if (found.hides_type_name())
        return analysis.ill_formed_at_token(at,
                                            "the enumerator's name is "
                                            "declared in the scope "
                                            "already",
                                            "basic.scope.declarative");
    /* a class or enumeration name and an enumerator "declared in the same
       declarative region (in any order) with the same name": the class or
       enumeration name is hidden wherever the enumerator's is visible */
    if (!found.names_class_or_enumeration())
        return analysis.not_supported_because(
            n, "basic.scope.declarative",
            "an enumerator name that conflicts with a declaration");
    hidden = found;
    return AnalysisResult::WellFormed;
}

Enumerator
EnumerationDefinition::make_enumerator(uint32_t name,
                                       const EnumeratorValue &value,
                                       Optional<Declared> hidden) const
{
    auto &entities = analysis.entity_table;
    Enumerator made = analysis.enumerator_of(entities.make(
        Entity::Kind::Enumerator, name, enumeration.enumerator_home()));
    Entity &y = entities[made];
    y.type = QualifiedType::make(analysis.type_table.fundamental(value.type),
                                 cv_none);
    y.value = integer_wrap(analysis.tokens.files.behavior, value.type,
                           static_cast<common::UInt128>(value.value));
    y.usable = Constness::Constant;
    if (value.unknown)
        y.usable = Constness::Unknown;
    y.defined = true;
    y.access = enumeration.access();
    if (hidden)
        entities.set(y, &EntityDetails::hidden_type, hidden->index());
    entities.add_declaration(made, analysis.current_declaration);
    /* [basic.scope.pdecl]/5: "The point of declaration for an enumerator is
       immediately after its enumerator-definition."  [dcl.enum]/11: an
       unscoped enumerator is declared in the scope that contains the
       enum-specifier, a scoped one in the scope of the enumeration;
       [expr.prim.id.qual]/4: an unscoped enumerator is also named by a
       qualified-id of its enumeration */
    if (!enumeration.scoped())
        entities.bind(enumeration.enumerator_home(), name, made);
    entities.bind(enumeration.index(), name, made);
    return made;
}

AnalysisResult EnumerationDefinition::declare(SyntaxRef n, TokenIndex at,
                                              const EnumeratorValue &value)
{
    /* the bits the values need ([dcl.enum]/7, /8) */
    if (!value.unknown && value.value < 0)
        common::keep_max(negative_bits, signed_bits(value.value));
    else if (!value.unknown && active_bits(value.value) > positive_bits)
        positive_bits = active_bits(value.value);
    previous = value.value;
    previous_type = value.type;
    uint32_t name = analysis.tokens.identifier(at);
    Optional<Declared> hidden = {};
    VTRY(allowed, check_name(n, at, name, hidden));
    declared.append(make_enumerator(name, value, hidden));
    return AnalysisResult::WellFormed;
}

void EnumerationDefinition::type_enumerators() const
{
    for (Enumerator enumerator : declared)
        analysis.entity_table[enumerator].type = enumeration.type();
}

void EnumerationDefinition::wrap_value(Enumerator enumerator,
                                       FundamentalType into) const
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    Entity &constant = analysis.entity_table[enumerator];
    common::Int128 value = integer_value(
        b, analysis.fundamental_of(constant.type), constant.value);
    constant.value = integer_wrap(b, into, static_cast<common::UInt128>(value));
}

/* [dcl.enum]/7: "If the underlying type is not fixed, the type of each
   enumerator prior to the closing brace is determined as follows ..."; the
   underlying type is clang's */
bool EnumerationDefinition::choose_underlying(EnumProperties &known,
                                              bool packed) const
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    static constexpr auto signed_types = std::to_array<FundamentalType>(
        {FundamentalType::SignedChar, FundamentalType::ShortInt,
         FundamentalType::Int, FundamentalType::LongInt,
         FundamentalType::LongLongInt});
    static constexpr auto unsigned_types = std::to_array<FundamentalType>(
        {FundamentalType::UnsignedChar, FundamentalType::UnsignedShortInt,
         FundamentalType::UnsignedInt, FundamentalType::UnsignedLongInt,
         FundamentalType::UnsignedLongLongInt});
    /* the first type of the right signedness that holds the bits: from int
       ([dcl.enum]/7, clang's choice), from char when packed */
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
        first = 5;
    }
    for (size_t k = first; k < 5 && known.underlying == FundamentalType::None;
         k++) {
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
    bool fits = true;
    /* [dcl.enum]/7: none holds them (the caller's diagnostic): the widest of
       the signedness, the values wrapped in it */
    if (known.underlying == FundamentalType::None) {
        fits = false;
        known.underlying = FundamentalType::UnsignedLongLongInt;
        if (negative_bits)
            known.underlying = FundamentalType::LongLongInt;
        known.promoted = known.underlying;
    }
    known.positive_bits = static_cast<uint8_t>(positive_bits);
    known.negative_bits = static_cast<uint8_t>(negative_bits);
    return fits;
}

AnalysisResult EnumerationDefinition::finish(bool packed, TokenIndex name_at)
{
    /* [dcl.enum]/5: after the closing brace each enumerator has the type of
       its enumeration; one without a fixed underlying type is not complete
       (its range is unknown) */
    if (gave_up) {
        type_enumerators();
        return AnalysisResult::Unsupported;
    }
    EnumProperties known = enumeration.properties();
    bool fits = true;
    if (!fixed) {
        /* [dcl.enum]/7: "If the enumerator-list is empty, the underlying type
           is as if the enumeration had a single enumerator with value 0" */
        if (declared.empty())
            positive_bits = 1;
        fits = choose_underlying(known, packed);
    }
    record_enumerators(known);
    declaration.publish(known);
    declaration.define();
    for (Enumerator enumerator : declared)
        wrap_value(enumerator, known.underlying);
    type_enumerators();
    /* [dcl.enum]/7: "If no integral type can represent all the enumerator
       values, the enumeration is ill-formed." */
    if (!fits) {
        VTRY(r,
             analysis.extension_used(DiagnosticId::SemaEnumTooLarge, name_at));
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult Enumeration::introduce_enumerators(SemanticAnalysis &analysis,
                                                  SyntaxRef n,
                                                  Scope scope) const
{
    TypeIndex own = type().unqualified();
    bool any = false, seen = false;
    for (Enumerator enumerator : enumerators()) {
        Optional<Declared> prior = scope.bound(enumerator.name());
        /* [enum.udecl]/2: "as if by a using-declaration for each
           enumerator": [namespace.udecl]/12 an enumerator of another
           enumeration conflicts */
        seen = true;
        /* [namespace.udecl]/9: outside a class a using-declaration may
           name what the scope already declares (the enumeration's own scope
           or an earlier using enum of it, CWG2877) */
        if (prior && prior.value() == enumerator) {
            if (!scope.class_scope())
                any = true;
            continue;
        }
        Optional<Enumerator> clash;
        if (prior)
            clash = analysis.as_enumerator(prior.value());
        /* (the same enumeration's enumerator, held by another entity of
           it: an explicit specialization's member enumeration, named
           through a base's typedef in V8's regexp BytecodeOperands) */
        if (clash && clash->type().unqualified() == own) {
            any = true;
            continue;
        }
        if (clash && clash->enclosing() != this->scope())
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
        analysis.entity_table.bind(scope, enumerator.name(), enumerator, true,
                                   analysis.declaration_access);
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
    TokenIndex at, sema::Scope &scope)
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
    Optional<sema::Enumeration> enumeration;
    if (found.entity)
        enumeration = found.entity->as_enumeration();
    bool refers_to_enumeration = enumeration.has_value();

    /* "previously declared directly in the class or namespace ..., or in
       an element of the inline namespace set of that namespace": bound
       where it was declared (no using-declaration's binding), and declared
       in class_or_namespace (no base class's member) */
    bool introduced_by_using_declaration =
        refers_to_enumeration && found.found_in != enumeration->enclosing();
    bool declared_directly =
        refers_to_enumeration && !introduced_by_using_declaration &&
        declared_in_scope_of(enumeration.value(), class_or_namespace);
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
        enumeration->enclosing().innermost_namespace();
    if (!appears_in_namespace ||
        !namespace_appeared_in.encloses(namespace_of_previous_declaration))
        return ill_formed_at_token(
            at,
            "an enum-specifier with a qualified enum-head-name shall appear "
            "in a namespace enclosing the previous declaration",
            "dcl.enum");

    scope = enumeration->enclosing();
    return AnalysisResult::WellFormed;
}

/* [class.access]: a member named from outside its class (through an object of
   class through, or in that class, 0: neither) is an error unless it is
   accessible */
AnalysisResult
SemanticAnalysis::member_access_allowed(TokenIndex t, sema::Declared e,
                                        Optional<sema::Class> through)
{
    if (e.enclosing().class_scope() &&
        (!accessible(e, through) || !accessible_through(e, through))) {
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
    /* [enum.udecl]/1: "The elaborated-enum-specifier shall not name a
       dependent type and the type shall have a reachable enum-specifier": a
       typedef-name of an enumeration type is one the using-enum-declaration
       takes (CWG2621, [impl.clang]; n4861's [dcl.type.elab]/2 refuses it) */
    if (e.names_enumeration_through_typedef()) {
        type = e.type().unqualified();
        return AnalysisResult::WellFormed;
    }
    if (!e.as_enumeration()) {
        /* [dcl.type.elab]/3: "The class-key or enum keyword present in the
           elaborated-type-specifier shall agree in kind with the declaration
           to which the name in the elaborated-type-specifier refers"; a
           typedef-name (of no enumeration) is ill-formed too, /2 */
        if (e.names_other_kind_of_type())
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
    type = e.type().unqualified();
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
    VTRY(defined, define_member_enumeration(enumeration));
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
    VTRY(allowed, member_access_allowed(t, e, through));
    m.category = ValueCategory::Prvalue;
    m.type = e.type();
    m.evaluation = Constness::Constant;
    if (e.usable() == Constness::Unknown)
        /* after an enumerator whose initializer analysis refused: no value */
        m.evaluation = Constness::Unknown;
    m.value = e.value();
    m.node = expression_node(SemanticNode::Kind::Constant, m, t);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
