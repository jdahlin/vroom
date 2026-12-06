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
unsigned active_bits(__int128 v)
{
    unsigned n = 0;
    for (auto u = static_cast<unsigned __int128>(v); u; u >>= 1)
        n++;
    return n;
}

unsigned signed_bits(__int128 v)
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
analysis_result semantic_analysis::enum_specifier(SyntaxRef n, type_index &type)
{
    type = 0;
    analysis_result r = enum_specifier_rules(n, type);
    /* a definition analysis gave up in (or found ill-formed) leaves an
       enumeration with only some of its enumerators: no underlying type,
       so a use of it is unsupported too ([expr.prim.id.qual]'s "shall be
       followed by the name of an enumerator" would be a false error) */
    if (r != analysis_result::well_formed && type &&
        type_table[type].kind == type::Kind::enumeration) {
        auto enumeration = as_enumeration(type_table[type].entity).value();
        if (!enumeration.defined())
            enumeration.abandon();
    }
    /* [basic.scope.enum]/1: an unscoped enumeration's enumerators are
       declared in the scope it is in; a definition analysis gave up in
       declared only some, or none: the scope's names are not all known */
    if (r == analysis_result::unsupported &&
        !n.is(syntax_kind::opaque_enum_declaration)) {
        bool scoped = false;
        if (n.size() && n[0].is(syntax_kind::enum_head))
            for (SyntaxElement c : n[0].elements())
                if (c.is(syntax_kind::enum_key))
                    scoped = true;
        entity_index scope = current_scope;
        if (defining_class)
            scope = defining_class;
        if (!scoped)
            note_unknown_scope(scope);
    }
    return r;
}

analysis_result semantic_analysis::enum_specifier_rules(SyntaxRef n,
                                                        type_index &type)
{
    const implementation_defined_behavior &b = tokens.files.behavior;
    owned_array<SyntaxElement> head;
    uint32_t i = 0;
    /* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration
       of an enumeration in the current scope or a declaration of a new
       enumeration": its head and no enumerator-list */
    bool opaque = n.is(syntax_kind::opaque_enum_declaration);
    if (n.size() && n[0].is(syntax_kind::enum_head)) {
        auto h = n[0];
        for (uint32_t k = 0; k < h.size(); k++)
            head.append(n[0][k]);
        i = 1;
    } else {
        for (; i < n.size() && !n[i].is(preprocessing_op_or_punc::LEFT_BRACE);
             i++)
            head.append(n[i]);
    }
    bool scoped = false;
    uint32_t name = 0;
    token_index name_at = n.first_token();
    SyntaxRef base = 0;
    SyntaxRef qualifier = 0;
    bool packed = false;
    for (SyntaxElement c : head) {
        if (c.is(syntax_kind::enum_key)) {
            scoped = true;
            continue;
        }
        if (c.is(syntax_kind::enum_base)) {
            base = c;
            continue;
        }
        if (c.is_token() && c.keyword() == standard_keyword::enum_)
            continue;
        if (opaque && c.is(preprocessing_op_or_punc::SEMICOLON))
            continue;
        if (c.is_identifier()) {
            name = tokens.identifier(c.token());
            name_at = c.token();
            continue;
        }
        /* enum-head-name with a nested-name-specifier */
        if (!opaque && c.is(syntax_kind::enum_head_name)) {
            SyntaxElement parts = n[0][0];
            for (SyntaxElement h : head)
                if (h.is(syntax_kind::enum_head_name))
                    parts = h;
            if (parts.size() == 2 &&
                parts[0].is(syntax_kind::nested_name_specifier) &&
                parts[1].is_identifier()) {
                qualifier = parts[0];
                name = tokens.identifier(parts[1].token());
                name_at = parts[1].token();
                continue;
            }
        }
        /* [dcl.enum]/1's attribute-specifier-seq, one that changes nothing
           generated ([[maybe_unused]], [[deprecated]]) */
        if (c.is(syntax_kind::attribute_specifier_seq,
                 syntax_kind::attribute_specifier,
                 syntax_kind::alignment_specifier,
                 syntax_kind::gnu_attribute_specifier)) {
            VTRY(r, enum_head_attributes(c, packed));
            continue;
        }
        /* another enum-head-name */
        return not_supported_because(n, "dcl.enum",
                                     "an unexpected part in an enum-head");
    }
    if (!opaque &&
        (i >= n.size() || !n[i].is(preprocessing_op_or_punc::LEFT_BRACE)))
        return not_supported_because(
            n, "dcl.enum", "an enum-specifier with no enumerator braces");
    owned_array<SyntaxElement> enumerators;
    for (i++; i < n.size(); i++) {
        SyntaxElement c = n[i];
        if (c.is(syntax_kind::enumerator_list)) {
            for (uint32_t k = 0; k < c.size(); k++) {
                SyntaxElement item = c[k];
                if (!item.is(preprocessing_op_or_punc::COMMA))
                    enumerators.append(item);
            }
            continue;
        }
        if (c.is(preprocessing_op_or_punc::COMMA,
                 preprocessing_op_or_punc::RIGHT_BRACE))
            continue;
        enumerators.append(c);
    }

    /* [dcl.enum]/5: "For a scoped enumeration type, the underlying type is
       int if it is not explicitly specified.  In both of these cases, the
       underlying type is said to be fixed." */
    fundamental_type fixed = fundamental_type::none;
    if (scoped)
        fixed = fundamental_type::int_;
    if (base) {
        if (base.size() != 2 || !base[1].is(syntax_kind::type_specifier_seq))
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base of an unexpected shape");
        specified s;
        placeholder_forbidden = "in an enum-base";
        VTRY(r, decl_specifier_seq(base[1], s, true));
        /* [dcl.enum]/2: "The type-specifier-seq of an enum-base shall name
           an integral type; any cv-qualification is ignored." */
        if (!s.has_type)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base that names no type");
        qualified_type named = s.type;
        /* [ext:clang_atomic] _Atomic(T): clang ignores the qualifier with a
           warning that is an error by default
           (-Wunderlying-atomic-qualifier-ignored) */
        if (type_table[named.unqualified()].kind == type::Kind::atomic)
            return ill_formed(base,
                              "an _Atomic qualifier on an enum-base is "
                              "ignored, so the enumeration is not atomic",
                              "ext.clang");
        if (!is_integral(named)) {
            type::Kind kind = type_table[named.unqualified()].kind;
            if (kind == type::Kind::dependent ||
                kind == type::Kind::template_parameter ||
                kind == type::Kind::placeholder ||
                kind == type::Kind::pack_expansion)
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
    entity_index scope = current_scope;
    if (defining_class)
        scope = defining_class;
    /* [dcl.enum]/4: a qualified enum-head-name redeclares an enumeration
       declared before; the redeclaration is in that enumeration's scope */
    if (qualifier) {
        VTRY(pr, enumeration_previously_declared(NestedNameSpecifier(qualifier),
                                                 name, name_at, scope));
    }
    optional<sema::Enum> redeclaration;
    sema::PriorDeclaration prior;
    bool is_fixed = fixed != fundamental_type::none;
    if (name) {
        prior = find_prior_declaration(scope, name);
        if (prior.enumeration && (opaque || !prior.enumeration->defined())) {
            /* [dcl.enum]/3: "If an enum-head-name contains a
               nested-name-specifier ...  Otherwise, ... the enumeration
               ... shall be a redeclaration ...: the enum-key and the
               underlying type shall be the same" ("An enumeration whose
               underlying type is fixed ... both shall specify the same
               underlying type"; scoped-ness the same) */
            /* (a definition analysis gave up in has no underlying type:
               enum_specifier takes it away, so there is none to compare) */
            const EnumProperties &was = prior.enumeration->properties();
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
            prior.enumeration->redeclare();
            type = prior.enumeration->type().unqualified();
            if (opaque) {
                bind_used(name_at, prior.enumeration->index().index());
                return analysis_result::well_formed;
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
            entity::Kind other = entity_table[prior.other_entity].kind;
            if (other != entity::Kind::class_type &&
                other != entity::Kind::namespace_entity &&
                other != entity::Kind::template_entity)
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
    if (redeclared && defining_class && scope == defining_class &&
        redeclaration->access() != declaration_access)
        return ill_formed_at_token(name_at,
                                   "the access of a member's redeclaration "
                                   "within its class shall be the same as at "
                                   "its initial declaration",
                                   "class.access.spec");
    sema::Enum enumeration;
    if (redeclared)
        enumeration = redeclaration.value();
    else
        enumeration = make_enumeration(name, scope, prior.hider);
    type = enumeration.type().unqualified();
    if (name) {
        if (redeclared)
            bind_used(name_at, enumeration.index().index());
        else
            bind_declared(name_at, enumeration.index().index());
    }
    /* [dcl.enum]/6: "An enumeration whose underlying type is fixed is an
       incomplete type from its point of declaration
       ([basic.scope.pdecl]) to immediately after its enum-base (if any),
       at which point it becomes a complete type." */
    enumeration.declare(scoped, is_fixed, fixed);
    if (opaque)
        return analysis_result::well_formed;
    /* [temp.inst]/3: a scoped member enumeration of a class template's
       implicit instantiation is defined where it is needed */
    if (scoped && !redeclared && !defining_deferred_enum && defining_class &&
        scope == defining_class && implicitly_instantiated_class(scope)) {
        DeferredMemberEnum d;
        d.enumeration = enumeration.as_scope();
        d.scope = current_scope;
        d.defining_class = defining_class;
        d.specifier = n;
        d.declaration = current_declaration;
        d.class_instantiating = class_instantiating;
        d.access = declaration_access;
        deferred_member_enums.append(d);
        return analysis_result::well_formed;
    }

    owned_array<EnumeratorIndex> enumerators_declared;
    /* [dcl.enum]/5: "Following the closing brace of an enum-specifier, each
       enumerator has the type of its enumeration", so a claim placed after
       the declaration about an expression of the enumerator-list would be
       about another type: none is made (the scope claims are placed in is
       no scope while the list is analysed) */
    struct claims_off {
        entity_index &scope;
        entity_index saved;
        ~claims_off()
        {
            scope = saved;
        }
    } no_claims = {.scope = claim_scope, .saved = claim_scope};
    claim_scope = entity_index{UINT32_MAX};
    __int128 previous = -1;
    fundamental_type previous_type = fundamental_type::int_;
    if (is_fixed)
        previous_type = fixed;
    bool any = false;
    /* an enumerator after a refused initializer, with none of its own,
       has no known value either */
    bool value_unknown = false;
    analysis_result deferred = analysis_result::well_formed;
    unsigned positive_bits = 0, negative_bits = 0;
    /* [basic.scope.enum]/1: a scoped enumeration's enumerator-list is its
       own scope, so a later initializer names an earlier enumerator
       unqualified; the enclosing scope again after the list */
    struct scope_restore {
        entity_index &current, saved;
        ~scope_restore()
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
        current_scope = enumeration.as_scope();
    entity_index context = access_class;
    if (qualifier && !is_namespace(scope))
        context = scope;
    scoped_value<entity_index> enumerator_access(access_class, context);
    /* [temp.spec]/6: an enumerator-list is checked */
    flag_set checked(explicit_declaration_names, false);
    for (SyntaxElement c : enumerators) {
        SyntaxElement id = c;
        SyntaxElement init;
        bool has_init = false;
        if (c.is(syntax_kind::enumerator_definition)) {
            if (c.size() != 3)
                return not_supported_because(
                    n, "dcl.enum",
                    "an enumerator-definition of an unexpected shape");
            id = c[0];
            init = c[2];
            has_init = true;
        }
        /* [dcl.enum]/2: "The optional attribute-specifier-seq in an
           enumerator appertains to that enumerator": one without effect
           (Apple's availability) is passed over */
        if (id.is(syntax_kind::enumerator)) {
            auto attrs = id;
            for (uint32_t i2 = 1; i2 < id.size(); i2++)
                if (!class_head_attributes_without_effect(attrs[i2]))
                    return not_supported_because(
                        n, "dcl.enum",
                        "an enumerator attribute that has an effect");
            id = attrs[0];
        }
        if (!id.is_token() || tokens[id.token()].kind != token_kind::identifier)
            return not_supported_because(n, "dcl.enum",
                                         "an enumerator that is no identifier");
        token_index at = id.token();
        __int128 value;
        fundamental_type value_type = previous_type;
        if (has_init) {
            /* a refused initializer leaves this enumerator's value unknown
               ([dcl.enum]/2); the list goes on, so a later enumerator with
               an initializer of its own is declared with its value */
            auto explicit_value = [&]() -> analysis_result {
                expression_meaning m;
                analysis_result r = expression(init, m);
                if (r == analysis_result::well_formed)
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
                if (r == analysis_result::well_formed &&
                    type_table[m.type.unqualified()].kind ==
                        type::Kind::class_type) {
                    VTRY_SET(r, switch_class_condition(n, m));
                }
                if (r != analysis_result::well_formed)
                    return r;
                /* [dcl.enum]/6: the enumeration is incomplete in its own
                   enumerator-list unless its underlying type is fixed */
                if (auto own = as_enumeration(m.type);
                    own && own->known_incomplete())
                    return ill_formed_at_token(first_token(init),
                                               "an expression of an "
                                               "incomplete enumeration type "
                                               "is no integral constant "
                                               "expression",
                                               "dcl.enum");
                if (enumeration_of(m.type) && unscoped_enumeration(m.type))
                    enumeration_as_underlying(m);
                if (!is_integral(m.type)) {
                    type::Kind kind = type_table[m.type.unqualified()].kind;
                    if (kind == type::Kind::dependent ||
                        kind == type::Kind::template_parameter ||
                        kind == type::Kind::placeholder ||
                        kind == type::Kind::pack_expansion ||
                        kind == type::Kind::none ||
                        (kind == type::Kind::enumeration &&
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
                /* [dcl.enum]/5: "the constant-expression shall be an
                   integral constant expression" */
                if (!constant)
                    return not_a_constant_expression(n);
                fundamental_type f = fundamental_of(m.type);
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
                return analysis_result::well_formed;
            };
            analysis_result given = explicit_value();
            if (given == analysis_result::unsupported) {
                deferred = given;
                value_unknown = true;
                value = 0;
            } else if (given != analysis_result::well_formed) {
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
                static const auto wider = std::to_array<const fundamental_type>(
                    {fundamental_type::int_, fundamental_type::unsigned_int,
                     fundamental_type::long_int,
                     fundamental_type::unsigned_long_int,
                     fundamental_type::long_long_int,
                     fundamental_type::unsigned_long_long_int});
                value_type = fundamental_type::none;
                for (fundamental_type w : wider)
                    if (integer_holds(b, w, value)) {
                        value_type = w;
                        break;
                    }
                /* (none: clang's -Wenum-too-large, a warning: the value
                   wraps in the widest unsigned type) */
                if (value_type == fundamental_type::none) {
                    VTRY(r,
                         extension_used(
                             diagnostic_id::sema_enumerator_increment_too_large,
                             at));
                    value_type = fundamental_type::unsigned_long_long_int;
                    value = integer_wrap(b, value_type,
                                         static_cast<unsigned __int128>(value));
                }
            }
        }
        if (!value_unknown && value < 0) {
            unsigned bits = signed_bits(value);
            if (bits > negative_bits)
                negative_bits = bits;
        } else if (!value_unknown && active_bits(value) > positive_bits) {
            positive_bits = active_bits(value);
        }
        any = true;
        previous = value;
        previous_type = value_type;
        EnumeratorIndex enumerator;
        VTRY(added, enumeration.add_enumerator(n, at, value_type, value,
                                               value_unknown, enumerator));
        bind_declared(at, enumerator.index());
        enumerators_declared.append(enumerator);
    }
    if (deferred != analysis_result::well_formed) {
        /* [dcl.enum]/5: after the closing brace each enumerator has the
           type of its enumeration; an enumeration without a fixed
           underlying type is not complete (its range is unknown) */
        enumeration.type_enumerators(enumerators_declared);
        return deferred;
    }
    if (!any)
        positive_bits = 1;
    /* [dcl.enum]/5: "Following the closing brace of an enum-specifier,
       each enumerator has the type of its enumeration." */
    if (!enumeration.define(positive_bits, negative_bits, packed,
                            enumerators_declared)) {
        /* [dcl.enum]/7: "If no integral type can represent all the
           enumerator values, the enumeration is ill-formed." */
        VTRY(r, extension_used(diagnostic_id::sema_enum_too_large, name_at));
    }
    return analysis_result::well_formed;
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
analysis_result
semantic_analysis::elaborated_enum_specifier(ElaboratedEnumSpecifier n,
                                             type_index &type)
{
    entity_index e = 0;
    if (n.size() == 2 && n[1].is_identifier()) {
        /* [basic.lookup.elab]/2: unqualified name lookup "ignoring any
           non-type names that have been declared". */
        token_index t = n[1].token();
        lookup_result found =
            lookup_unqualified(tokens.identifier(t), lookup_filter::types);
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
        e = found.entity;
    } else if ((n.size() == 3 && n[1].nested_name_specifier() &&
                n[2].is_identifier()) ||
               (n.size() == 2 && n[1].is(syntax_kind::enum_head_name))) {
        /* [basic.lookup.elab]/3: with a nested-name-specifier, qualified
           name lookup "ignoring any non-type names" (the parts an
           enum-head-name in a decl-specifier-seq, beside each other in a
           using-enum-declaration) */
        SyntaxElement qualifier = n[1], identifier;
        if (n.size() == 3)
            identifier = n[2];
        else {
            qualifier = n[1][0];
            identifier = n[1][1];
        }
        VTRY_VALUE(q, nested_name_specifier(qualifier));
        token_index t = identifier.token();
        lookup_result found = lookup_qualified(q.entity, tokens.identifier(t),
                                               lookup_filter::types);
        if (found.ambiguous || found.unknown || !found.entity)
            return not_supported_because(
                n, "basic.lookup.elab",
                "a qualified elaborated enum name that was not found");
        e = found.entity;
        VTRY(allowed, member_access_allowed(t, e));
    } else {
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated enum specifier that is no plain name");
    }
    return elaborated_enum_type(n, e, type);
}

} // namespace cplusplus
