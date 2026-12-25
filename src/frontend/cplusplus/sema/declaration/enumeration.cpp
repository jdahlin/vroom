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

void EnumerationDeclaration::declare_head(EnumKind kind,
                                          Optional<FundamentalType> fixed) const
{
    EnumProperties head;
    head.kind = kind;
    head.fixed_underlying = fixed.has_value();
    head.underlying = fixed.value_or(FundamentalType::None);
    if (fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = writer->promotion_of(*fixed);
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
    : analysis(context), enumeration(begun),
      declaration(context.declaring(begun))
{
    const EnumProperties &head = enumeration.properties();
    if (head.fixed_underlying)
        fixed_type = head.underlying;
    /* [dcl.enum]/5: "If the underlying type is fixed, the type of each
       enumerator prior to the closing brace is the underlying type"; of the
       first without an initializer, an unspecified signed integral type
       (clang's: int) */
    if (fixed_type)
        previous.type = *fixed_type;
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
    next.type = previous.type;
    next.unknown = previous.unknown;
    if (previous.unknown)
        return next;
    next.value = previous.value + 1;
    if (integer_holds(b, next.type, next.value))
        return next;
    if (fixed_type)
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
        if (const AnalysisResult r = analysis.extension_used(
                DiagnosticId::SemaEnumeratorIncrementTooLarge, at);
            r != AnalysisResult::WellFormed)
            return r;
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
    if (!fixed_type) {
        converted.type = given_type;
        return converted;
    }
    converted.type = previous.type;
    /* "the constant-expression in the enumerator-definition shall be a
       converted constant expression of the underlying type": [expr.const]/10,
       no narrowing.  bool to an integer type is an integral promotion
       ([conv.prom]/6); an integer to bool a boolean conversion that clang
       allows for 0 and 1 (P1401R5, a defect report against C++20): both when
       the value fits */
    if (!integer_holds(b, *fixed_type, given))
        return analysis.ill_formed_at_token(
            initializer,
            "the constant-expression in the enumerator-definition shall be a "
            "converted constant expression of the underlying type",
            "dcl.enum");
    return converted;
}

EnumeratorValue EnumerationDefinition::unknown_value()
{
    gave_up = true;
    EnumeratorValue none;
    none.type = previous.type;
    none.unknown = true;
    return none;
}

/*
 * [basic.scope.declarative]/4, [basic.scope.hiding]/2: the enumerator's name
 * beside what the scope of [dcl.enum]/11 declares of it already: "they shall
 * all refer to the same entity" is a conflict, a class or enumeration name is
 * hidden by the enumerator (hidden is that name).
 */
AnalysisResult
EnumerationDefinition::check_name(SyntaxRef n, TokenIndex at, uint32_t name,
                                  Optional<Declared> &hidden) const
{
    Optional<Declared> prior = enumeration.enumerator_home().bound(name);
    if (!prior)
        return AnalysisResult::WellFormed;
    switch (prior->overlap_with_enumerator()) {
    case NameOverlap::Conflict:
        return analysis.ill_formed_at_token(at,
                                            "the enumerator's name is "
                                            "declared in the scope "
                                            "already",
                                            "basic.scope.declarative");
    case NameOverlap::Hidden:
        hidden = prior;
        return AnalysisResult::WellFormed;
    case NameOverlap::NotJudged:
        break;
    }
    return analysis.not_supported_because(
        n, "basic.scope.declarative",
        "an enumerator name beside a declaration of another kind");
}

Enumerator
EnumerationDefinition::make_enumerator(uint32_t name,
                                       const EnumeratorValue &value,
                                       Optional<Declared> hidden) const
{
    EnumeratorDeclaration made =
        analysis.new_enumerator(name, enumeration.enumerator_home());
    made.declare_type(QualifiedType::make(
        analysis.type_table.fundamental(value.type), cv_none));
    Constness usable = Constness::Constant;
    if (value.unknown)
        usable = Constness::Unknown;
    made.declare_value(integer_wrap(analysis.tokens.files.behavior, value.type,
                                    static_cast<common::UInt128>(value.value)),
                       usable);
    made.define();
    made.declare_access(enumeration.access());
    if (hidden)
        made.declare_hidden_type(hidden.value());
    made.add_declaration(analysis.current_declaration);
    /* [basic.scope.pdecl]/5: "The point of declaration for an enumerator is
       immediately after its enumerator-definition."  [dcl.enum]/11: an
       unscoped enumerator is declared in the scope that contains the
       enum-specifier, a scoped one in the scope of the enumeration;
       [expr.prim.id.qual]/4: an unscoped enumerator is also named by a
       qualified-id of its enumeration */
    if (!enumeration.scoped())
        made.bind_in(enumeration.enumerator_home());
    made.bind_in(enumeration.scope());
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
    previous = value;
    uint32_t name = analysis.tokens.identifier(at);
    Optional<Declared> hidden = {};
    if (const AnalysisResult allowed = check_name(n, at, name, hidden);
        allowed != AnalysisResult::WellFormed)
        return allowed;
    declared.append(make_enumerator(name, value, hidden));
    return AnalysisResult::WellFormed;
}

void EnumerationDefinition::type_enumerators() const
{
    for (Enumerator enumerator : declared)
        analysis.declaring(enumerator).declare_type(enumeration.type());
}

void EnumerationDefinition::wrap_value(Enumerator enumerator,
                                       FundamentalType into) const
{
    const ImplementationDefinedBehavior &b = analysis.tokens.files.behavior;
    common::Int128 value = integer_value(
        b, analysis.fundamental_of(enumerator.type()), enumerator.value());
    analysis.declaring(enumerator)
        .wrap_value(integer_wrap(b, into, static_cast<common::UInt128>(value)));
}

/* [dcl.enum]/7: "If the underlying type is not fixed, the type of each
   enumerator prior to the closing brace is determined as follows ..."; the
   underlying type is clang's */
bool EnumerationDefinition::choose_underlying(EnumProperties &known,
                                              EnumPacking packing) const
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
    if (packing == EnumPacking::Packed)
        first = 0;
    unsigned int_width = fundamental_type_width(b, FundamentalType::Int);
    /* [impl.clang] the Microsoft ABI's targets: an enumeration whose
       enumerators fit an int is an int, not an unsigned (clang's
       ActOnEnumBody under isWindowsMSVCEnvironment) */
    if (b.microsoft_abi && packing == EnumPacking::Natural && !negative_bits &&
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

AnalysisResult EnumerationDefinition::finish(EnumPacking packing,
                                             TokenIndex name_at)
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
    if (!fixed_type) {
        /* [dcl.enum]/7: "If the enumerator-list is empty, the underlying type
           is as if the enumeration had a single enumerator with value 0" */
        if (declared.empty())
            positive_bits = 1;
        fits = choose_underlying(known, packing);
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
        if (const AnalysisResult r = analysis.extension_used(
                DiagnosticId::SemaEnumTooLarge, name_at);
            r != AnalysisResult::WellFormed)
            return r;
    }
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
    const auto refers_to_analysed =
        this->nested_name_specifier(nested_name_specifier);
    if (refers_to_analysed.result() != AnalysisResult::WellFormed)
        return refers_to_analysed.result();
    const auto &refers_to = refers_to_analysed.value();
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
    bool declared_directly =
        enumeration &&
        enumeration->declared_directly_in(class_or_namespace, found.found_in);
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
   class through, or in that class, 0: neither; naming the class a
   qualified name gives) is an error unless it is accessible */
AnalysisResult
SemanticAnalysis::member_access_allowed(TokenIndex t, sema::Declared e,
                                        Optional<sema::Class> through,
                                        Optional<sema::Class> naming)
{
    if (e.enclosing().class_scope() &&
        (!accessible(e, through) || !accessible_through(e, through, naming))) {
        if (const AnalysisResult denied =
                access_error(t,
                             "a private or protected member's name can "
                             "be used only by members and friends of "
                             "the class in which it is declared",
                             "class.access");
            denied != AnalysisResult::WellFormed)
            return denied;
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::elaborated_enum_type(SyntaxRef n,
                                       Optional<sema::Declared> e_declared,
                                       ElaboratedEnumUse use, TypeIndex &type)
{
    if (!e_declared)
        return not_supported_because(
            n, "basic.lookup.elab",
            "an elaborated enum name that finds no enumeration");
    sema::Declared e = e_declared.value();
    if (e.names_enumeration_through_typedef()) {
        /* [dcl.type.elab]/2: "If the identifier or simple-template-id
           resolves to a typedef-name, the elaborated-type-specifier is
           ill-formed"; [enum.udecl]/1's elaborated-enum-specifier takes one
           (CWG2621, [impl.clang]), also of a cv-qualified enumeration */
        if (use == ElaboratedEnumUse::TypeSpecifier)
            return ill_formed(n,
                              "an elaborated-type-specifier shall not name a "
                              "typedef-name",
                              "dcl.type.elab");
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
 * non-dependent previously declared enumeration type" with "a reachable
 * enum-specifier", /2: the declaration "introduces the enumerator names of
 * the named enumeration as if by a using-declaration for each enumerator".
 * [enum.udecl]/3: in a class the enumerators become its members, with the
 * access in force.
 */
AnalysisResult SemanticAnalysis::using_enum_declaration(UsingEnumDeclaration n,
                                                        sema::Scope scope)
{
    if (n.size() != 3 ||
        !first_element(n.elements(1)).is(SyntaxKind::ElaboratedEnumSpecifier))
        return not_supported_because(
            n, "enum.udecl",
            "a using enum without an elaborated-enum-specifier");
    /* [impl.clang] a using-enum-declaration whose name the template's
       definition showed dependent is an error of the definition (clang
       does not instantiate it): not reported again */
    if (instantiation_depth &&
        reported_at_definition(first_element(n.elements(1)).first_token() + 1))
        return AnalysisResult::WellFormed;
    TypeIndex type;
    if (const AnalysisResult r =
            elaborated_enum_specifier(
                ElaboratedEnumSpecifier(first_element(n.elements(1))),
                ElaboratedEnumUse::UsingEnumDeclaration)
                .into(type);
        r != AnalysisResult::WellFormed)
        return r;
    const struct Type &t = type_table[type];
    /* [enum.udecl]/1: the type shall be an enumeration (a simple-template-id
       of an alias template names any type: CWG2621; clang's "is not an
       enumerated type") */
    if (t.kind != Type::Kind::Enumeration &&
        !depends_on_template_parameter(QualifiedType::make(type, cv_none)))
        return ill_formed(n,
                          "the type a using-enum-declaration names shall be "
                          "an enumeration",
                          "enum.udecl");
    if (t.kind != Type::Kind::Enumeration || !t.entity)
        return not_supported_because(
            n, "enum.udecl",
            "a using enum of a type that is no named enumeration");
    auto enumeration = as_enumeration(t.entity).value();
    /* [temp.inst]/3: a scoped member enumeration of a specialization,
       defined where its enumerators are named */
    if (const AnalysisResult defined = define_member_enumeration(enumeration);
        defined != AnalysisResult::WellFormed)
        return defined;
    /* "the type shall have a reachable enum-specifier": an enumeration
       declared only opaquely has not (clang's "is incomplete") */
    if (!enumeration.defined() && !enumeration.properties().abandoned)
        return ill_formed(n,
                          "the enumeration a using-enum-declaration names "
                          "shall have a reachable enum-specifier",
                          "enum.udecl");
    /* (a definition analysis gave up in: its enumerators are not all known) */
    if (!enumeration.defined())
        return not_supported_because(
            n, "enum.udecl",
            "a using enum of an enumeration whose definition was not analysed");
    if (const AnalysisResult once =
            using_declared_once(scope, enumeration, n.first_token());
        once != AnalysisResult::WellFormed)
        return once;
    /* [enum.udecl]/2: each enumerator as by a using-declaration: one that
       conflicts is an error of its own and the others are introduced all
       the same (clang), whatever the order of the enumerator-list */
    AnalysisResult result = AnalysisResult::WellFormed;
    for (sema::Enumerator enumerator : enumeration.enumerators()) {
        const AnalysisResult introduced =
            introduce_using(n, scope, enumerator, n.first_token());
        if (introduced == AnalysisResult::IllFormed)
            result = introduced;
        else if (introduced != AnalysisResult::WellFormed)
            return introduced;
    }
    return result;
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
                                                  FoundAs found_as)
{
    /* [namespace.udecl]/19: "A synonym created by a using-declaration has the
       usual accessibility for a member-declaration": an enumerator a class
       has by a using-declaration or a using-enum-declaration is its member
       with the access of that declaration, not of its own enumeration's
       scope: the binding lookup selected says which */
    if (found_as.bound_in && found_as.bound_in->class_scope()) {
        const Optional<sema::NameBinding> binding =
            found_as.bound_in->binding(e.name());
        if (binding &&
            !binding->accessible_from(found_as.naming, found_as.reachable_in)) {
            if (const AnalysisResult denied =
                    access_error(t,
                                 "a private or protected member's name can "
                                 "be used only by members and friends of "
                                 "the class in which it is declared",
                                 "class.access");
                denied != AnalysisResult::WellFormed)
                return denied;
        }
    } else if (found_as.found_in && !found_as.found_in->class_scope() &&
               e.enclosing().class_scope()) {
        /* [namespace.udecl]/19: a synonym a using-declaration made in a
           namespace or block scope has the access of a member of that scope:
           the using-declaration checked the member's, at its own place
           (using D::a; of a member D makes public) */
    } else {
        if (const AnalysisResult allowed =
                member_access_allowed(t, e, found_as.naming);
            allowed != AnalysisResult::WellFormed)
            return allowed;
    }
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
