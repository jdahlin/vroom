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
 * enumerators."  [dcl.enum]/11: "Each enum-name and each unscoped
 * enumerator is declared in the scope that immediately contains the
 * enum-specifier.  Each scoped enumerator is declared in the scope of the
 * enumeration", which declared_names does not keep.
 */
#include "common/int128.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* [dcl.enum]/1: what an enum-head and the braces after it say */
struct EnumHeadMeaning {
    /* an opaque-enum-declaration: its head and no enumerator-list */
    bool opaque = false;
    /* an enum-key of enum class or enum struct */
    bool scoped = false;
    /* the enum-head-name's identifier (0 for none), its token, and its
       nested-name-specifier */
    uint32_t name = 0;
    TokenIndex name_at;
    SyntaxRef qualifier = 0;
    /* its enum-base, and the underlying type that is fixed ([dcl.enum]/5)
       (fixed is none for another) */
    SyntaxRef base = 0;
    bool is_fixed = false;
    FundamentalType fixed = FundamentalType::None;
    /* [ext:gnu_attributes] packed */
    bool packed = false;
    /* the enumerator-definitions, without their commas */
    OwnedArray<SyntaxElement> enumerators;
};

/* [dcl.enum]/2: an enumerator-definition: the enumerator's token and its
   initializer, if it has one */
struct EnumeratorSyntax {
    TokenIndex at;
    bool has_initializer = false;
    SyntaxElement initializer;
};

/*
 * [dcl.enum]/1: "An enumeration is a distinct type ([basic.compound]) with
 * named constants.  Its name becomes an enum-name within its scope."
 *
 *     enum-specifier:
 *         enum-head { enumerator-list_opt }
 *         enum-head { enumerator-list , }
 *
 * The rules are the steps of enum_specifier_rules: the enum-head, the
 * enumeration declared in its scope ([dcl.enum]/3, /4), its enumerator-list
 * (sema::EnumerationDefinition) and the closing brace.  The underlying type of an enumeration whose underlying type is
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
        if (!enumeration.defined())
            declaring(enumeration).abandon();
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

/*
 * [dcl.enum]/1: the enum-specifier or opaque-enum-declaration n: its
 * enum-head, the enumeration it declares, and its enumerator-list.
 */
AnalysisResult SemanticAnalysis::enum_specifier_rules(SyntaxRef n,
                                                      TypeIndex &type)
{
    EnumHeadMeaning head;
    VTRY(headed, enum_head(n, head));
    VTRY(based, enum_base(n, head));
    sema::Enumeration enumeration;
    bool redeclared = false;
    VTRY(declared, declare_enumeration(n, head, enumeration, redeclared, type));
    if (head.opaque)
        return AnalysisResult::WellFormed;
    if (defer_enumerator_list(n, head, enumeration, redeclared))
        return AnalysisResult::WellFormed;
    return enumerator_list(n, head, enumeration);
}

/* the parts of an enum-head, an opaque-enum-declaration's being its own, and
   what follows the enum-specifier's { */
void SemanticAnalysis::enum_head_elements(SyntaxRef n,
                                          OwnedArray<SyntaxElement> &head,
                                          OwnedArray<SyntaxElement> &braced,
                                          bool &brace)
{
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
}

/*
 * [dcl.enum]/1: enum-head: enum-key attribute-specifier-seq_opt
 * enum-head-name_opt enum-base_opt.  What analysis has rules for: an
 * enum-head-name with or without a nested-name-specifier and attributes that
 * change nothing generated.
 */
AnalysisResult SemanticAnalysis::enum_head(SyntaxRef n, EnumHeadMeaning &head)
{
    /* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration
       of an enumeration in the current scope or a declaration of a new
       enumeration": its head and no enumerator-list */
    head.opaque = n.is(SyntaxKind::OpaqueEnumDeclaration);
    head.name_at = n.first_token();
    OwnedArray<SyntaxElement> parts;
    OwnedArray<SyntaxElement> braced;
    bool brace = false;
    enum_head_elements(n, parts, braced, brace);
    for (SyntaxElement c : parts) {
        if (c.is(SyntaxKind::EnumKey)) {
            head.scoped = true;
            continue;
        }
        if (c.is(SyntaxKind::EnumBase)) {
            head.base = c;
            continue;
        }
        if (c.is_token() && c.keyword() == StandardKeyword::Enum)
            continue;
        if (head.opaque && c.is(PreprocessingOpOrPunc::Semicolon))
            continue;
        if (c.is_identifier()) {
            head.name = tokens.identifier(c.token());
            head.name_at = c.token();
            continue;
        }
        /* enum-head-name with a nested-name-specifier */
        if (EnumHeadName named = c.enum_head_name(); !head.opaque && named) {
            SyntaxElement identifier = named.identifier();
            if (NestedNameSpecifier q = named.nested_name_specifier();
                q && identifier) {
                head.qualifier = q;
                head.name = tokens.identifier(identifier.token());
                head.name_at = identifier.token();
                continue;
            }
        }
        /* [dcl.enum]/1's attribute-specifier-seq, one that changes nothing
           generated ([[maybe_unused]], [[deprecated]]) */
        if (c.is(SyntaxKind::AttributeSpecifierSeq,
                 SyntaxKind::AttributeSpecifier, SyntaxKind::AlignmentSpecifier,
                 SyntaxKind::GnuAttributeSpecifier)) {
            VTRY(r, enum_head_attributes(c, head.packed));
            continue;
        }
        /* another enum-head-name */
        return not_supported_because(n, "dcl.enum",
                                     "an unexpected part in an enum-head");
    }
    if (!head.opaque && !brace)
        return not_supported_because(
            n, "dcl.enum", "an enum-specifier with no enumerator braces");
    for (SyntaxElement c : braced) {
        if (c.is(SyntaxKind::EnumeratorList)) {
            for (SyntaxElement item : c.elements())
                if (!item.is(PreprocessingOpOrPunc::Comma))
                    head.enumerators.append(item);
            continue;
        }
        if (c.is(PreprocessingOpOrPunc::Comma,
                 PreprocessingOpOrPunc::RightBrace))
            continue;
        head.enumerators.append(c);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.enum]/5: "For a scoped enumeration type, the underlying type is int if
 * it is not explicitly specified.  In both of these cases, the underlying
 * type is said to be fixed."  /2: "The type-specifier-seq of an enum-base
 * shall name an integral type; any cv-qualification is ignored."
 */
AnalysisResult SemanticAnalysis::enum_base(SyntaxRef n, EnumHeadMeaning &head)
{
    if (head.scoped)
        head.fixed = FundamentalType::Int;
    if (head.base) {
        TypeSpecifierSeq seq = EnumBase(head.base).type_specifier_seq();
        if (head.base.size() != 2 || !seq)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base of an unexpected shape");
        Specified s;
        placeholder_forbidden = "in an enum-base";
        VTRY(r, decl_specifier_seq(seq, s, true));
        if (!s.has_type)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base that names no type");
        QualifiedType named = s.type;
        /* [ext:clang_atomic] _Atomic(T): clang ignores the qualifier with a
           warning that is an error by default
           (-Wunderlying-atomic-qualifier-ignored) */
        if (type_table[named.unqualified()].kind == Type::Kind::Atomic)
            return ill_formed(head.base,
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
            return ill_formed(head.base,
                              "the type-specifier-seq of an enum-base shall "
                              "name an integral type",
                              "dcl.enum");
        }
        head.fixed = fundamental_of(named);
    }
    head.is_fixed = head.fixed != FundamentalType::None;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.enum]/11: the scope the enum-name is declared in, and the unscoped
 * enumerators.  [dcl.enum]/4: a qualified enum-head-name declares again an
 * enumeration declared before, in that enumeration's scope.
 */
AnalysisResult
SemanticAnalysis::enum_declaration_scope(const EnumHeadMeaning &head,
                                         sema::Scope &home)
{
    home = current_scope;
    if (defining_class)
        home = scope_of(defining_class);
    if (head.qualifier) {
        VTRY(previously, enumeration_previously_declared(
                             NestedNameSpecifier(head.qualifier), head.name,
                             head.name_at, home));
    }
    return AnalysisResult::WellFormed;
}

/* [ext.gnu] enum E; redeclaring an unscoped enumeration without an
   enum-base (the parser takes it only after E's declaration): GCC's and
   clang's, it changes nothing (in a class too, clang's warning) */
static bool is_gnu_opaque_redeclaration(const EnumHeadMeaning &head,
                                        sema::Enumeration previous)
{
    return head.opaque && !head.scoped && !head.is_fixed &&
           !previous.scoped() && !previous.fixed_underlying() &&
           !head.qualifier;
}

/*
 * [dcl.enum]/3: "A scoped enumeration shall not be later redeclared as
 * unscoped or with a different underlying type.  An unscoped enumeration
 * shall not be later redeclared as scoped and each redeclaration shall
 * include an enum-base specifying the same underlying type as in the
 * original declaration."  (A definition analysis gave up in has no
 * underlying type: enum_specifier takes it away, so there is none to
 * compare.)  [class.mem]/5: "A member shall not be declared twice in the
 * member-specification, except ..."; an enumeration introduced by an
 * opaque-enum-declaration may be redeclared with an enum-specifier.
 */
AnalysisResult
SemanticAnalysis::check_enumeration_redeclaration(const EnumHeadMeaning &head,
                                                  sema::Enumeration previous)
{
    bool other_underlying =
        previous.complete() && previous.underlying() != head.fixed;
    if (!previous.fixed_underlying() || !head.is_fixed ||
        previous.scoped() != head.scoped || other_underlying)
        return ill_formed_at_token(head.name_at,
                                   "each redeclaration of an enumeration "
                                   "shall have the same enum-key and "
                                   "underlying type",
                                   "dcl.enum");
    if (head.opaque && defining_class)
        return ill_formed_at_token(head.name_at,
                                   "a member shall not be declared twice in "
                                   "the member-specification",
                                   "class.mem");
    return AnalysisResult::WellFormed;
}

/*
 * [basic.scope.declarative]/4: the name of an enumeration that is declared
 * already in its scope and is no enumeration this one declares again:
 * [basic.def.odr]/1 for an enumeration defined, else a name another kind of
 * declaration holds.
 */
AnalysisResult SemanticAnalysis::enumeration_name_taken(
    SyntaxRef n, const EnumHeadMeaning &head, sema::Declared taken)
{
    if (taken.as_enumeration())
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable, function, class type, enumeration
           type, template, default argument for a parameter (for a function
           in a given scope), or default template argument." */
        return ill_formed_at_token(head.name_at,
                                   "no translation unit shall contain more "
                                   "than one definition of any enumeration "
                                   "type",
                                   "basic.def.odr");
    /* in one scope an enumeration name may share its name only with
       variables, data members, enumerators or functions (which hide it); a
       class, namespace, template or alias of that name makes the program
       ill-formed (a typedef-name naming this enumeration is [dcl.typedef]'s)
       (the name of an earlier declaration that was ill-formed: this one is
       judged with that error already made) */
    if (head.opaque && taken.unanalysed())
        return ill_formed_at_token(head.name_at,
                                   "each redeclaration of an enumeration "
                                   "shall have the same enum-key and "
                                   "underlying type",
                                   "dcl.enum");
    if (!taken.excludes_enumeration_name())
        return not_supported_because(
            n, "basic.scope.declarative",
            "an enum definition whose name is a typedef-name or held by a "
            "declaration not analysed");
    return ill_formed_at_token(head.name_at,
                               "an enumeration name shall not be declared in "
                               "a scope that declares the name otherwise",
                               "basic.scope.declarative");
}

/*
 * [dcl.enum]/1: the enumeration an enum-specifier or opaque-enum-declaration
 * declares: a new one, whose name is declared in its scope
 * ([basic.scope.pdecl]; hiding the name hider, [basic.scope.hiding]/2) with
 * the linkage of the scope ([basic.link]/4, /5), or one it declares again.
 */
sema::Enumeration
SemanticAnalysis::make_enumeration(uint32_t name, sema::Scope scope,
                                   Optional<sema::Declared> hider)
{
    sema::EnumerationDeclaration e = new_enumeration(name, scope);
    e.declare_access(declaration_access);
    e.declare_linkage_in(scope, defining_class);
    e.declare_type(QualifiedType::make(
        type_table.of_entity(Type::Kind::Enumeration, e), cv_none));
    e.declare_in(scope, current_declaration, hider);
    return e;
}

/*
 * [dcl.enum]/3, /4, /6: the enumeration of the enum-head: a new one or the
 * one this declares again.  Nothing is left to do for an opaque declaration
 * and for a redeclaration that changes nothing, which leave enumeration
 * unset or as it was declared before.
 */
AnalysisResult
SemanticAnalysis::declare_enumeration(SyntaxRef n, const EnumHeadMeaning &head,
                                      sema::Enumeration &enumeration,
                                      bool &redeclared, TypeIndex &type)
{
    sema::Scope home;
    VTRY(scoped_in, enum_declaration_scope(head, home));
    sema::PriorDeclaration prior;
    if (head.name)
        prior = home.prior_declaration(head.name);
    Optional<sema::Enumeration> previous;
    if (prior.type_name)
        previous = prior.type_name->as_enumeration();
    if (previous && (head.opaque || !previous->defined())) {
        if (is_gnu_opaque_redeclaration(head, previous.value()))
            return AnalysisResult::WellFormed;
        VTRY(checked, check_enumeration_redeclaration(head, previous.value()));
        declaring(previous.value()).redeclare();
        type = previous->type().unqualified();
        if (head.opaque)
            return AnalysisResult::WellFormed;
        redeclared = true;
    } else if (prior.type_name) {
        return enumeration_name_taken(n, head, prior.type_name.value());
    }
    if (head.opaque && !head.is_fixed)
        /* (the parser requires an unscoped one's enum-base) */
        return not_supported_because(
            n, "dcl.enum",
            "an opaque enum declaration with no fixed underlying type");
    /* [class.access.spec]/4: "When a member is redeclared within its class
       definition, the access specified at its redeclaration shall be the
       same as at its initial declaration." (a redeclaration elsewhere keeps
       the member's access) */
    if (redeclared && defining_class && home == scope_of(defining_class) &&
        previous->access() != declaration_access)
        return ill_formed_at_token(head.name_at,
                                   "the access of a member's redeclaration "
                                   "within its class shall be the same as at "
                                   "its initial declaration",
                                   "class.access.spec");
    if (redeclared)
        enumeration = previous.value();
    else
        enumeration = make_enumeration(head.name, home, prior.hider);
    type = enumeration.type().unqualified();
    /* [dcl.enum]/6: "An enumeration whose underlying type is fixed is an
       incomplete type from its point of declaration
       ([basic.scope.pdecl]) to immediately after its enum-base (if any),
       at which point it becomes a complete type." */
    declaring(enumeration).declare_head(head.scoped, head.is_fixed, head.fixed);
    return AnalysisResult::WellFormed;
}

/* [temp.inst]/3: a scoped member enumeration of a class template's implicit
   instantiation is defined where it is needed */
bool SemanticAnalysis::defer_enumerator_list(SyntaxRef n,
                                             const EnumHeadMeaning &head,
                                             sema::Enumeration enumeration,
                                             bool redeclared)
{
    sema::Scope home = enumeration.enclosing();
    if (!head.scoped || redeclared || defining_deferred_enum ||
        !defining_class || home != scope_of(defining_class) ||
        !implicitly_instantiated_class(home.to_class()))
        return false;
    DeferredMemberEnum d;
    d.enumeration = enumeration.index();
    d.scope = current_scope;
    d.defining_class = scope_of(defining_class);
    d.specifier = n;
    d.declaration = current_declaration;
    d.class_instantiating = class_instantiating;
    d.access = declaration_access;
    deferred_member_enums.append(d);
    return true;
}

/*
 * [dcl.enum]/2: an enumerator-definition: the enumerator (with the
 * attribute-specifier-seq that appertains to it) and, after =, its
 * constant-expression.
 */
AnalysisResult SemanticAnalysis::enumerator_syntax(SyntaxRef n,
                                                   SyntaxElement definition,
                                                   EnumeratorSyntax &syntax)
{
    SyntaxElement id = definition;
    if (definition.is(SyntaxKind::EnumeratorDefinition)) {
        EnumeratorWithValueValued valued =
            EnumeratorWithValue(definition).valued();
        if (!valued)
            return not_supported_because(
                n, "dcl.enum",
                "an enumerator-definition of an unexpected shape");
        id = valued.enumerator();
        syntax.initializer = valued.value();
        syntax.has_initializer = true;
    }
    /* [dcl.enum]/2: "The optional attribute-specifier-seq in an enumerator
       appertains to that enumerator": one without effect (Apple's
       availability) is passed over */
    if (Enumerator e = id.enumerator()) {
        for (SyntaxElement attrs : e.elements())
            if (attrs.is_node() && !class_head_attributes_without_effect(attrs))
                return not_supported_because(
                    n, "dcl.enum",
                    "an enumerator attribute that has an effect");
        id = e.identifier();
    }
    if (!id.is_token() || tokens[id.token()].kind != TokenKind::Identifier)
        return not_supported_because(n, "dcl.enum",
                                     "an enumerator that is no identifier");
    syntax.at = id.token();
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.enum]/5: an enumerator's initializer: "the constant-expression shall
 * be an integral constant expression" (or, with a fixed underlying type, a
 * converted constant expression of it, which the definition checks), its
 * value and the type it has.
 */
AnalysisResult SemanticAnalysis::enumerator_initializer(SyntaxRef n,
                                                        SyntaxElement init,
                                                        common::Int128 &value,
                                                        FundamentalType &type)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    ExpressionMeaning m;
    VTRY(r, expression(init, m));
    VTRY_SET(r, operand_value(node_of(init), m));
    /* "If the expression has unscoped enumeration type, the enumerator has
       the underlying type of that enumeration type" */
    /* [conv]/5, [expr.const]/8 of C++14: an expression of class type where an
       integral constant expression is required is contextually implicitly
       converted to an integral or unscoped enumeration type (a converted
       constant expression of a fixed underlying type takes the same
       user-defined conversion) */
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        VTRY_SET(r, switch_class_condition(n, m));
    }
    /* [dcl.enum]/6: the enumeration is incomplete in its own enumerator-list
       unless its underlying type is fixed */
    if (auto own = as_enumeration(m.type); own && own->known_incomplete())
        return ill_formed_at_token(first_token(init),
                                   "an expression of an incomplete "
                                   "enumeration type is no integral constant "
                                   "expression",
                                   "dcl.enum");
    if (enumeration_of(m.type) && unscoped_enumeration(m.type))
        enumeration_as_underlying(m);
    if (!is_integral(m.type)) {
        Type::Kind kind = type_table[m.type.unqualified()].kind;
        if (kind == Type::Kind::Dependent ||
            kind == Type::Kind::TemplateParameter ||
            kind == Type::Kind::Placeholder ||
            kind == Type::Kind::PackExpansion || kind == Type::Kind::None ||
            (kind == Type::Kind::Enumeration && !scoped_enumeration(m.type)))
            return not_supported_because(
                n, "dcl.enum",
                "an enumerator value of a dependent type or of an "
                "enumeration with no known underlying type");
        /* (a scoped enumeration's value converts to no integer type
           implicitly, [conv.integral]/1) */
        return ill_formed_at_token(first_token(init),
                                   "the constant-expression shall be an "
                                   "integral constant expression",
                                   "dcl.enum");
    }
    bool constant = false;
    VTRY_SET(r, integral_constant_expression(n, m, constant));
    fold_reinterpreted_integer(m, constant);
    if (!constant)
        return not_a_constant_expression(n);
    type = fundamental_of(m.type);
    value = integer_value(b, type, m.value);
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.enum]/2: the value of an enumerator-definition: the initializer's,
 * else the previous enumerator's plus one.  A refused initializer leaves the
 * value unknown, and the list goes on, so a later enumerator with an
 * initializer of its own is declared with its value.
 */
Analysed<sema::EnumeratorValue>
SemanticAnalysis::enumerator_value(SyntaxRef n,
                                   sema::EnumerationDefinition &definition,
                                   const EnumeratorSyntax &syntax)
{
    if (!syntax.has_initializer)
        return definition.next_value(syntax.at);
    common::Int128 given = 0;
    FundamentalType given_type = FundamentalType::None;
    AnalysisResult evaluated =
        enumerator_initializer(n, syntax.initializer, given, given_type);
    if (evaluated == AnalysisResult::Unsupported)
        return definition.unknown_value();
    if (evaluated != AnalysisResult::WellFormed)
        return evaluated;
    return definition.converted_value(first_token(syntax.initializer), given,
                                      given_type);
}

/*
 * [dcl.enum]/1: enumerator-list: the enumerators declared one after the
 * other, then the closing brace.  [basic.scope.enum]/1: a scoped
 * enumeration's enumerator-list is its own scope, so a later initializer
 * names an earlier enumerator unqualified; the enclosing scope again after
 * the list.
 */
AnalysisResult SemanticAnalysis::enumerator_list(SyntaxRef n,
                                                 const EnumHeadMeaning &head,
                                                 sema::Enumeration enumeration)
{
    /* [dcl.enum]/5: "Following the closing brace of an enum-specifier, each
       enumerator has the type of its enumeration", so a claim placed after
       the declaration about an expression of the enumerator-list would be
       about another type: none is made (the scope claims are placed in is
       no scope while the list is analysed) */
    ScopedValue no_claims(claim_scope, no_claim_scope());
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
    if (head.scoped || head.qualifier)
        current_scope = enumeration.scope();
    Optional<sema::Scope> context = access_class;
    if (head.qualifier && !enumeration.enclosing().namespace_scope())
        context = enumeration.enclosing();
    ScopedValue<Optional<sema::Scope>> enumerator_access(access_class, context);
    /* [temp.spec]/6: an enumerator-list is checked */
    FlagSet checked(explicit_declaration_names, false);
    sema::EnumerationDefinition definition =
        enumeration.begin_definition(*this);
    for (SyntaxElement item : head.enumerators) {
        EnumeratorSyntax syntax;
        VTRY(parsed, enumerator_syntax(n, item, syntax));
        VTRY_VALUE(value, enumerator_value(n, definition, syntax));
        VTRY(added, definition.declare(n, syntax.at, value));
    }
    return definition.finish(head.packed, head.name_at);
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
        e = found.entity;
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
            !q.entity.is_global() &&
            (q.entity.namespace_scope() ||
             (q.entity.class_scope() && q.entity.declared().defined() &&
              !class_defined_with_errors(q.entity.to_class())));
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
        e = found.entity;
        VTRY(allowed, member_access_allowed(t, e.value()));
    } else {
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated enum specifier that is no plain name");
    }
    return elaborated_enum_type(n, e, type);
}

} // namespace cplusplus
