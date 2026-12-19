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
 * enumeration."
 */
#include "common/int128.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/* [dcl.enum]/1: what an enum-head and the braces after it say */
struct EnumHeadMeaning {
    /* an enum-specifier, or an opaque-enum-declaration: its head and no
       enumerator-list */
    EnumDeclarationKind declaration = EnumDeclarationKind::Specifier;
    /* an enum-key of enum, or of enum class or enum struct */
    EnumKind kind = EnumKind::Unscoped;
    /* the enum-head-name's identifier (0 for none), its token, and its
       nested-name-specifier */
    uint32_t name = 0;
    TokenIndex name_at;
    NestedNameSpecifier qualifier;
    /* its enum-base, and the underlying type that is fixed ([dcl.enum]/5),
       if there is one */
    EnumBase base;
    Optional<FundamentalType> fixed;
    /* [ext:gnu_attributes] packed */
    EnumPacking packing = EnumPacking::Natural;

    bool opaque() const
    {
        return declaration == EnumDeclarationKind::Opaque;
    }
    bool scoped() const
    {
        return kind == EnumKind::Scoped;
    }
    /* [ext.gnu] enum E; redeclaring an unscoped enumeration without an
       enum-base (the parser takes it only after E's declaration): GCC's and
       clang's, it changes nothing (in a class too, clang's warning) */
    bool is_gnu_redeclaration_of(sema::Enumeration previous) const
    {
        return opaque() && !scoped() && !fixed && !previous.scoped() &&
               !previous.fixed_underlying() && !qualifier;
    }
    /* [dcl.enum]/3: what makes this a redeclaration of previous that is
       ill-formed, if anything; defining: the class being
       defined, whose member-specification it is in ([class.mem]/5) */
    enum class RedeclarationFault : uint8_t {
        None,
        /* "shall not be later redeclared as unscoped or with a different
           underlying type" */
        DifferentKeyOrUnderlyingType,
        /* "A member shall not be declared twice in the member-specification" */
        MemberDeclaredTwice,
    };
    RedeclarationFault redeclaration_fault(sema::Enumeration previous,
                                           Optional<sema::Class> defining) const
    {
        const bool other_underlying =
            previous.complete() && fixed && previous.underlying() != *fixed;
        if (!previous.fixed_underlying() || !fixed || previous.kind() != kind ||
            other_underlying)
            return RedeclarationFault::DifferentKeyOrUnderlyingType;
        if (opaque() && defining)
            return RedeclarationFault::MemberDeclaredTwice;
        return RedeclarationFault::None;
    }
    /* [basic.scope.declarative]/4: what the name of an enumeration, taken by
       a declaration already in its scope that is no enumeration this one
       declares again, comes to */
    enum class NameTaken : uint8_t {
        /* an enumeration: [basic.def.odr]/1, defined twice */
        Enumeration,
        /* an opaque declaration over a name an earlier declaration in error
           held */
        ChangedKind,
        /* a typedef-name or a name a declaration not analysed holds */
        NotJudged,
        /* a class, namespace or template: the name is declared otherwise */
        Conflict,
    };
    NameTaken name_taken_by(sema::Declared taken) const
    {
        if (taken.as_enumeration())
            return NameTaken::Enumeration;
        if (opaque() && taken.unanalysed())
            return NameTaken::ChangedKind;
        if (!taken.excludes_enumeration_name())
            return NameTaken::NotJudged;
        return NameTaken::Conflict;
    }
};

/* [dcl.enum]/3, /4: the enumeration an enum-head declares, and what the
   declaration did */
struct DeclaredEnumeration {
    enum class Status : uint8_t {
        /* nothing: a redeclaration that changes nothing (a GNU extension) */
        Unchanged,
        /* a new enumeration */
        New,
        /* one declared before, declared again */
        Redeclared,
    };
    Status status = Status::Unchanged;
    sema::Enumeration enumeration;
};

/* [dcl.enum]/2: an enumerator-definition: the enumerator's token and its
   initializer, if it has one */
struct EnumeratorSyntax {
    TokenIndex at;
    Optional<SyntaxElement> initializer;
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
 * (sema::EnumerationDefinition) and the closing brace.  The underlying type of
 * an enumeration whose underlying type is not fixed is clang's ([dcl.enum]/7,
 * "implementation-defined"): unsigned int, unsigned long or unsigned long long
 * when no enumerator is negative, else int, long or long long, the first that
 * holds every value, and the promoted type of such an enumeration
 * ([conv.prom]/3) is int when every value fits in it.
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
        const EnumKind key = enum_parts_of(n).kind;
        sema::Scope scope = current_scope;
        if (defining_class)
            scope = scope_of(defining_class);
        if (key == EnumKind::Unscoped)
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
    const EnumParts parts = enum_parts_of(n);
    const auto head_analysed = enum_head(n, parts);
    if (head_analysed.result() != AnalysisResult::WellFormed)
        return head_analysed.result();
    const EnumHeadMeaning &head = head_analysed.value();
    const auto declared_analysed = declare_enumeration(n, head);
    if (declared_analysed.result() != AnalysisResult::WellFormed)
        return declared_analysed.result();
    const auto &declared = declared_analysed.value();
    if (declared.status == DeclaredEnumeration::Status::Unchanged)
        return AnalysisResult::WellFormed;
    type = declared.enumeration.type().unqualified();
    if (head.opaque())
        return AnalysisResult::WellFormed;
    /* (an enumeration declared again has its list where it was declared) */
    if (declared.status == DeclaredEnumeration::Status::New &&
        defer_enumerator_list(n, head, declared.enumeration))
        return AnalysisResult::WellFormed;
    return enumerator_list(n, head, parts.enumerators, declared.enumeration);
}

/*
 * [dcl.enum]/1: enum-head: enum-key attribute-specifier-seq_opt
 * enum-head-name_opt enum-base_opt.  What analysis has rules for: an
 * enum-head-name with or without a nested-name-specifier and attributes that
 * change nothing generated.
 */
Analysed<EnumHeadMeaning> SemanticAnalysis::enum_head(SyntaxRef n,
                                                      const EnumParts &parts)
{
    EnumHeadMeaning head;
    /* [dcl.enum]/3: "An opaque-enum-declaration is either a redeclaration
       of an enumeration in the current scope or a declaration of a new
       enumeration": its head and no enumerator-list */
    head.declaration = parts.declaration;
    head.kind = parts.kind;
    head.base = parts.base;
    head.qualifier = parts.qualifier;
    head.name_at = n.first_token();
    if (parts.identifier) {
        head.name = tokens.identifier(parts.identifier.token());
        head.name_at = parts.identifier.token();
    }
    /* [dcl.enum]/1's attribute-specifier-seq, one that changes nothing
       generated ([[maybe_unused]], [[deprecated]]) */
    for (SyntaxElement attributes : parts.attributes) {
        if (const AnalysisResult r =
                enum_head_attributes(attributes, head.packing);
            r != AnalysisResult::WellFormed)
            return r;
    }
    if (parts.unexpected)
        return not_supported_because(n, "dcl.enum",
                                     "an unexpected part in an enum-head");
    if (!head.opaque() && !parts.braced)
        return not_supported_because(
            n, "dcl.enum", "an enum-specifier with no enumerator braces");
    const auto fixed = enum_base(n, head);
    if (fixed.result() != AnalysisResult::WellFormed)
        return fixed.result();
    head.fixed = fixed.value();
    return head;
}

/*
 * [dcl.enum]/5: "For a scoped enumeration type, the underlying type is int if
 * it is not explicitly specified.  In both of these cases, the underlying
 * type is said to be fixed."  /2: "The type-specifier-seq of an enum-base
 * shall name an integral type; any cv-qualification is ignored."
 */
Analysed<Optional<FundamentalType>>
SemanticAnalysis::enum_base(SyntaxRef n, const EnumHeadMeaning &head)
{
    Optional<FundamentalType> fixed;
    if (head.scoped())
        fixed = FundamentalType::Int;
    if (head.base) {
        TypeSpecifierSeq seq = head.base.type_specifier_seq();
        if (head.base.size() != 2 || !seq)
            return not_supported_because(n, "dcl.enum",
                                         "an enum-base of an unexpected shape");
        Specified s;
        placeholder_forbidden = "in an enum-base";
        if (const AnalysisResult r = decl_specifier_seq(seq, s, true);
            r != AnalysisResult::WellFormed)
            return r;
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
        fixed = fundamental_of(named);
    }
    return fixed;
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
        if (const AnalysisResult previously = enumeration_previously_declared(
                head.qualifier, head.name, head.name_at, home);
            previously != AnalysisResult::WellFormed)
            return previously;
    }
    return AnalysisResult::WellFormed;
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
    switch (head.redeclaration_fault(previous, defining_class)) {
    case EnumHeadMeaning::RedeclarationFault::DifferentKeyOrUnderlyingType:
        return ill_formed_at_token(head.name_at,
                                   "each redeclaration of an enumeration "
                                   "shall have the same enum-key and "
                                   "underlying type",
                                   "dcl.enum");
    case EnumHeadMeaning::RedeclarationFault::MemberDeclaredTwice:
        return ill_formed_at_token(head.name_at,
                                   "a member shall not be declared twice in "
                                   "the member-specification",
                                   "class.mem");
    case EnumHeadMeaning::RedeclarationFault::None:
        break;
    }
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
    switch (head.name_taken_by(taken)) {
    case EnumHeadMeaning::NameTaken::Enumeration:
        /* [basic.def.odr]/1: "No translation unit shall contain more than
           one definition of any variable, function, class type, enumeration
           type, template, default argument for a parameter (for a function
           in a given scope), or default template argument." */
        return ill_formed_at_token(head.name_at,
                                   "no translation unit shall contain more "
                                   "than one definition of any enumeration "
                                   "type",
                                   "basic.def.odr");
    case EnumHeadMeaning::NameTaken::ChangedKind:
        /* (the name of an earlier declaration that was ill-formed: this one
           is judged with that error already made) */
        return ill_formed_at_token(head.name_at,
                                   "each redeclaration of an enumeration "
                                   "shall have the same enum-key and "
                                   "underlying type",
                                   "dcl.enum");
    case EnumHeadMeaning::NameTaken::NotJudged:
        return not_supported_because(
            n, "basic.scope.declarative",
            "an enum definition whose name is a typedef-name or held by a "
            "declaration not analysed");
    case EnumHeadMeaning::NameTaken::Conflict:
        break;
    }
    /* in one scope an enumeration name may share its name only with
       variables, data members, enumerators or functions (which hide it); a
       class, namespace, template or alias of that name makes the program
       ill-formed (a typedef-name naming this enumeration is [dcl.typedef]'s) */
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
 * one this declares again.  A redeclaration that changes nothing is
 * Unchanged.
 */
Analysed<DeclaredEnumeration>
SemanticAnalysis::declare_enumeration(SyntaxRef n, const EnumHeadMeaning &head)
{
    DeclaredEnumeration declared;
    sema::Scope home;
    if (const AnalysisResult scoped_in = enum_declaration_scope(head, home);
        scoped_in != AnalysisResult::WellFormed)
        return scoped_in;
    sema::PriorDeclaration prior;
    if (head.name)
        prior = home.prior_declaration(head.name);
    Optional<sema::Enumeration> previous;
    if (prior.type_name)
        previous = prior.type_name->as_enumeration();
    if (previous && (head.opaque() || !previous->defined())) {
        if (head.is_gnu_redeclaration_of(previous.value()))
            return declared;
        if (const AnalysisResult checked =
                check_enumeration_redeclaration(head, previous.value());
            checked != AnalysisResult::WellFormed)
            return checked;
        declaring(previous.value()).redeclare();
        declared.enumeration = previous.value();
        declared.status = DeclaredEnumeration::Status::Redeclared;
        if (head.opaque())
            return declared;
    } else if (prior.type_name) {
        return enumeration_name_taken(n, head, prior.type_name.value());
    }
    if (head.opaque() && !head.fixed)
        /* (the parser requires an unscoped one's enum-base) */
        return not_supported_because(
            n, "dcl.enum",
            "an opaque enum declaration with no fixed underlying type");
    /* [class.access.spec]/4: "When a member is redeclared within its class
       definition, the access specified at its redeclaration shall be the
       same as at its initial declaration." (a redeclaration elsewhere keeps
       the member's access) */
    if (declared.status == DeclaredEnumeration::Status::Redeclared &&
        defining_class && home == scope_of(defining_class) &&
        previous->access() != declaration_access)
        return ill_formed_at_token(head.name_at,
                                   "the access of a member's redeclaration "
                                   "within its class shall be the same as at "
                                   "its initial declaration",
                                   "class.access.spec");
    if (declared.status != DeclaredEnumeration::Status::Redeclared) {
        declared.enumeration = make_enumeration(head.name, home, prior.hider);
        declared.status = DeclaredEnumeration::Status::New;
    }
    /* [dcl.enum]/6: "An enumeration whose underlying type is fixed is an
       incomplete type from its point of declaration
       ([basic.scope.pdecl]) to immediately after its enum-base (if any),
       at which point it becomes a complete type." */
    declaring(declared.enumeration).declare_head(head.kind, head.fixed);
    return declared;
}

/* [temp.inst]/3: a scoped member enumeration of a class template's implicit
   instantiation is defined where it is needed */
bool SemanticAnalysis::defer_enumerator_list(SyntaxRef n,
                                             const EnumHeadMeaning &head,
                                             sema::Enumeration enumeration)
{
    sema::Scope home = enumeration.enclosing();
    if (!head.scoped() || defining_deferred_enum || !defining_class ||
        home != scope_of(defining_class) ||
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
Analysed<EnumeratorSyntax>
SemanticAnalysis::enumerator_syntax(SyntaxRef n, SyntaxElement definition)
{
    EnumeratorSyntax syntax;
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
    return syntax;
}

/*
 * [dcl.enum]/5: an enumerator's initializer: "the constant-expression shall
 * be an integral constant expression" (or, with a fixed underlying type, a
 * converted constant expression of it, which the definition checks), its
 * value and the type it has.
 */
Analysed<sema::EnumeratorValue>
SemanticAnalysis::enumerator_initializer(SyntaxRef n, SyntaxElement init,
                                         Optional<FundamentalType> fixed)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    ExpressionMeaning m;
    AnalysisResult r = expression(init, m);
    if (r != AnalysisResult::WellFormed)
        return r;
    r = operand_value(node_of(init), m);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* "If the expression has unscoped enumeration type, the enumerator has
       the underlying type of that enumeration type" */
    /* [conv]/5, [expr.const]/8 of C++14: an expression of class type where an
       integral constant expression is required is contextually implicitly
       converted to an integral or unscoped enumeration type (a converted
       constant expression of a fixed underlying type takes the same
       user-defined conversion) */
    if (type_table[m.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [expr.const]/10: a converted constant expression of the fixed
           underlying type is implicitly converted to it: the conversion
           function [over.match.conv] chooses for that type, among all
           of them */
        bool converted = false;
        if (fixed) {
            if (const AnalysisResult c =
                    conversion_function_call(
                        n, m,
                        QualifiedType::make(type_table.fundamental(*fixed),
                                            cv_none),
                        false)
                        .into(converted);
                c != AnalysisResult::WellFormed)
                return c;
        }
        if (!converted) {
            r = switch_class_condition(n, m);
            if (r != AnalysisResult::WellFormed)
                return r;
        }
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
    r = integral_constant_expression(n, m, constant);
    if (r != AnalysisResult::WellFormed)
        return r;
    fold_reinterpreted_integer(m, constant);
    if (!constant)
        return not_a_constant_expression(n);
    const FundamentalType type = fundamental_of(m.type);
    return sema::EnumeratorValue{.value = integer_value(b, type, m.value),
                                 .type = type};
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
    if (!syntax.initializer)
        return definition.next_value(syntax.at);
    const SyntaxElement initializer = syntax.initializer.value();
    const Analysed<sema::EnumeratorValue> given =
        enumerator_initializer(n, initializer, definition.fixed_underlying());
    if (given.result() == AnalysisResult::Unsupported)
        return definition.unknown_value();
    if (given.result() != AnalysisResult::WellFormed)
        return given.result();
    return definition.converted_value(first_token(initializer),
                                      given.value().value, given.value().type);
}

/*
 * [dcl.enum]/1: enumerator-list: the enumerators declared one after the
 * other, then the closing brace.  [basic.scope.enum]/1: a scoped
 * enumeration's enumerator-list is its own scope, so a later initializer
 * names an earlier enumerator unqualified; the enclosing scope again after
 * the list.
 */
AnalysisResult
SemanticAnalysis::enumerator_list(SyntaxRef n, const EnumHeadMeaning &head,
                                  const OwnedArray<SyntaxElement> &enumerators,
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
    if (head.scoped() || head.qualifier)
        current_scope = enumeration.scope();
    Optional<sema::Scope> context = access_class;
    if (head.qualifier && !enumeration.enclosing().namespace_scope())
        context = enumeration.enclosing();
    ScopedValue<Optional<sema::Scope>> enumerator_access(access_class, context);
    /* [temp.spec]/6: an enumerator-list is checked */
    FlagSet checked(explicit_declaration_names, false);
    sema::EnumerationDefinition definition =
        enumeration.begin_definition(*this);
    for (SyntaxElement item : enumerators) {
        const auto syntax_analysed = enumerator_syntax(n, item);
        if (syntax_analysed.result() != AnalysisResult::WellFormed)
            return syntax_analysed.result();
        const EnumeratorSyntax &syntax = syntax_analysed.value();
        const auto value_analysed = enumerator_value(n, definition, syntax);
        if (value_analysed.result() != AnalysisResult::WellFormed)
            return value_analysed.result();
        const auto &value = value_analysed.value();
        if (const AnalysisResult added =
                definition.declare(n, syntax.at, value);
            added != AnalysisResult::WellFormed)
            return added;
    }
    return definition.finish(head.packing, head.name_at);
}

/*
 * [enum.udecl]/1 as CWG2621 amends it (clang 23 implements it): a
 * using-enum-declaration names the enumeration through a simple-template-id,
 * nested-name-specifier_opt simple-template-id, an alias template's
 * specialization (template<class T> using A = T; using enum A<E>;) or a
 * member alias template's; [ext:clang_later_edition_features] "enum
 * nested-name-specifier_opt simple-template-id".  The specialization is a
 * type, which the caller requires to be an enumeration.
 */
AnalysisResult
SemanticAnalysis::enum_named_by_template_id(ElaboratedEnumSpecifier n,
                                            TypeIndex &type)
{
    sema::Scope scope;
    bool qualified = false;
    if (const NestedNameSpecifier qualifier = n.nested_name_specifier()) {
        const auto q_analysed = nested_name_specifier(qualifier);
        if (q_analysed.result() != AnalysisResult::WellFormed)
            return q_analysed.result();
        scope = q_analysed.value().entity;
        qualified = true;
        if (!scope.namespace_scope() && !scope.class_scope())
            return not_supported_because(
                n, "temp.names",
                "a template-id qualified by neither namespace nor class");
    }
    Qualifiers cv = cv_none;
    return template_type(n.simple_template_id(), scope, qualified, type, cv);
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
AnalysisResult SemanticAnalysis::elaborated_enum_specifier(
    ElaboratedEnumSpecifier n, ElaboratedEnumUse use, TypeIndex &type)
{
    if (n.simple_template_id())
        return enum_named_by_template_id(n, type);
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
        const auto q_analysed = nested_name_specifier(qualifier);
        if (q_analysed.result() != AnalysisResult::WellFormed)
            return q_analysed.result();
        const auto &q = q_analysed.value();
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
        if (const AnalysisResult allowed = member_access_allowed(t, e.value());
            allowed != AnalysisResult::WellFormed)
            return allowed;
    } else {
        return not_supported_because(
            n, "dcl.type.elab",
            "an elaborated enum specifier that is no plain name");
    }
    return elaborated_enum_type(n, e, use, type);
}

} // namespace cplusplus
