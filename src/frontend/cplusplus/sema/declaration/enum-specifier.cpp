/*
 * enum-specifier.cpp: [dcl.enum] Enumeration declarations.
 *
 *     enum-name:
 *         identifier
 *
 *     enum-key:
 *         enum
 *         enum class
 *         enum struct
 *
 * [dcl.enum]/2: "The enumeration type declared with an enum-key of only
 * enum is an unscoped enumeration, and its enumerators are unscoped
 * enumerators."  An unscoped enumerator is declared in the scope the
 * enumeration is in ([basic.scope.enum]); a scoped one in the
 * enumeration's own, which declared_names does not keep.
 */
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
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

/*
 * [dcl.enum]/1: "An enumeration is a distinct type ([basic.compound]) with
 * named constants.  Its name becomes an enum-name within its scope."
 *
 *     enum-specifier:
 *         enum-head { enumerator-list_opt }
 *         enum-head { enumerator-list , }
 *
 * What analysis has rules for: an enum-head without attributes or a
 * nested-name-specifier, in any scope; the enumeration is defined there
 * once.  The underlying type of an enumeration whose underlying type is
 * not fixed is clang's ([dcl.enum]/7, "implementation-defined"): unsigned
 * int, unsigned long or unsigned long long when no enumerator is negative,
 * else int, long or long long, the first that holds every value, and the
 * promoted type of such an enumeration ([conv.prom]/4) is int when every
 * value fits in it.
 */
AnalysisResult SemanticAnalysis::enum_specifier(SyntaxRef n, TypeIndex &type)
{
    type = 0;
    AnalysisResult r = enum_specifier_rules(n, type);
    /* a definition analysis gave up in (or found ill-formed) leaves an
       enumeration with only some of its enumerators: no underlying type,
       so a use of it is unsupported too ([expr.prim.id.qual]'s "shall be
       followed by the name of an enumerator" would be a false error) */
    if (r != AnalysisResult::WellFormed && type &&
        type_table[type].kind == Type::Kind::Enumeration) {
        auto enumeration = as_enumeration(type_table[type].entity).value();
        if (!enumeration.defined(*this))
            enumeration.abandon(*this);
    }
    /* [basic.scope.enum]/1: an unscoped enumeration's enumerators are
       declared in the scope it is in; a definition analysis gave up in
       declared only some, or none: the scope's names are not all known */
    if (r == AnalysisResult::Unsupported &&
        !n.is(SyntaxKind::OpaqueEnumDeclaration)) {
        bool scoped = false;
        if (EnumHead head = EnumSpecifier(n).enum_head(); head.enum_key())
            scoped = true;
        sema::Scope scope = current_scope;
        if (defining_class)
            scope = scope_of(defining_class);
        if (!scoped)
            note_unknown_scope(scope);
    }
    return r;
}

AnalysisResult SemanticAnalysis::enum_specifier_rules(SyntaxRef n,
                                                      TypeIndex &type)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    OwnedArray<SyntaxElement> head;
    /* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration
       of an enumeration in the current scope or a declaration of a new
       enumeration": its head and no enumerator-list */
    bool opaque = n.is(SyntaxKind::OpaqueEnumDeclaration);
    /* the enum-head's parts (an opaque-enum-declaration's are its own),
       then what follows the enum-specifier's { */
    OwnedArray<SyntaxElement> braced;
    bool brace = false;
    bool headed = false;
    for (SyntaxElement c : n.elements()) {
        if (brace) {
            braced.append(c);
            continue;
        }
        if (c.is(PreprocessingOpOrPunc::LeftBrace)) {
            brace = true;
            continue;
        }
        /* an enum-head not followed by its { */
        if (headed)
            break;
        if (EnumHead h = c.enum_head()) {
            for (SyntaxElement part : h.elements())
                head.append(part);
            headed = true;
            continue;
        }
        head.append(c);
    }
    bool scoped = false;
    uint32_t name = 0;
    TokenIndex name_at = n.first_token();
    SyntaxRef base = 0;
    SyntaxRef qualifier = 0;
    bool packed = false;
    for (SyntaxElement c : head) {
        if (c.is(SyntaxKind::EnumKey)) {
            scoped = true;
            continue;
        }
        if (c.is(SyntaxKind::EnumBase)) {
            base = c;
            continue;
        }
        if (c.is_token() && c.keyword() == StandardKeyword::Enum)
            continue;
        if (opaque && c.is(PreprocessingOpOrPunc::Semicolon))
            continue;
        if (c.is_identifier()) {
            name = tokens.identifier(c.token());
            name_at = c.token();
            continue;
        }
        /* enum-head-name with a nested-name-specifier */
        if (EnumHeadName parts = c.enum_head_name(); !opaque && parts) {
            SyntaxElement identifier = parts.identifier();
            if (NestedNameSpecifier q = parts.nested_name_specifier();
                q && identifier) {
                qualifier = q;
                name = tokens.identifier(identifier.token());
                name_at = identifier.token();
                continue;
            }
        }
        /* [dcl.enum]/1's attribute-specifier-seq, one that changes nothing
           generated ([[maybe_unused]], [[deprecated]]) */
        if (c.is(SyntaxKind::AttributeSpecifierSeq,
                 SyntaxKind::AttributeSpecifier, SyntaxKind::AlignmentSpecifier,
                 SyntaxKind::GnuAttributeSpecifier)) {
            VTRY(r, enum_head_attributes(c, packed));
            continue;
        }
        /* another enum-head-name */
        return not_supported_because(n, "dcl.enum",
                                     "an unexpected part in an enum-head");
    }
    if (!opaque && !brace)
        return not_supported_because(
            n, "dcl.enum", "an enum-specifier with no enumerator braces");
    OwnedArray<SyntaxElement> enumerators;
    for (SyntaxElement c : braced) {
        if (c.is(SyntaxKind::EnumeratorList)) {
            for (SyntaxElement item : c.elements())
                if (!item.is(PreprocessingOpOrPunc::Comma))
                    enumerators.append(item);
            continue;
        }
        if (c.is(PreprocessingOpOrPunc::Comma,
                 PreprocessingOpOrPunc::RightBrace))
            continue;
        enumerators.append(c);
    }

    /* [dcl.enum]/5: "For a scoped enumeration type, the underlying type is
       int if it is not explicitly specified.  In both of these cases, the
       underlying type is said to be fixed." */
    FundamentalType fixed = FundamentalType::None;
    if (scoped)
        fixed = FundamentalType::Int;
    if (base) {
        TypeSpecifierSeq seq = EnumBase(base).type_specifier_seq();
        if (base.size() != 2 || !seq)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base of an unexpected shape");
        Specified s;
        placeholder_forbidden = "in an enum-base";
        VTRY(r, decl_specifier_seq(seq, s, true));
        /* [dcl.enum]/2: "The type-specifier-seq of an enum-base shall name
           an integral type; any cv-qualification is ignored." */
        if (!s.has_type)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base that names no type");
        QualifiedType named = s.type;
        /* [ext:clang_atomic] _Atomic(T): clang ignores the qualifier with a
           warning that is an error by default
           (-Wunderlying-atomic-qualifier-ignored) */
        if (type_table[named.unqualified()].kind == Type::Kind::Atomic)
            return ill_formed(base,
                              "an _Atomic qualifier on an enum-base is "
                              "ignored, so the enumeration is not atomic",
                              "ext.clang");
        if (!is_integral(named)) {
            Type::Kind kind = type_table[named.unqualified()].kind;
            if (kind == Type::Kind::Dependent ||
                kind == Type::Kind::TemplateParameter ||
                kind == Type::Kind::Placeholder ||
                kind == Type::Kind::PackExpansion)
                return not_supported_because(
                    n, "dcl.enum", "an enum-base of a dependent type");
            /* a class, an enumeration, _BitInt ([ext:clang_bit_int]: clang's
               "invalid underlying type"), a floating-point or compound type */
            return ill_formed(base,
                              "the type-specifier-seq of an enum-base shall "
                              "name an integral type",
                              "dcl.enum");
        }
        fixed = fundamental_of(named);
    }

    /* the scope the enumeration is declared in: [basic.scope.enum]/1 the
       unscoped enumerators are declared there too */
    Optional<sema::Declared> scope = declared_or_none(current_scope);
    if (defining_class)
        scope = declared_or_none(scope_of(defining_class));
    /* [dcl.enum]/4: a qualified enum-head-name redeclares an enumeration
       declared before; the redeclaration is in that enumeration's scope */
    if (qualifier) {
        VTRY(pr, enumeration_previously_declared(NestedNameSpecifier(qualifier),
                                                 name, name_at, scope));
    }
    Optional<sema::Enum> redeclaration;
    sema::PriorDeclaration prior;
    bool is_fixed = fixed != FundamentalType::None;
    if (name) {
        prior = find_prior_declaration(scope_at(index_of(scope)), name);
        if (prior.enumeration &&
            (opaque || !prior.enumeration->defined(*this))) {
            /* [dcl.enum]/3: "If an enum-head-name contains a
               nested-name-specifier ...  Otherwise, ... the enumeration
               ... shall be a redeclaration ...: the enum-key and the
               underlying type shall be the same" ("An enumeration whose
               underlying type is fixed ... both shall specify the same
               underlying type"; scoped-ness the same) */
            /* (a definition analysis gave up in has no underlying type:
               enum_specifier takes it away, so there is none to compare) */
            const EnumProperties &was = prior.enumeration->properties(*this);
            /* [ext.gnu] enum E; redeclaring an unscoped enumeration
               without an enum-base (the parser takes it only after E's
               declaration): GCC's and clang's, it changes nothing (in a
               class too, clang's warning) */
            if (opaque && !scoped && !is_fixed && !was.scoped &&
                !was.fixed_underlying && !qualifier)
                return AnalysisResult::WellFormed;
            bool other_underlying = was.complete() && was.underlying != fixed;
            if (!was.fixed_underlying || !is_fixed || was.scoped != scoped ||
                other_underlying)
                return ill_formed_at_token(name_at,
                                           "each redeclaration of an "
                                           "enumeration shall have the same "
                                           "enum-key and underlying type",
                                           "dcl.enum");
            /* [class.mem]/5: a member is declared once, but an enumeration
               introduced by an opaque-enum-declaration may be redeclared
               with an enum-specifier */
            if (opaque && defining_class)
                return ill_formed_at_token(name_at,
                                           "a member shall not be declared "
                                           "twice in the member-specification",
                                           "class.mem");
            prior.enumeration->redeclare(*this);
            type = prior.enumeration->type(*this).unqualified();
            if (opaque) {
                return AnalysisResult::WellFormed;
            }
            redeclaration = prior.enumeration;
        } else if (prior.enumeration || prior.other) {
            if (prior.enumeration)
                /* [basic.def.odr]/1: "No translation unit shall contain
                   more than one definition of any variable, function, class
                   type, enumeration type, template, default argument for a
                   parameter (for a function in a given scope), or default
                   template argument." */
                return ill_formed_at_token(name_at,
                                           "no translation unit shall "
                                           "contain more than one definition "
                                           "of any enumeration type",
                                           "basic.def.odr");
            /* [basic.scope.declarative]/4: in one scope an enumeration name
               may share its name only with variables, data members,
               enumerators or functions (which hide it); a class, namespace,
               template or alias of that name makes the program ill-formed
               (a typedef-name naming this enumeration is [dcl.typedef]'s) */
            Entity::Kind other = entity_table[prior.other_entity].kind;
            /* (the name of an earlier declaration that was ill-formed:
               this one is judged with that error already made) */
            if (opaque && other == Entity::Kind::None)
                return ill_formed_at_token(name_at,
                                           "each redeclaration of an "
                                           "enumeration shall have the same "
                                           "enum-key and underlying type",
                                           "dcl.enum");
            if (other != Entity::Kind::ClassType &&
                other != Entity::Kind::NamespaceEntity &&
                other != Entity::Kind::TemplateEntity)
                return not_supported_because(
                    n, "basic.scope.declarative",
                    "an enum definition whose name is a typedef-name or "
                    "held by a declaration not analysed");
            return ill_formed_at_token(name_at,
                                       "an enumeration name shall not be "
                                       "declared in a scope that declares the "
                                       "name otherwise",
                                       "basic.scope.declarative");
        }
    }
    if (opaque && !is_fixed)
        /* (the parser requires an unscoped one's enum-base) */
        return not_supported_because(
            n, "dcl.enum",
            "an opaque enum declaration with no fixed underlying type");
    bool redeclared = redeclaration.has_value();
    /* [class.access.spec]/4: "When a member is redeclared within its class
       definition, the access specified at its redeclaration shall be the
       same as at its initial declaration." (a redeclaration elsewhere keeps
       the member's access) */
    if (redeclared && defining_class &&
        index_of(scope) == scope_of(defining_class) &&
        redeclaration->access(*this) != declaration_access)
        return ill_formed_at_token(name_at,
                                   "the access of a member's redeclaration "
                                   "within its class shall be the same as at "
                                   "its initial declaration",
                                   "class.access.spec");
    sema::Enum enumeration;
    if (redeclared)
        enumeration = redeclaration.value();
    else
        enumeration = make_enumeration(name, scope_at(index_of(scope)),
                                       declared_or_none(prior.hider));
    type = enumeration.type(*this).unqualified();
    /* [dcl.enum]/6: "An enumeration whose underlying type is fixed is an
       incomplete type from its point of declaration
       ([basic.scope.pdecl]) to immediately after its enum-base (if any),
       at which point it becomes a complete type." */
    enumeration.declare(*this, scoped, is_fixed, fixed);
    if (opaque)
        return AnalysisResult::WellFormed;
    /* [temp.inst]/3: a scoped member enumeration of a class template's
       implicit instantiation is defined where it is needed */
    if (scoped && !redeclared && !defining_deferred_enum && defining_class &&
        index_of(scope) == scope_of(defining_class) &&
        implicitly_instantiated_class(class_of(index_of(scope)))) {
        DeferredMemberEnum d;
        d.enumeration = enumeration.index();
        d.scope = current_scope;
        d.defining_class = scope_of(defining_class);
        d.specifier = n;
        d.declaration = current_declaration;
        d.class_instantiating = class_instantiating;
        d.access = declaration_access;
        deferred_member_enums.append(d);
        return AnalysisResult::WellFormed;
    }

    OwnedArray<EntityIndex> enumerators_declared;
    /* [dcl.enum]/5: "Following the closing brace of an enum-specifier, each
       enumerator has the type of its enumeration", so a claim placed after
       the declaration about an expression of the enumerator-list would be
       about another type: none is made (the scope claims are placed in is
       no scope while the list is analysed) */
    struct ClaimsOff {
        EntityIndex &scope;
        EntityIndex saved;
        ~ClaimsOff()
        {
            scope = saved;
        }
    } no_claims = {.scope = claim_scope, .saved = claim_scope};
    claim_scope = EntityIndex{UINT32_MAX};
    common::Int128 previous = -1;
    FundamentalType previous_type = FundamentalType::Int;
    if (is_fixed)
        previous_type = fixed;
    bool any = false;
    /* an enumerator after a refused initializer, with none of its own,
       has no known value either */
    bool value_unknown = false;
    AnalysisResult deferred = AnalysisResult::WellFormed;
    unsigned positive_bits = 0, negative_bits = 0;
    /* [basic.scope.enum]/1: a scoped enumeration's enumerator-list is its
       own scope, so a later initializer names an earlier enumerator
       unqualified; the enclosing scope again after the list */
    struct ScopeRestore {
        sema::Scope &current, saved;
        ~ScopeRestore()
        {
            current = saved;
        }
    } restore_scope = {.current = current_scope, .saved = current_scope};
    /* [basic.lookup.unqual]: after a qualified enum-head-name the names
       are looked up as in the nominated scope, with its access.  From the
       enumeration's own scope outward, so an enumeration declared in an
       inline namespace finds that namespace's names first: P1787R6's
       rule (C++23 [basic.lookup.unqual]/1, the scope's parent), which
       clang trunk's SemaCXX/inline-namespace-redeclarations.cpp and MSVC
       follow; n4861's /12 names "the ... scopes containing the
       enum-specifier", and clang 23 and GCC 15 find both namespaces'
       names (ambiguous) */
    if (scoped || qualifier)
        current_scope = scope_at(enumeration.index());
    Optional<sema::Scope> context = access_class;
    if (qualifier && !is_namespace(scope))
        context = optional_scope(index_of(scope));
    ScopedValue<Optional<sema::Scope>> enumerator_access(access_class, context);
    /* [temp.spec]/6: an enumerator-list is checked */
    FlagSet checked(explicit_declaration_names, false);
    for (SyntaxElement c : enumerators) {
        SyntaxElement id = c;
        SyntaxElement init;
        bool has_init = false;
        if (c.is(SyntaxKind::EnumeratorDefinition)) {
            EnumeratorWithValueValued valued = EnumeratorWithValue(c).valued();
            if (!valued)
                return not_supported_because(
                    n, "dcl.enum",
                    "an enumerator-definition of an unexpected shape");
            id = valued.enumerator();
            init = valued.value();
            has_init = true;
        }
        /* [dcl.enum]/2: "The optional attribute-specifier-seq in an
           enumerator appertains to that enumerator": one without effect
           (Apple's availability) is passed over */
        if (Enumerator e = id.enumerator()) {
            for (SyntaxElement attrs : e.elements())
                if (attrs.is_node() &&
                    !class_head_attributes_without_effect(attrs))
                    return not_supported_because(
                        n, "dcl.enum",
                        "an enumerator attribute that has an effect");
            id = e.identifier();
        }
        if (!id.is_token() || tokens[id.token()].kind != TokenKind::Identifier)
            return not_supported_because(n, "dcl.enum",
                                         "an enumerator that is no identifier");
        TokenIndex at = id.token();
        common::Int128 value = 0;
        FundamentalType value_type = previous_type;
        if (has_init) {
            /* a refused initializer leaves this enumerator's value unknown
               ([dcl.enum]/2); the list goes on, so a later enumerator with
               an initializer of its own is declared with its value */
            auto explicit_value = [&]() -> AnalysisResult {
                ExpressionMeaning m;
                AnalysisResult r = expression(init, m);
                if (r != AnalysisResult::WellFormed)
                    return r;
                VTRY_SET(r, operand_value(node_of(init), m));
                /* "If the expression has unscoped enumeration type, the
                   enumerator has the underlying type of that enumeration
                   type" */
                /* [conv]/5, [expr.const]/8 of C++14: an expression of class
                   type where an integral constant expression is required is
                   contextually implicitly converted to an integral or
                   unscoped enumeration type (a converted constant expression
                   of a fixed underlying type takes the same user-defined
                   conversion) */
                if (r == AnalysisResult::WellFormed &&
                    type_table[m.type.unqualified()].kind ==
                        Type::Kind::ClassType) {
                    VTRY_SET(r, switch_class_condition(n, m));
                }
                if (r != AnalysisResult::WellFormed)
                    return r;
                /* [dcl.enum]/6: the enumeration is incomplete in its own
                   enumerator-list unless its underlying type is fixed */
                if (auto own = as_enumeration(m.type);
                    own && own->known_incomplete(*this))
                    return ill_formed_at_token(first_token(init),
                                               "an expression of an "
                                               "incomplete enumeration type "
                                               "is no integral constant "
                                               "expression",
                                               "dcl.enum");
                if (enumeration_of(m.type) && unscoped_enumeration(m.type))
                    enumeration_as_underlying(m);
                if (!is_integral(m.type)) {
                    Type::Kind kind = type_table[m.type.unqualified()].kind;
                    if (kind == Type::Kind::Dependent ||
                        kind == Type::Kind::TemplateParameter ||
                        kind == Type::Kind::Placeholder ||
                        kind == Type::Kind::PackExpansion ||
                        kind == Type::Kind::None ||
                        (kind == Type::Kind::Enumeration &&
                         !scoped_enumeration(m.type)))
                        return not_supported_because(
                            n, "dcl.enum",
                            "an enumerator value of a dependent type or of "
                            "an enumeration with no known underlying type");
                    /* (a scoped enumeration's value converts to no integer
                       type implicitly, [conv.integral]/1) */
                    /* [dcl.enum]/5: "the constant-expression shall be an
                       integral constant expression" (or a converted constant
                       expression of the fixed underlying type) */
                    return ill_formed_at_token(
                        first_token(init),
                        "the constant-expression shall be an "
                        "integral constant expression",
                        "dcl.enum");
                }
                bool constant = false;
                VTRY_SET(r, integral_constant_expression(n, m, constant));
                fold_reinterpreted_integer(m, constant);
                /* [dcl.enum]/5: "the constant-expression shall be an
                   integral constant expression" */
                if (!constant)
                    return not_a_constant_expression(n);
                FundamentalType f = fundamental_of(m.type);
                value = integer_value(b, f, m.value);
                if (is_fixed) {
                    /* "the constant-expression in the enumerator-definition
                       shall be a converted constant expression of the
                       underlying type": [expr.const]/10, no narrowing */
                    /* bool to an integer type is an integral promotion
                       ([conv.prom]/6); an integer to bool a boolean conversion
                       that clang allows for 0 and 1 (P1401R5, a defect report
                       against C++20): both when the value fits */
                    if (!integer_holds(b, fixed, value))
                        return ill_formed_at_token(
                            first_token(init),
                            "the constant-expression in the "
                            "enumerator-definition shall be a "
                            "converted constant expression of the "
                            "underlying type",
                            "dcl.enum");
                } else {
                    value_type = f;
                }
                return AnalysisResult::WellFormed;
            };
            AnalysisResult given = explicit_value();
            if (given == AnalysisResult::Unsupported) {
                deferred = given;
                value_unknown = true;
                value = 0;
            } else if (given != AnalysisResult::WellFormed) {
                return given;
            } else {
                value_unknown = false;
            }
        } else {
            /* "If the first enumerator has no initializer, the value of
               the corresponding constant is zero.  An enumerator-definition
               without an initializer gives the enumerator the value
               obtained by increasing the value of the previous enumerator
               by one." */
            value = previous + 1;
            if (value_unknown) {
                value = 0;
            } else if (!integer_holds(b, value_type, value)) {
                if (is_fixed)
                    return ill_formed_at_token(at,
                                               "an enumerator's value shall "
                                               "be representable in the "
                                               "fixed underlying type",
                                               "dcl.enum");
                /* "in which case the type is an unspecified integral type
                   sufficient to contain the incremented value.  If no such
                   type exists, the program is ill-formed." */
                static const auto wider = std::to_array<const FundamentalType>(
                    {FundamentalType::Int, FundamentalType::UnsignedInt,
                     FundamentalType::LongInt, FundamentalType::UnsignedLongInt,
                     FundamentalType::LongLongInt,
                     FundamentalType::UnsignedLongLongInt});
                value_type = FundamentalType::None;
                for (FundamentalType w : wider)
                    if (integer_holds(b, w, value)) {
                        value_type = w;
                        break;
                    }
                /* (none: clang's -Wenum-too-large, a warning: the value
                   wraps in the widest unsigned type) */
                if (value_type == FundamentalType::None) {
                    VTRY(r, extension_used(
                                DiagnosticId::SemaEnumeratorIncrementTooLarge,
                                at));
                    value_type = FundamentalType::UnsignedLongLongInt;
                    value = integer_wrap(b, value_type,
                                         static_cast<common::UInt128>(value));
                }
            }
        }
        if (!value_unknown && value < 0) {
            unsigned bits = signed_bits(value);
            common::keep_max(negative_bits, bits);
        } else if (!value_unknown && active_bits(value) > positive_bits) {
            positive_bits = active_bits(value);
        }
        any = true;
        previous = value;
        previous_type = value_type;
        EntityIndex enumerator;
        VTRY(added, enumeration.add_enumerator(*this, n, at, value_type, value,
                                               value_unknown, enumerator));
        enumerators_declared.append(enumerator);
    }
    if (deferred != AnalysisResult::WellFormed) {
        /* [dcl.enum]/5: after the closing brace each enumerator has the
           type of its enumeration; an enumeration without a fixed
           underlying type is not complete (its range is unknown) */
        enumeration.type_enumerators(*this, enumerators_declared);
        return deferred;
    }
    if (!any)
        positive_bits = 1;
    /* [dcl.enum]/5: "Following the closing brace of an enum-specifier,
       each enumerator has the type of its enumeration." */
    if (!enumeration.define(*this, positive_bits, negative_bits, packed,
                            enumerators_declared)) {
        /* [dcl.enum]/7: "If no integral type can represent all the
           enumerator values, the enumeration is ill-formed." */
        VTRY(r, extension_used(DiagnosticId::SemaEnumTooLarge, name_at));
    }
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.type.elab]:
 *
 *     elaborated-enum-specifier:
 *         enum nested-name-specifier_opt identifier
 *
 * [basic.lookup.elab]/2: the identifier is looked up; an enumeration found
 * is the type.  [dcl.type.elab]/3: "The class-key or enum keyword present
 * in the elaborated-type-specifier shall agree in kind with the
 * declaration to which the name in the elaborated-type-specifier refers":
 * an enumeration not declared yet is not declared by it.
 */
AnalysisResult
SemanticAnalysis::elaborated_enum_specifier(ElaboratedEnumSpecifier n,
                                            TypeIndex &type)
{
    Optional<sema::Declared> e = {};
    /* the parts an enum-head-name in a decl-specifier-seq, beside each
       other in a using-enum-declaration */
    SyntaxElement qualifier = n.nested_name_specifier();
    SyntaxElement identifier = n.identifier();
    for (SyntaxElement c : n.elements())
        if (EnumHeadName h = c.enum_head_name()) {
            qualifier = h.nested_name_specifier();
            identifier = h.identifier();
        }
    if (identifier && !qualifier) {
        /* [basic.lookup.elab]/2: unqualified name lookup "ignoring any
           non-type names that have been declared". */
        TokenIndex t = identifier.token();
        LookupResult found =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Types);
        if (found.ambiguous)
            return ill_formed_at_token(t,
                                       "a name found in two different "
                                       "namespaces whose declarations do not "
                                       "declare the same entity is ill-formed",
                                       "namespace.udir");
        if (found.unknown)
            return not_supported_because(
                n, "basic.lookup.elab",
                "an elaborated enum name whose lookup is unknown");
        /* "If the elaborated-type-specifier is introduced by the enum
           keyword and this lookup does not find a previously declared
           type-name, the elaborated-type-specifier is ill-formed" (a
           Microsoft extension declares it, not analysed) */
        if (!found.entity && !found.unknown_entity &&
            !tokens.files.behavior.microsoft_extensions)
            return ill_formed_at_token(t,
                                       "an elaborated enum name shall find a "
                                       "previously declared enumeration",
                                       "basic.lookup.elab");
        e = declared_or_none(index_of(found.entity));
    } else if (identifier) {
        /* [basic.lookup.elab]/3: with a nested-name-specifier, qualified
           name lookup "ignoring any non-type names" */
        VTRY_VALUE(q, nested_name_specifier(qualifier));
        TokenIndex t = identifier.token();
        LookupResult found = lookup_qualified(q.entity, tokens.identifier(t),
                                              LookupFilter::Types);
        /* (/2: none in a complete class or a namespace is ill-formed too,
           clang's "no enum named 'Member' in 'B<int>'"; in an
           instantiation the member's failure is not the instantiation's
           yet: left refused) */
        bool complete_scope =
            !q.entity.global() &&
            (is_namespace(declared_or_none(q.entity)) ||
             (entity_table[q.entity].kind == Entity::Kind::ClassType &&
              entity_table[q.entity].defined &&
              !class_defined_with_errors(class_of(q.entity))));
        if (!found.ambiguous && !found.unknown && !found.entity &&
            !found.unknown_entity && complete_scope && !instantiation_depth &&
            !unparsed_may_declare_in(tokens.identifier(t), q.entity))
            return ill_formed_at_token(t,
                                       "an elaborated enum name shall find a "
                                       "previously declared enumeration",
                                       "basic.lookup.elab");
        if (found.ambiguous || found.unknown || !found.entity)
            return not_supported_because(
                n, "basic.lookup.elab",
                "a qualified elaborated enum name that was not found");
        e = declared_or_none(index_of(found.entity));
        VTRY(allowed, member_access_allowed(t, declared_of(index_of(e))));
    } else {
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated enum specifier that is no plain name");
    }
    return elaborated_enum_type(n, e, type);
}

} // namespace cplusplus
